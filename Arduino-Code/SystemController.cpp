#include <Arduino.h>
#include "SystemController.h"
#include "Collection.h"
#include "Shuffle.h"
#include "Dealer.h"
#include "GameState.h"
#include "TableMotor.h"

namespace {
  // These match the previously tested table-positioning and stage timings.
  constexpr unsigned int TABLE_SPEED_DELAY_US = 1500;
  constexpr unsigned long TABLE_SETTLE_TIME_MS = 150UL;
  constexpr unsigned long COLLECTION_SETTLE_TIME_MS = 500UL;
  constexpr unsigned long SHUFFLE_SETTLE_TIME_MS = 500UL;

  enum class CycleStage {
    IDLE,
    COLLECTION_POSITIONING,
    COLLECTION_POSITION_SETTLE,
    COLLECTING,
    COLLECTION_SETTLE,
    SHUFFLING,
    SHUFFLE_SETTLE,
    DEALING
  };

  CycleStage cycleStage = CycleStage::IDLE;
  unsigned long stageStartTime = 0;
  int collectionPlayer = 1;

  // The collection paddles should have finished and returned to their
  // commanded home positions before we ever start a table movement.
  bool positionForCollectionPlayer() {
    Serial.print("Collection: positioning table for Player ");
    Serial.print(collectionPlayer);
    Serial.print(" / ");
    Serial.println(currentPlayerNum);

    if (!startPlayerRotation(collectionPlayer, currentPlayerNum,
                             TABLE_SPEED_DELAY_US)) {
      Serial.println("ERROR: Collection table positioning rejected.");
      return false;
    }

    // startPlayerRotation() returns true even when already at the target.
    // In both cases, wait for any motion and then settle before sweeping.
    cycleStage = CycleStage::COLLECTION_POSITIONING;
    return true;
  }
}

void initSystemController() {
  cycleStage = CycleStage::IDLE;
  stageStartTime = 0;
  collectionPlayer = 1;
  Serial.println("System Controller initialized.");
}

bool isFullCycleRunning() {
  return cycleStage != CycleStage::IDLE;
}

const char* getSystemStageName() {
  switch (cycleStage) {
    case CycleStage::IDLE: return "IDLE";
    case CycleStage::COLLECTION_POSITIONING: return "POSITIONING FOR COLLECTION";
    case CycleStage::COLLECTION_POSITION_SETTLE: return "COLLECTION TABLE SETTLING";
    case CycleStage::COLLECTING: return "COLLECTING";
    case CycleStage::COLLECTION_SETTLE: return "COLLECTION SETTLING";
    case CycleStage::SHUFFLING: return "SHUFFLING";
    case CycleStage::SHUFFLE_SETTLE: return "SHUFFLE SETTLING";
    case CycleStage::DEALING: return "DEALING";
  }
  return "UNKNOWN";
}

bool beginFullCycle() {
  if (isFullCycleRunning()) {
    Serial.println("ERROR: System already running.");
    return false;
  }

  if (currentGame == "" || currentPlayerNum < 2 || currentPlayerNum > 10) {
    Serial.println("ERROR: Invalid game or player count.");
    return false;
  }

  // No automatic homing sensor is fitted: TABLE_HOME is a manual reference.
  // Preserve the table's tracked position between hands, returning to
  // Player 1 at the beginning of each new collection sequence.
  if (!isTableHomeKnown() || isTableRotationRunning()) {
    Serial.println("ERROR: Table must be homed and stationary before starting.");
    return false;
  }

  collectionPlayer = 1;
  stageStartTime = 0;
  Serial.println("=== System Cycle Start ===");

  if (!positionForCollectionPlayer()) {
    cycleStage = CycleStage::IDLE;
    return false;
  }
  return true;
}

void updateFullCycle() {
  const unsigned long currentTime = millis();

  switch (cycleStage) {
    case CycleStage::IDLE:
      break;

    case CycleStage::COLLECTION_POSITIONING:
      // This update belongs to the full-cycle controller; do not also
      // update the table through a standalone test while a cycle is active.
      if (isTableRotationRunning()) updateTableRotation();
      if (!isTableRotationRunning()) {
        stageStartTime = millis();
        cycleStage = CycleStage::COLLECTION_POSITION_SETTLE;
      }
      break;

    case CycleStage::COLLECTION_POSITION_SETTLE:
      if (currentTime - stageStartTime >= TABLE_SETTLE_TIME_MS) {
        Serial.print("Collection: starting five paddle sweeps for Player ");
        Serial.println(collectionPlayer);
        startCollection();
        cycleStage = CycleStage::COLLECTING;
      }
      break;

    case CycleStage::COLLECTING:
      runCollectionCycle();
      if (collectionCycleFinished()) {
        Serial.print("Collection complete for Player ");
        Serial.print(collectionPlayer);
        Serial.print(" / ");
        Serial.println(currentPlayerNum);
        stageStartTime = millis();
        cycleStage = CycleStage::COLLECTION_SETTLE;
      }
      break;

    case CycleStage::COLLECTION_SETTLE:
      if (currentTime - stageStartTime >= COLLECTION_SETTLE_TIME_MS) {
        if (collectionPlayer < currentPlayerNum) {
          ++collectionPlayer;
          if (!positionForCollectionPlayer()) {
            cancelFullCycle();
          }
        } else {
          Serial.println("All players collected. Starting shuffle...");
          beginShuffleCycle();
          cycleStage = CycleStage::SHUFFLING;
        }
      }
      break;

    case CycleStage::SHUFFLING:
      updateShuffleCycle();
      if (shuffleCycleFinished()) {
        stageStartTime = millis();
        cycleStage = CycleStage::SHUFFLE_SETTLE;
      }
      break;

    case CycleStage::SHUFFLE_SETTLE:
      if (currentTime - stageStartTime >= SHUFFLE_SETTLE_TIME_MS) {
        Serial.println("Starting coordinated table + dealer sequence...");
        if (beginDealCycle(true, true)) {
          cycleStage = CycleStage::DEALING;
        } else {
          Serial.println("ERROR: Could not start coordinated dealer.");
          cancelFullCycle();
        }
      }
      break;

    case CycleStage::DEALING:
      updateDealCycle();
      if (dealCycleFinished()) {
        cycleStage = CycleStage::IDLE;
        stageStartTime = 0;
        collectionPlayer = 1;
        Serial.println("=== System Cycle Complete ===");
      }
      break;
  }
}

void cancelFullCycle() {
  Serial.println("=== SYSTEM STOP REQUESTED ===");

  // Software STOP holds the last servo commands; it cannot force the
  // physical paddles to a safe position if power is removed or jammed.
  stopCollection();

  // A stop during collection-positioning invalidates the table's software
  // home reference, as the exact stopped position cannot be trusted.
  if (isTableRotationRunning()) stopTableRotation();

  cancelShuffleCycle();
  cancelDealCycle();

  cycleStage = CycleStage::IDLE;
  stageStartTime = 0;
  collectionPlayer = 1;

  Serial.println("All software cycles cancelled.");
  Serial.println("System returned to IDLE.");
}
