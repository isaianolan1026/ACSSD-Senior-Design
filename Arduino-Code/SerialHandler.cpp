#include <Arduino.h>
#include <string.h>
#include "SerialHandler.h"
#include "GameState.h"
#include "SystemController.h"
#include "Collection.h"
#include "Shuffle.h"
#include "Dealer.h"
#include "TableMotor.h"

// Processes the card game selection or special commands.
// Returns true if the game selection expects a player number input.
bool sendData(String gameData) {

  Serial.print("Received: ");
  Serial.println(gameData);

  if (gameData.startsWith("TexasPage1")) {
    Serial.println("Texas Hold'em selected!");
    currentGame = "Texas Hold'em";
    return true;
  } else if (gameData.startsWith("FishPage1")) {
    Serial.println("Go Fish selected!");
    currentGame = "Go Fish";
    return true;
  } else if (gameData.startsWith("CrazyPage1")) {
    Serial.println("Crazy 8's selected!");
    currentGame = "Crazy 8's";
    return true;
  } else if (gameData.startsWith("KingPage1")) {
    Serial.println("King's Corners selected!");
    currentGame = "King's Corners";
    return true;
  } else if (gameData.startsWith("EndHand")) {
    endOfHand();
    return false;
  } else if (gameData.startsWith("EndGame")) {
    endOfGame();
    return false;
  } else {
    Serial.println("Unknown or invalid data format!");
    return false;
  }
}

static char nextionBuffer[40];
static uint8_t nextionLength = 0;
static uint8_t ffCount = 0;
static bool invalidFrame = false;
static bool stopLatched = false;

// Standalone hardware tests do not advance the main system controller.
static bool collectionTestRunning = false;
static bool tableTestRunning = false;
static bool shuffleTestRunning = false;
static bool dealerTestRunning = false;
static bool dealerTestUsesMotor = false;
static bool dealerTestUsesTable = false;
static bool dealerMotorTestRunning = false;
static unsigned long dealerMotorTestStartTime = 0;
// Short hardware test pulse only; not a calibrated one-card dispense.
static constexpr unsigned long DEALER_MOTOR_TEST_MS = 250UL;
// A longer no-card pulse makes the STOP test easy to interrupt manually.
static constexpr unsigned long DEALER_STOP_TEST_MS = 2500UL;
static unsigned long dealerMotorTestDurationMs = DEALER_MOTOR_TEST_MS;
static bool fullCycleTestRunning = false;
static String previousGame = "";
static int previousPlayerCount = 0;
static String previousFullCycleGame = "";
static int previousFullCyclePlayerCount = 0;

// Restore the normal game selection after a standalone dealer test.
static void finishDealerTest() {
  if (!dealerTestRunning) return;

  currentGame = previousGame;
  currentPlayerNum = previousPlayerCount;
  dealerTestRunning = false;
  dealerTestUsesMotor = false;
  dealerTestUsesTable = false;
}

// Restore the touchscreen selections after the complete-system test.
static void finishFullCycleTest() {
  if (!fullCycleTestRunning) return;

  currentGame = previousFullCycleGame;
  currentPlayerNum = previousFullCyclePlayerCount;
  fullCycleTestRunning = false;
}

enum class CollectShuffleTestStage {
  IDLE,
  COLLECTING,
  COLLECTION_SETTLE,
  SHUFFLING
};

static CollectShuffleTestStage collectShuffleTestStage = CollectShuffleTestStage::IDLE;
static unsigned long collectShuffleStartTime = 0;

// Keep test commands separate from the automatic game cycle.
static bool testRunning() {
  return tableTestRunning ||
         collectionTestRunning ||
         shuffleTestRunning ||
         dealerTestRunning ||
         dealerMotorTestRunning ||
         fullCycleTestRunning ||
         collectShuffleTestStage != CollectShuffleTestStage::IDLE;
}

