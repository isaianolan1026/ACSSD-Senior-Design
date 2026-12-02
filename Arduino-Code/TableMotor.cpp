#include <Arduino.h>
#include "TableMotor.h"

namespace {
  // Dedicated closed-loop driver; no L298N or 6V motor connections.
  constexpr uint8_t STEP_PIN = 2;
  constexpr uint8_t DIR_PIN = 22;

  // Must match SW3-SW6 on the actual driver for player positioning.
  constexpr long STEPS_PER_REV = 1600;
  // The dealer serves players along a HALF TABLE, spanning 180 degrees.
  // A direct 1:1 table drive is assumed; revise if gearing is added.
  constexpr long TABLE_ARC_STEPS = STEPS_PER_REV / 2;
  constexpr long MAX_COMMAND_STEPS = 52000;
  constexpr unsigned int PULSE_WIDTH_US = 20;
  constexpr unsigned int DIRECTION_SETTLE_US = 30;
  constexpr unsigned int MIN_SPEED_DELAY_US = 500;

  // Common-anode 5V interface: PUL+/DIR+ at 5V, D2/D3 to PUL-/DIR-.
  // A LOW on STEP_PIN turns on the pulse-input optocoupler.
  bool initialized = false;
  bool motorRunning = false;
  bool pulseActive = false;
  bool homeKnown = false;
  int motorDirection = 1;
  long remainingSteps = 0;
  long motorPosition = 0;  // Commanded steps, not encoder-measured position.
  unsigned long stepIntervalUs = 3000UL;
  unsigned long lastStepTime = 0;
  unsigned long pulseStartTime = 0;
  unsigned long directionStartTime = 0;
}

void initMotor() {
  if (initialized) return;

  // Preload output HIGH to avoid an unintended LOW optocoupler pulse.
  digitalWrite(STEP_PIN, HIGH);
  digitalWrite(DIR_PIN, HIGH);
  pinMode(STEP_PIN, OUTPUT);
  pinMode(DIR_PIN, OUTPUT);

  motorRunning = false;
  pulseActive = false;
  remainingSteps = 0;
  motorPosition = 0;
  homeKnown = false;
  initialized = true;
  Serial.println("Table motor interface initialized (position not homed).");
}

bool startTableRotation(long steps, unsigned int speedDelay) {
  if (!initialized || motorRunning) {
    Serial.println("ERROR: Table motor not initialized or already moving.");
    return false;
  }
  if (steps == 0) return false;
  if (steps > MAX_COMMAND_STEPS || steps < -MAX_COMMAND_STEPS) {
    Serial.println("ERROR: Table rotation exceeds software step limit.");
    return false;
  }
  if (speedDelay < MIN_SPEED_DELAY_US) {
    Serial.println("ERROR: Table speedDelay is too small for this test.");
    return false;
  }

  // Once the table has a software home reference, don't allow commands
  // beyond the 180-degree player arc. Before homing, only use small,
  // mechanically clear calibration movements.
  if (homeKnown) {
    const long targetPosition = motorPosition + steps;
    if (targetPosition < 0 || targetPosition > TABLE_ARC_STEPS) {
      Serial.println("ERROR: Rotation would leave the 180-degree table arc.");
      return false;
    }
  }

  motorDirection = (steps > 0) ? 1 : -1;
  remainingSteps = (steps > 0) ? steps : -steps;
  stepIntervalUs = 2UL * speedDelay;
  pulseActive = false;

  // Common-anode signal wiring: LOW and HIGH select opposite directions.
  // Which is physically CW depends on the driver/motor installation.
  digitalWrite(DIR_PIN, (motorDirection > 0) ? LOW : HIGH);
  directionStartTime = micros();
  lastStepTime = directionStartTime - stepIntervalUs;
  motorRunning = true;

  Serial.print("Table rotation started. Commanded steps: ");
  Serial.println(steps);
  return true;
}

