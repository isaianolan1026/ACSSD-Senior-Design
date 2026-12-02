#include <Arduino.h>
#include "Shuffle.h"

namespace {
  // Constants: shuffle motor pin assignments.
  // Verify these pins against the final ACCSD electrical design.
  constexpr uint8_t IN6 = 7;
  constexpr uint8_t IN7 = 8;
  constexpr uint8_t EN4 = 9;

  constexpr int SHUFFLE_SPEED = 135;
  constexpr unsigned long SHUFFLE_RUN_TIME_MS = 3000;
  constexpr unsigned long SHUFFLE_SETTLE_TIME_MS = 3000;

  // User defined types: stages of the shuffle sequence.
  enum class ShuffleStage {
    IDLE,
    RUNNING,
    SETTLING,
    COMPLETE
  };

  // Variables used by the shuffle system.
  ShuffleStage shuffleStage = ShuffleStage::IDLE;
  unsigned long stageStartTime = 0;
  bool initialized = false;
  bool motorRunning = false;

  // Remove motor power and command a coast stop.
  // This does not actively brake the motor.
  void disableShuffleMotor() {
    analogWrite(EN4, 0);
    digitalWrite(IN6, LOW);
    digitalWrite(IN7, LOW);
    motorRunning = false;
  }
}

// Initialize the shuffle motor driver outputs.
void initShuffle() {
  if (initialized) return;

  pinMode(IN6, OUTPUT);
  pinMode(IN7, OUTPUT);
  pinMode(EN4, OUTPUT);

  disableShuffleMotor();

  shuffleStage = ShuffleStage::IDLE;
  stageStartTime = 0;
  initialized = true;

  Serial.println("Shuffle system initialized.");
}

// Run the shuffle motor in its configured direction.
void startShuffle() {
  if (!initialized) {
    Serial.println("ERROR: Shuffle system not initialized.");
    return;
  }

  if (motorRunning) return;

  digitalWrite(IN6, HIGH);
  digitalWrite(IN7, LOW);
  analogWrite(EN4, SHUFFLE_SPEED);

  motorRunning = true;
  Serial.println("Shuffle motor running...");
}

// Turn off the shuffle motor output.
void stopShuffle() {
  if (!initialized) return;

  const bool wasRunning = motorRunning;
  disableShuffleMotor();

  if (wasRunning) {
    Serial.println("Shuffle motor stopped.");
  }
}

// Begin the non-blocking shuffle cycle.
// Kept for compatibility with existing calls to shuffleDeck().
void shuffleDeck() {
  beginShuffleCycle();
}

// Start a timed shuffle without blocking the main program.
void beginShuffleCycle() {
  if (!initialized) {
    Serial.println("ERROR: Shuffle system not initialized.");
    return;
  }

  if (shuffleStage == ShuffleStage::RUNNING ||
      shuffleStage == ShuffleStage::SETTLING ||
      motorRunning) {
    Serial.println("Shuffle cycle is already running.");
    return;
  }

  // Reset completion status when starting another shuffle cycle.
  shuffleStage = ShuffleStage::RUNNING;
  stageStartTime = millis();

  startShuffle();
  Serial.println("Shuffle cycle started.");
}

// Update motor run time and settling time without using delay().
void updateShuffleCycle() {
  if (!initialized) return;

  const unsigned long currentTime = millis();

  switch (shuffleStage) {
    case ShuffleStage::RUNNING:
      if (currentTime - stageStartTime >= SHUFFLE_RUN_TIME_MS) {
        stopShuffle();
        shuffleStage = ShuffleStage::SETTLING;
        stageStartTime = currentTime;
        Serial.println("Shuffle settling...");
      }
      break;

    case ShuffleStage::SETTLING:
      if (currentTime - stageStartTime >= SHUFFLE_SETTLE_TIME_MS) {
        shuffleStage = ShuffleStage::COMPLETE;
        Serial.println("Shuffle cycle complete.");
      }
      break;

    default:
      break;
  }
}

// Report completion to the main system controller.
bool shuffleCycleFinished() {
  return shuffleStage == ShuffleStage::COMPLETE;
}

// Cancel a running shuffle and reset its state.
void cancelShuffleCycle() {
  if (!initialized) return;

  const bool wasActive = motorRunning ||
                         shuffleStage == ShuffleStage::RUNNING ||
                         shuffleStage == ShuffleStage::SETTLING;

  stopShuffle();
  shuffleStage = ShuffleStage::IDLE;
  stageStartTime = 0;

  if (wasActive) {
    Serial.println("Shuffle cycle cancelled.");
  }
}