// Handle touchscreen commands and shared diagnostic commands.
static void processNextionCommand(const char* data) {
  String command(data);
  command.trim();

  if (command.length() == 0) return;

  Serial.print("Nextion command: ");
  Serial.println(command);

  // STOP always takes priority, including during any standalone test.
  if (command == "STOP") {
    collectionTestRunning = false;
    tableTestRunning = false;
    stopTableRotation();
    shuffleTestRunning = false;
    collectShuffleTestStage = CollectShuffleTestStage::IDLE;
    collectShuffleStartTime = 0;
    finishDealerTest();
    // Stop the hardware test immediately; cancelFullCycle() also stops it.
    dealerMotorTestRunning = false;
    dealerMotorTestStartTime = 0;
    dealerMotorTestDurationMs = DEALER_MOTOR_TEST_MS;
    stopDealerMotor();
    stopLatched = true;
    cancelFullCycle();
    finishFullCycleTest();
    Serial.println("System STOPPED. RESET required.");
    return;
  }

  // RESET releases the software stop latch when the system is idle.
  if (command == "RESET") {
    if (!isFullCycleRunning() && !testRunning()) {
      stopLatched = false;
      Serial.println("System ready.");
    }
    return;
  }

  // Report current ACCSD operating status.
  if (command == "STATUS") {
    Serial.println("ACCSD Status: ");

    if (stopLatched) {
      Serial.println("STOPPED");
    } else if (collectShuffleTestStage == CollectShuffleTestStage::COLLECTING) {
      Serial.println("COLLECT_SHUFFLE TEST: COLLECTING");
    } else if (collectShuffleTestStage == CollectShuffleTestStage::COLLECTION_SETTLE) {
      Serial.println("COLLECT_SHUFFLE TEST: WAITING TO SHUFFLE");
    } else if (collectShuffleTestStage == CollectShuffleTestStage::SHUFFLING) {
      Serial.println("COLLECT_SHUFFLE TEST: SHUFFLING");
    } else if (tableTestRunning) {
      Serial.println("TABLE TEST RUNNING");
    } else if (collectionTestRunning) {
      Serial.println("COLLECTION TEST RUNNING");
    } else if (shuffleTestRunning) {
      Serial.println("SHUFFLE TEST RUNNING");
    } else if (dealerTestRunning) {
      if (dealerTestUsesTable) {
        Serial.println(dealerTestUsesMotor
            ? "DEALER + TABLE TEST RUNNING (MOTOR PULSES)"
            : "DEALER + TABLE TEST RUNNING (SIMULATED CARDS)");
      }
      else {
        Serial.println(dealerTestUsesMotor
            ? "DEALER TEST RUNNING (MOTOR PULSES)"
            : "DEALER TEST RUNNING (SIMULATION)");
      }
    } else if (dealerMotorTestRunning) {
      Serial.println("DEALER MOTOR TEST RUNNING (HARDWARE)");
    } else if (fullCycleTestRunning) {
      Serial.print("FULL CYCLE TEST: ");
      Serial.println(getSystemStageName());
    } else {
      Serial.println(getSystemStageName());
    }
    Serial.print("Table software home: ");
    Serial.println(isTableHomeKnown() ? "SET" : "NOT SET");
    Serial.print("Table commanded pulses from reference: ");
    Serial.println(getTablePosition());
    return;
  }

  // Prevent automatic restarting after STOP.
  if (stopLatched) {
    Serial.println("Command rejected: System stopped.");
    return;
  }

  // Standalone tests must not overlap a regular game cycle.
  if (testRunning()) {
    Serial.println("BUSY: Standalone test in progress.");
    return;
  }

  // Reject regular commands while operating.
  if (isFullCycleRunning()) {
    Serial.println("BUSY: System cycle in progress.");
    return;
  }

  // Process game selections and special commands.
  if (isAlpha(command[0])) {
    sendData(command);
    return;
  }

  // Validate player-count input.
  int playerCount = 0;

  for (unsigned int i = 0; i < command.length(); i++) {
    char c = command[i];

    if (c < '0' || c > '9') {
      Serial.println("ERROR: Invalid number format.");
      return;
    }

    playerCount = playerCount * 10 + (c - '0');

    if (playerCount > 10) {
      Serial.println("ERROR: Player count too high.");
      return;
    }
  }

  if (currentGame == "" ||
      playerCount < 2 ||
      playerCount > 10) {
    Serial.println("ERROR: Invalid game or player count.");
    return;
  }

  currentPlayerNum = playerCount;
  playerNumData(currentPlayerNum);

  beginFullCycle();
}

