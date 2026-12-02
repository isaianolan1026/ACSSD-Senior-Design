// ACCSD: Game-specific card dealing
// Purpose: Calculates how many cards each game needs and optionally coordinates
// table movements before each dealer motor pulse.
// Coding conventions: Descriptive names, upper snake case for fixed settings, and nonblocking operations

#include <Arduino.h>
#include "Dealer.h"
#include "GameState.h"
#include "TableMotor.h"

namespace {
  // Constants: Timing between motor pulses and dealt card commands.
  constexpr unsigned long DEALER_MOTOR_RUN_MS = 250UL;
  constexpr unsigned long PLAYER_DEAL_INTERVAL_MS = 150UL;
  constexpr unsigned long FLOP_DEAL_INTERVAL_MS = 300UL;
  constexpr unsigned long TURN_RIVER_INTERVAL_MS = 500UL;

  // Allow the closed loop driver time to settle after the last step pulse.
  // Position is commanded, not verified with a sensor.
  constexpr unsigned long TABLE_SETTLE_TIME_MS = 150UL;
  constexpr unsigned int TABLE_SPEED_DELAY_US = 1500;

  constexpr int MIN_PLAYER_COUNT = 2;
  constexpr int MAX_PLAYER_COUNT = 10;
  constexpr int DECK_SIZE = 52;
  constexpr int TEXAS_COMMUNITY_CARD_COUNT = 5;

  // Dealer motor: Channel 2 of the motor driver (OUT3 and OUT4).
  constexpr uint8_t DEALER_IN3_PIN = 11;
  constexpr uint8_t DEALER_IN4_PIN = 12;
  constexpr uint8_t DEALER_EN2_PIN = 10;
  constexpr int DEALER_MOTOR_SPEED = 230;

  bool dealerMotorInitialized = false;
  bool dealerMotorRunning = false;

  // Stop the motor output. This does not actively brake the motor.
  void disableDealerMotor() {
    analogWrite(DEALER_EN2_PIN, 0);
    digitalWrite(DEALER_IN3_PIN, LOW);
    digitalWrite(DEALER_IN4_PIN, LOW);
    dealerMotorRunning = false;
  }

  // User defined types: stages of the dealing sequence.
  enum class DealStage {
    IDLE,
    PLAYER_CARDS,
    COMMUNITY_CARDS,
    TABLE_ROTATING,
    TABLE_SETTLING,
    MOTOR_RUNNING,
    WAITING,
    COMPLETE
  };

  DealStage dealStage = DealStage::IDLE;
  DealStage nextDealStage = DealStage::IDLE;
  DealStage cardTypeBeingDealt = DealStage::IDLE;
  DealStage tableCardType = DealStage::IDLE;

  int cardsPerPlayer = 0;
  int currentRound = 0;
  int currentPlayer = 1;
  int communityCard = 0;
  int commandedCardCount = 0;

  bool useDealerMotor = true;
  bool useTableMotor = false;
  unsigned long motorStartTime = 0;
  unsigned long waitStartTime = 0;
  unsigned long dealInterval = 0;

  // Mark the current dealing cycle complete only after the last pulse ends.
  void finishDealing() {
    stopDealerMotor();
    dealStage = DealStage::COMPLETE;
    useTableMotor = false;
    nextDealStage = DealStage::IDLE;

    Serial.print("Total card commands: ");
    Serial.println(commandedCardCount);
    if (useDealerMotor) {
      Serial.println("=== Dealing Complete (Motor Pulses; Cards Not Verified) ===");
    }
    else {
      Serial.println("=== Dealing Complete (Simulation) ===");
    }
  }

  // Choose the next card and the delay before it is commanded.
  void advanceCard() {
    if (cardTypeBeingDealt == DealStage::PLAYER_CARDS) {
      currentPlayer++;
      if (currentPlayer > currentPlayerNum) {
        currentPlayer = 1;
        currentRound++;
      }

      dealInterval = PLAYER_DEAL_INTERVAL_MS;
      if (currentRound >= cardsPerPlayer) {
        if (currentGame == "Texas Hold'em") {
          nextDealStage = DealStage::COMMUNITY_CARDS;
        }
        else {
          finishDealing();
          return;
        }
      }
      else {
        nextDealStage = DealStage::PLAYER_CARDS;
      }
    }
    else if (cardTypeBeingDealt == DealStage::COMMUNITY_CARDS) {
      communityCard++;
      if (communityCard >= TEXAS_COMMUNITY_CARD_COUNT) {
        finishDealing();
        return;
      }

      nextDealStage = DealStage::COMMUNITY_CARDS;
      dealInterval = (communityCard < 3)
          ? FLOP_DEAL_INTERVAL_MS
          : TURN_RIVER_INTERVAL_MS;
    }
    else {
      cancelDealCycle();
      return;
    }

    waitStartTime = millis();
    dealStage = DealStage::WAITING;
  }