void updateTableRotation() {
  if (!motorRunning) return;
  const unsigned long currentTime = micros();

  if (pulseActive) {
    if ((unsigned long)(currentTime - pulseStartTime) >= PULSE_WIDTH_US) {
      digitalWrite(STEP_PIN, HIGH);
      pulseActive = false;
      if (remainingSteps == 0) {
        motorRunning = false;
        Serial.print("Table rotation command complete. Position: ");
        Serial.println(motorPosition);
      }
    }
    return;
  }

  if (remainingSteps <= 0) return;
  if ((unsigned long)(currentTime - directionStartTime) < DIRECTION_SETTLE_US) return;
  if ((unsigned long)(currentTime - lastStepTime) < stepIntervalUs) return;

  digitalWrite(STEP_PIN, LOW);
  pulseActive = true;
  pulseStartTime = currentTime;
  lastStepTime = currentTime;
  --remainingSteps;
  motorPosition += motorDirection;
}

void stopTableRotation() {
  if (pulseActive) {
    // Finish the current short pulse rather than truncate it below the
    // driver's minimum pulse width.
    delayMicroseconds(PULSE_WIDTH_US);
  }
  digitalWrite(STEP_PIN, HIGH);
  pulseActive = false;
  motorRunning = false;
  remainingSteps = 0;
  // An interrupted move is no longer a trusted position reference.
  homeKnown = false;
  Serial.println("Table rotation stopped. Home reference cleared; set home again before player tests.");
}

bool isTableRotationRunning() {
  return motorRunning;
}

long getTablePosition() {
  return motorPosition;
}

void rotateFunction(long steps, unsigned int speedDelay) {
  // Legacy API now starts a non-blocking motion.
  startTableRotation(steps, speedDelay);
}

void setTableHome() {
  if (motorRunning) {
    Serial.println("ERROR: Cannot set home while table is moving.");
    return;
  }
  motorPosition = 0;
  homeKnown = true;
  Serial.println("Table software home reference set. No sensor verification.");
}

bool isTableHomeKnown() {
  return homeKnown;
}

bool startPlayerRotation(int playerNum, int totalPlayers, unsigned int speedDelay) {
  if (!homeKnown) {
    Serial.println("ERROR: Align the table to Player 1 and send TABLE_HOME first.");
    return false;
  }
  if (motorRunning || totalPlayers < 2 || totalPlayers > 10 ||
      playerNum < 1 || playerNum > totalPlayers) {
    Serial.println("ERROR: Invalid player or table already moving.");
    return false;
  }

  // Distribute players evenly ACROSS 180 degrees, INCLUDING both ends:
  // for 4 players: 0, 60, 120, 180 degrees (0, 267, 533, 800 pulses).
  // Round each absolute target to the nearest step, avoiding cumulative
  // rounding error between successive players.
  const long intervals = totalPlayers - 1;
  const long targetPosition =
      ((long)(playerNum - 1) * TABLE_ARC_STEPS + intervals / 2) / intervals;
  const long steps = targetPosition - motorPosition;

  Serial.print("Player ");
  Serial.print(playerNum);
  Serial.print(" / ");
  Serial.print(totalPlayers);
  Serial.print(" target (commanded pulses from home): ");
  Serial.println(targetPosition);

  if (steps == 0) {
    Serial.println("Table already at the requested player position.");
    return true;
  }

  // Use shortest travel WITHIN the half-table arc: no 360-degree wrap.
  return startTableRotation(steps, speedDelay);
}

// Keep the original public function name for existing ACCSD code.
void rotateToPlayer(int playerNum, int totalPlayers, unsigned int speedDelay) {
  startPlayerRotation(playerNum, totalPlayers, speedDelay);
}

// Move to the provisional community-card location at the middle of the
// 180-degree player arc. This location must be confirmed with the final
// physical table design before dispensing real community cards.
bool startCommunityRotation(unsigned int speedDelay) {
  if (!homeKnown) {
    Serial.println("ERROR: TABLE_HOME required before community positioning.");
    return false;
  }
  if (motorRunning) {
    Serial.println("ERROR: Table already moving.");
    return false;
  }

  const long communityPosition = TABLE_ARC_STEPS / 2;
  const long steps = communityPosition - motorPosition;

  Serial.print("Community area target (commanded pulses from home): ");
  Serial.println(communityPosition);
  if (steps == 0) return true;
  return startTableRotation(steps, speedDelay);
}