// Process one complete serial message.
static void finishNextionFrame() {
  if (invalidFrame) {
    Serial.println("ERROR: Invalid Nextion message.");
  }
  else if (nextionLength > 0) {
    nextionBuffer[nextionLength] = '\0';
    processNextionCommand(nextionBuffer);
  }

  nextionLength = 0;
  invalidFrame = false;
}

// Read incoming Nextion bytes without waiting.
void pollNextion() {
  while (Serial1.available() > 0) {
    int incomingByte = Serial1.read();

    // Support three consecutive 0xFF bytes.
    if (incomingByte == 0xFF) {
      ffCount++;

      if (ffCount >= 3) {
        finishNextionFrame();
        ffCount = 0;
      }
      continue;
    }

    ffCount = 0;

    // Support newline-terminated commands.
    if (incomingByte == '\n') {
      finishNextionFrame();
      continue;
    }

    if (incomingByte == '\r') {
      continue;
    }

    // Reject non-printable/binary data.
    if (incomingByte < 32 || incomingByte > 126) {
      invalidFrame = true;
      continue;
    }

    // Prevent buffer overflow.
    if (nextionLength < sizeof(nextionBuffer) - 1) {
      nextionBuffer[nextionLength++] = (char)incomingByte;
    }
    else {
      invalidFrame = true;
    }
  }
}

// USB test commands must fit, including TEST_DEALER_PHYSICAL.
static char debugBuffer[32];
static uint8_t debugLength = 0;
static bool debugOverflow = false;

// Move the table by a selected number of commanded pulses.
// At 1600 pulses/rev, 20 = 4.5 degrees and 400 = 90 degrees.
// These are motor-shaft angles, assuming a 1:1 mechanical drive.
static void startTableTest(long steps) {
  if (stopLatched || testRunning() || isFullCycleRunning()) {
    Serial.println("BUSY or STOPPED: Table test rejected.");
    return;
  }
  if (startTableRotation(steps, 1500)) {
    tableTestRunning = true;
    Serial.print("TEST_TABLE started. Relative pulses: ");
    Serial.println(steps);
  }
}

// Record a software-only reference after manually aligning the table
// with Player 1. This command does NOT physically move or home the motor.
static void setTableHomeTest() {
  if (stopLatched || testRunning() || isFullCycleRunning() || isTableRotationRunning()) {
    Serial.println("BUSY or STOPPED: TABLE_HOME rejected.");
    return;
  }
  setTableHome();
  Serial.println("TABLE_HOME: Current position is Player 1 / 0 degrees (software only).");
}

// Command one of four evenly spaced positions over the half-table arc.
static void startPlayerTest(int playerNum) {
  if (stopLatched || testRunning() || isFullCycleRunning()) {
    Serial.println("BUSY or STOPPED: Player test rejected.");
    return;
  }

  if (!startPlayerRotation(playerNum, 4, 1500)) return;

  if (isTableRotationRunning()) {
    tableTestRunning = true;
    Serial.print("TEST_PLAYER_");
    Serial.print(playerNum);
    Serial.println(" started (half-table positioning).");
  }
}

// Start the elbow sweep test without starting a regular ACCSD cycle.
static void startCollectionTest() {
  if (stopLatched) {
    Serial.println("Command rejected: System stopped. Send RESET first.");
    return;
  }

  if (testRunning() || isFullCycleRunning()) {
    Serial.println("BUSY: A standalone test or system cycle is running.");
    return;
  }

  startCollection();
  collectionTestRunning = true;
  Serial.println("TEST_COLLECTION started: elbow paddles only.");
}

// Start a timed shuffle test without entering the full ACCSD cycle.
static void startShuffleTest() {
  if (stopLatched) {
    Serial.println("Command rejected: System stopped. Send RESET first.");
    return;
  }

  if (testRunning() || isFullCycleRunning()) {
    Serial.println("BUSY: A standalone test or system cycle is running.");
    return;
  }

  beginShuffleCycle();
  shuffleTestRunning = true;
  Serial.println("TEST_SHUFFLE started: shuffle motor only.");
}