  // Dispense only after table positioning and settling are complete.
  // In simulation mode, log the card without operating the dealer motor.
  void commandCard(DealStage cardType) {
    cardTypeBeingDealt = cardType;

    if (cardType == DealStage::PLAYER_CARDS) {
      Serial.print(useDealerMotor ? "Motor pulse: Card " : "SIMULATED: Card ");
      Serial.print(currentRound + 1);
      Serial.print(" to Player ");
      Serial.println(currentPlayer);
      // The requested player position is reached before this function runs.
    }
    else {
      if (communityCard == 0) Serial.println("Flop:");
      else if (communityCard == 3) Serial.println("Turn:");
      else if (communityCard == 4) Serial.println("River:");

      Serial.print(useDealerMotor ? "Motor pulse: Community card "
                                  : "SIMULATED: Community card ");
      Serial.println(communityCard + 1);
      // The provisional community-card target is the center of the arc.
    }

    if (useDealerMotor) {
      if (!startDealerMotor()) {
        Serial.println("ERROR: Could not start card motor pulse.");
        cancelDealCycle();
        return;
      }
      motorStartTime = millis();
      dealStage = DealStage::MOTOR_RUNNING;
    }
    else {
      commandedCardCount++;
      advanceCard();
    }
  }

  // Start the table move before allowing this card to be dispensed.
  // A target can already be reached; in that case we still settle briefly.
  void positionTableForCard(DealStage cardType) {
    tableCardType = cardType;
    bool accepted = false;
    if (cardType == DealStage::PLAYER_CARDS) {
      accepted = startPlayerRotation(currentPlayer, currentPlayerNum,
                                     TABLE_SPEED_DELAY_US);
    }
    else if (cardType == DealStage::COMMUNITY_CARDS) {
      accepted = startCommunityRotation(TABLE_SPEED_DELAY_US);
    }

    if (!accepted) {
      Serial.println("ERROR: Table positioning command rejected; no card dispensed.");
      cancelDealCycle();
      return;
    }

    dealStage = DealStage::TABLE_ROTATING;
  }
}

// Initialize the motor without starting it.
void initDealerMotor() {
  if (dealerMotorInitialized) return;

  pinMode(DEALER_IN3_PIN, OUTPUT);
  pinMode(DEALER_IN4_PIN, OUTPUT);
  pinMode(DEALER_EN2_PIN, OUTPUT);
  disableDealerMotor();

  dealerMotorInitialized = true;
  Serial.println("Dealer motor initialized (OFF).");
}

// Start the dispenser motor at the speed used during our last test.
bool startDealerMotor() {
  if (!dealerMotorInitialized) {
    Serial.println("ERROR: Dealer motor not initialized.");
    return false;
  }
  if (dealerMotorRunning) {
    Serial.println("Dealer motor is already running.");
    return false;
  }

  digitalWrite(DEALER_IN3_PIN, HIGH);
  digitalWrite(DEALER_IN4_PIN, LOW);
  analogWrite(DEALER_EN2_PIN, DEALER_MOTOR_SPEED);

  dealerMotorRunning = true;
  Serial.println("Dealer motor running...");
  return true;
}

// Stop the dispenser motor; it may coast after the output is disabled.
void stopDealerMotor() {
  if (!dealerMotorInitialized) return;

  const bool wasRunning = dealerMotorRunning;
  disableDealerMotor();
  if (wasRunning) Serial.println("Dealer motor stopped.");
}