// Test the full handoff from collection to shuffle, but never start dealing.
static void startCollectShuffleTest() {
  if (stopLatched) {
    Serial.println("Command rejected: System stopped. Send RESET first.");
    return;
  }

  if (testRunning() || isFullCycleRunning()) {
    Serial.println("BUSY: A standalone test or system cycle is running.");
    return;
  }

  startCollection();
  collectShuffleTestStage = CollectShuffleTestStage::COLLECTING;
  Serial.println("TEST_COLLECT_SHUFFLE started: collection then shuffle only.");
}

// Test dealing for four players in Texas Hold'em.
// Choose simulation-only or one physical motor pulse per card.
static void startDealerTest(bool activateMotor, const char* gameName = "Texas Hold'em",
                            int numberOfPlayers = 4, bool activateTable = false) {
  if (stopLatched) {
    Serial.println("Command rejected: System stopped. Send RESET first.");
    return;
  }

  if (testRunning() || isFullCycleRunning()) {
    Serial.println("BUSY: A standalone test or system cycle is running.");
    return;
  }

  // Preserve the game and player selections used by the touchscreen.
  previousGame = currentGame;
  previousPlayerCount = currentPlayerNum;

  currentGame = gameName;
  currentPlayerNum = numberOfPlayers;

  if (!beginDealCycle(activateMotor, activateTable)) {
    currentGame = previousGame;
    currentPlayerNum = previousPlayerCount;
    Serial.println(activateMotor
        ? "ERROR: TEST_DEALER_PHYSICAL could not start."
        : "ERROR: TEST_DEALER could not start.");
    return;
  }

  dealerTestRunning = true;
  dealerTestUsesMotor = activateMotor;
  dealerTestUsesTable = activateTable;
  if (activateTable) {
    Serial.println(activateMotor
        ? "TEST_DEAL_TABLE started: table rotation + dealer motor pulses."
        : "TEST_DEAL_TABLE_DRY started: table rotation, NO dealer motor pulses.");
    Serial.println("Community position is provisional: 90 degrees from Player 1.");
    return;
  }
  Serial.print(activateMotor ? "TEST_DEALER_PHYSICAL started: "
                             : "TEST_DEALER started: ");
  Serial.print(currentGame);
  Serial.print(", ");
  Serial.print(currentPlayerNum);
  Serial.println(activateMotor ? " players (motor pulses; cards not verified)."
                               : " players (simulation only).");
}

// Test a single 250-ms dealer motor pulse without running game logic.
// This does not start the collection or shuffling mechanisms.
static void startDealerMotorTest(unsigned long durationMs = DEALER_MOTOR_TEST_MS) {
  if (stopLatched) {
    Serial.println("Command rejected: System stopped. Send RESET first.");
    return;
  }

  if (testRunning() || isFullCycleRunning()) {
    Serial.println("BUSY: A standalone test or system cycle is running.");
    return;
  }

  if (!startDealerMotor()) {
    Serial.println("ERROR: TEST_DEALER_MOTOR could not start.");
    return;
  }

  dealerMotorTestStartTime = millis();
  dealerMotorTestDurationMs = durationMs;
  dealerMotorTestRunning = true;
  if (durationMs == DEALER_STOP_TEST_MS) {
    Serial.println("TEST_DEALER_STOP started: send STOP while motor turns (2.5-second maximum).");
  }
  else {
    Serial.println("TEST_DEALER_MOTOR started: 250-ms motor pulse.");
  }
}

// Test all three stages through the real SystemController.
// The dealing stage now activates the motor (no table positioning yet).
static void startFullCycleTest() {
  if (stopLatched) {
    Serial.println("Command rejected: System stopped. Send RESET first.");
    return;
  }

  if (testRunning() || isFullCycleRunning()) {
    Serial.println("BUSY: A standalone test or system cycle is running.");
    return;
  }

  // Preserve any selections made on the Nextion display.
  previousFullCycleGame = currentGame;
  previousFullCyclePlayerCount = currentPlayerNum;

  currentGame = "Texas Hold'em";
  currentPlayerNum = 4;

  if (!beginFullCycle()) {
    currentGame = previousFullCycleGame;
    currentPlayerNum = previousFullCyclePlayerCount;
    Serial.println("ERROR: TEST_FULL_CYCLE could not start.");
    return;
  }

  fullCycleTestRunning = true;
  Serial.println("TEST_FULL_CYCLE started: Texas Hold'em, 4 players.");
}

// Process USB Serial Monitor commands and advance the standalone tests.
// This function must be called on every pass through loop().
void pollDebugSerial() {
  while (Serial.available() > 0) {
    char incoming = (char)Serial.read();

    // Process a completed command.
    if (incoming == '\n' || incoming == '\r') {
      if (debugOverflow) {
        Serial.println("ERROR: Debug command too long.");
      }
      else if (debugLength > 0) {
        debugBuffer[debugLength] = '\0';

        if (strcmp(debugBuffer, "TEST_TABLE_FWD") == 0) {
          startTableTest(20);
        }
        else if (strcmp(debugBuffer, "TEST_TABLE_REV") == 0) {
          startTableTest(-20);
        }
        else if (strcmp(debugBuffer, "TEST_TABLE_90") == 0) {
          startTableTest(400);
        }
        else if (strcmp(debugBuffer, "TEST_TABLE_90_REV") == 0) {
          startTableTest(-400);
        }
        else if (strcmp(debugBuffer, "TABLE_HOME") == 0) {
          setTableHomeTest();
        }
        else if (strcmp(debugBuffer, "TEST_PLAYER_1") == 0) {
          startPlayerTest(1);
        }
        else if (strcmp(debugBuffer, "TEST_PLAYER_2") == 0) {
          startPlayerTest(2);
        }
        else if (strcmp(debugBuffer, "TEST_PLAYER_3") == 0) {
          startPlayerTest(3);
        }
        else if (strcmp(debugBuffer, "TEST_PLAYER_4") == 0) {
          startPlayerTest(4);
        }
        else if (strcmp(debugBuffer, "TEST_COLLECTION") == 0) {
          startCollectionTest();
        }
        else if (strcmp(debugBuffer, "TEST_SHUFFLE") == 0) {
          startShuffleTest();
        }
        else if (strcmp(debugBuffer, "TEST_COLLECT_SHUFFLE") == 0) {
          startCollectShuffleTest();
        }
        else if (strcmp(debugBuffer, "TEST_DEALER") == 0) {
          startDealerTest(false);
        }
        else if (strcmp(debugBuffer, "TEST_DEALER_PHYSICAL") == 0) {
          startDealerTest(true);
        }
        else if (strcmp(debugBuffer, "TEST_DEAL_TABLE_DRY") == 0) {
          startDealerTest(false, "Texas Hold'em", 4, true);
        }
        else if (strcmp(debugBuffer, "TEST_DEAL_TABLE") == 0) {
          startDealerTest(true, "Texas Hold'em", 4, true);
        }
        else if (strcmp(debugBuffer, "TEST_GOFISH_3") == 0) {
          startDealerTest(false, "Go Fish", 3);
        }
        else if (strcmp(debugBuffer, "TEST_GOFISH_4") == 0) {
          startDealerTest(false, "Go Fish", 4);
        }
        else if (strcmp(debugBuffer, "TEST_CRAZY8_2") == 0) {
          startDealerTest(false, "Crazy 8's", 2);
        }
        else if (strcmp(debugBuffer, "TEST_CRAZY8_4") == 0) {
          startDealerTest(false, "Crazy 8's", 4);
        }
        else if (strcmp(debugBuffer, "TEST_KINGS_4") == 0) {
          startDealerTest(false, "King's Corners", 4);
        }
        else if (strcmp(debugBuffer, "TEST_DEALER_MOTOR") == 0) {
          startDealerMotorTest();
        }
        else if (strcmp(debugBuffer, "TEST_DEALER_STOP") == 0) {
          startDealerMotorTest(DEALER_STOP_TEST_MS);
        }
        else if (strcmp(debugBuffer, "TEST_FULL_CYCLE") == 0) {
          startFullCycleTest();
        }
        else if (strcmp(debugBuffer, "STATUS") == 0 ||
                 strcmp(debugBuffer, "STOP") == 0 ||
                 strcmp(debugBuffer, "RESET") == 0) {
          processNextionCommand(debugBuffer);
        }
        else {
          Serial.println("Unknown USB debug command.");
        }
      }

      debugLength = 0;
      debugOverflow = false;
      continue;
    }

    // Discard oversized commands.
    if (debugOverflow) {
      continue;
    }

    if (debugLength < sizeof(debugBuffer) - 1) {
      debugBuffer[debugLength++] = incoming;
    }
    else {
      debugOverflow = true;
    }
  }

  // Update table pulses without blocking USB STOP processing.
  if (tableTestRunning) {
    updateTableRotation();
    if (!isTableRotationRunning()) {
      tableTestRunning = false;
      Serial.print("TEST_TABLE finished. Commanded position: ");
      Serial.println(getTablePosition());
    }
  }

  // The full-cycle controller remains idle during TEST_COLLECTION.
  // Run only the elbow collection module until all five cycles finish.
  if (collectionTestRunning) {
    runCollectionCycle();

    if (collectionCycleFinished()) {
      collectionTestRunning = false;
      Serial.println("TEST_COLLECTION finished. Shuffle and dealing not started.");
    }
  }

  // Advance the shuffle-only test independently of SystemController.
  if (shuffleTestRunning) {
    updateShuffleCycle();

    if (shuffleCycleFinished()) {
      shuffleTestRunning = false;
      Serial.println("TEST_SHUFFLE finished. Collection and dealing not started.");
    }
  }

  // Collection-to-shuffle integration test; no calls to the dealer.
  switch (collectShuffleTestStage) {
    case CollectShuffleTestStage::COLLECTING:
      runCollectionCycle();

      if (collectionCycleFinished()) {
        Serial.println("TEST_COLLECT_SHUFFLE: Collection complete.");
        collectShuffleStartTime = millis();
        collectShuffleTestStage = CollectShuffleTestStage::COLLECTION_SETTLE;
      }
      break;

    case CollectShuffleTestStage::COLLECTION_SETTLE:
      // Match the 500-ms gap used by SystemController.
      if (millis() - collectShuffleStartTime >= 500UL) {
        Serial.println("TEST_COLLECT_SHUFFLE: Starting shuffle...");
        beginShuffleCycle();
        collectShuffleTestStage = CollectShuffleTestStage::SHUFFLING;
      }
      break;

    case CollectShuffleTestStage::SHUFFLING:
      updateShuffleCycle();

      if (shuffleCycleFinished()) {
        collectShuffleTestStage = CollectShuffleTestStage::IDLE;
        collectShuffleStartTime = 0;
        Serial.println("TEST_COLLECT_SHUFFLE finished. Dealing not started.");
      }
      break;

    default:
      break;
  }

  // Advance simulated or physical dealer commands without blocking.
  if (dealerTestRunning) {
    updateDealCycle();

    if (dealCycleFinished()) {
      const bool usedMotor = dealerTestUsesMotor;
      const bool usedTable = dealerTestUsesTable;
      finishDealerTest();
      if (usedTable) {
        Serial.println(usedMotor
            ? "TEST_DEAL_TABLE finished. Positions commanded; cards not verified."
            : "TEST_DEAL_TABLE_DRY finished. Table commands only; dealer motor not run.");
      }
      else {
        Serial.println(usedMotor
            ? "TEST_DEALER_PHYSICAL finished. Motor pulses only; cards not verified."
            : "TEST_DEALER finished. Collection and shuffling not started.");
      }
    }
  }

  // Automatically stop the dealer motor after one short test pulse.
  if (dealerMotorTestRunning &&
      millis() - dealerMotorTestStartTime >= dealerMotorTestDurationMs) {
    const bool stopTest = (dealerMotorTestDurationMs == DEALER_STOP_TEST_MS);
    stopDealerMotor();
    dealerMotorTestRunning = false;
    dealerMotorTestStartTime = 0;
    dealerMotorTestDurationMs = DEALER_MOTOR_TEST_MS;
    Serial.println(stopTest
        ? "TEST_DEALER_STOP timed out; motor stopped automatically."
        : "TEST_DEALER_MOTOR finished. No game cards simulated.");
  }

  // updateFullCycle() is called from the main .ino loop.
  // When it returns the controller to IDLE, restore game selections.
  if (fullCycleTestRunning && !isFullCycleRunning()) {
    finishFullCycleTest();
    Serial.println("TEST_FULL_CYCLE finished. Collection/shuffle + dealer motor pulses (cards not verified).");
  }
}