// Start a game-specific deal. The default enables the physical motor;
// pass false to test game rules using only Serial Monitor output.
bool beginDealCycle(bool activateMotor, bool activateTable) {
  if (dealStage == DealStage::PLAYER_CARDS ||
      dealStage == DealStage::COMMUNITY_CARDS ||
      dealStage == DealStage::TABLE_ROTATING ||
      dealStage == DealStage::TABLE_SETTLING ||
      dealStage == DealStage::MOTOR_RUNNING ||
      dealStage == DealStage::WAITING) {
    Serial.println("Dealing is already running.");
    return false;
  }

  dealStage = DealStage::IDLE;
  if (activateMotor && !dealerMotorInitialized) {
    Serial.println("ERROR: Dealer motor not initialized.");
    return false;
  }
  if (dealerMotorRunning) {
    Serial.println("ERROR: Dealer motor is already running.");
    return false;
  }
  if (activateTable && (!isTableHomeKnown() || isTableRotationRunning())) {
    Serial.println("ERROR: Align Player 1 and send TABLE_HOME before coordinated dealing.");
    return false;
  }

  if (currentPlayerNum < MIN_PLAYER_COUNT ||
      currentPlayerNum > MAX_PLAYER_COUNT) {
    Serial.println("ERROR: Invalid player count.");
    return false;
  }

  if (currentGame == "Texas Hold'em") {
    cardsPerPlayer = 2;
  }
  else if (currentGame == "Go Fish") {
    cardsPerPlayer = (currentPlayerNum <= 3) ? 7 : 5;
  }
  else if (currentGame == "Crazy 8's") {
    cardsPerPlayer = (currentPlayerNum == 2) ? 7 : 5;
  }
  else if (currentGame == "King's Corners") {
    cardsPerPlayer = 7;
  }
  else {
    Serial.println("ERROR: Unsupported game.");
    return false;
  }

  const int communityCardCount =
      (currentGame == "Texas Hold'em") ? TEXAS_COMMUNITY_CARD_COUNT : 0;
  if (cardsPerPlayer * currentPlayerNum + communityCardCount > DECK_SIZE) {
    Serial.println("ERROR: Not enough cards in a 52-card deck.");
    return false;
  }

  currentRound = 0;
  currentPlayer = 1;
  communityCard = 0;
  commandedCardCount = 0;
  motorStartTime = 0;
  waitStartTime = 0;
  dealInterval = 0;
  useDealerMotor = activateMotor;
  useTableMotor = activateTable;
  nextDealStage = DealStage::IDLE;
  cardTypeBeingDealt = DealStage::IDLE;
  tableCardType = DealStage::IDLE;
  dealStage = DealStage::PLAYER_CARDS;

  if (useTableMotor) {
    Serial.println(useDealerMotor
        ? "=== Dealing Started (Table + Motor Pulses) ==="
        : "=== Dealing Started (Table + Simulated Cards) ===");
  }
  else {
    Serial.println(useDealerMotor ? "=== Dealing Started (Motor Pulses) ==="
                                  : "=== Dealing Started (Simulation) ===");
  }
  return true;
}

// Run the deal without delay(), including the timed physical motor pulses.
void updateDealCycle() {
  const unsigned long currentTime = millis();

  switch (dealStage) {
    case DealStage::PLAYER_CARDS:
      if (useTableMotor) positionTableForCard(DealStage::PLAYER_CARDS);
      else commandCard(DealStage::PLAYER_CARDS);
      break;

    case DealStage::COMMUNITY_CARDS:
      if (useTableMotor) positionTableForCard(DealStage::COMMUNITY_CARDS);
      else commandCard(DealStage::COMMUNITY_CARDS);
      break;

    case DealStage::TABLE_ROTATING:
      // Unlike the standalone table tests, the dealer updates the step pulses
      // while it owns the table. Never run both update paths simultaneously.
      if (isTableRotationRunning()) updateTableRotation();
      if (!isTableRotationRunning()) {
        waitStartTime = millis();
        dealStage = DealStage::TABLE_SETTLING;
      }
      break;

    case DealStage::TABLE_SETTLING:
      if (currentTime - waitStartTime >= TABLE_SETTLE_TIME_MS) {
        // No encoder/alarm verification is available to the Mega yet.
        // This means commanded pulse completion, not measured arrival.
        commandCard(tableCardType);
      }
      break;

    case DealStage::MOTOR_RUNNING:
      if (currentTime - motorStartTime >= DEALER_MOTOR_RUN_MS) {
        stopDealerMotor();
        commandedCardCount++;
        advanceCard();
      }
      break;

    case DealStage::WAITING:
      if (currentTime - waitStartTime >= dealInterval) {
        dealStage = nextDealStage;
      }
      break;

    default:
      break;
  }
}

bool dealCycleFinished() {
  return dealStage == DealStage::COMPLETE;
}

// Stop any dispensing pulse and discard an incomplete dealing cycle.
void cancelDealCycle() {
  stopDealerMotor();
  if (isTableRotationRunning()) stopTableRotation();
  useTableMotor = false;
  dealStage = DealStage::IDLE;
  nextDealStage = DealStage::IDLE;
  cardTypeBeingDealt = DealStage::IDLE;
  tableCardType = DealStage::IDLE;
  cardsPerPlayer = 0;
  currentRound = 0;
  currentPlayer = 1;
  communityCard = 0;
  commandedCardCount = 0;
  motorStartTime = 0;
  waitStartTime = 0;
  dealInterval = 0;
  Serial.println("Dealing cancelled.");
}
