// ACCSD: Collector paddle control
// Purpose: Drives the both elbow servos smoothly without blocking the controller
// Five right then left cycles are used per player.
// Coding Conventions: Descriptive names, upper snake case for constant and global variables, 
// enum values and nonblocking operations.

#include <Arduino.h>
#include <Servo.h>
#include "Collection.h"

namespace {
  // Constants: Elbow servo settings.
  constexpr uint8_t LEFT_PIN = 4;
  constexpr uint8_t RIGHT_PIN = 5;

  constexpr int LEFT_HOME_US = 1500;
  constexpr int LEFT_SWEEP_US = 2100;
  constexpr int RIGHT_HOME_US = 1500;
  constexpr int RIGHT_SWEEP_US = 900;

  constexpr int LEFT_STEP_US = 20;
  constexpr int RIGHT_STEP_US = 20;
  constexpr unsigned long STEP_INTERVAL_MS = 20;
  constexpr unsigned long PAUSE_MS = 100;
  constexpr int MAX_COLLECTION_CYCLES = 5;

  // User defined types: stages of the collection sequence.
  enum class CollectionPhase {
    IDLE,
    RETURN_RIGHT_HOME,
    RETURN_LEFT_HOME,
    RIGHT_IN,
    RIGHT_OUT,
    LEFT_IN,
    LEFT_OUT,
    PAUSE,
    COMPLETE
  };

  // Variables used by the collection system.
  Servo leftServo;
  Servo rightServo;

  int leftPosition = LEFT_HOME_US;
  int rightPosition = RIGHT_HOME_US;
  int completedCycles = 0;

  bool initialized = false;
  bool collecting = false;

  CollectionPhase phase = CollectionPhase::IDLE;
  CollectionPhase nextPhase = CollectionPhase::IDLE;

  unsigned long lastStepTime = 0;
  unsigned long pauseStartTime = 0;

  // Move one servo motor a small distance toward its target position.
  // Return true when the commanded target is reached.
  bool moveToward(Servo &servo, int &position, int target, int stepSize) {
    if (position < target) {
      position += stepSize;
      if (position > target) position = target;
    }
    else if (position > target) {
      position -= stepSize;
      if (position < target) position = target;
    }

    servo.writeMicroseconds(position);
    return position == target;
  }

  // Pause briefly before beginning the next movement.
  void pauseThen(CollectionPhase destination) {
    nextPhase = destination;
    phase = CollectionPhase::PAUSE;
    pauseStartTime = millis();
  }
}

// Initialize both elbow servos at their commanded home positions.

// Function: initCollection
// Purpose: Attach and intiliaze both collector paddle servos.
// Notes: Requires a common ground with the bench power supply and Elegoo MCU
void initCollection() {
  if (initialized) return;

  // Home is an assumed position, which can be manually set.
  leftServo.writeMicroseconds(LEFT_HOME_US);
  rightServo.writeMicroseconds(RIGHT_HOME_US);
  leftServo.attach(LEFT_PIN);
  rightServo.attach(RIGHT_PIN);

  leftPosition = LEFT_HOME_US;
  rightPosition = RIGHT_HOME_US;
  completedCycles = 0;
  initialized = true;
  collecting = false;
  phase = CollectionPhase::IDLE;
  nextPhase = CollectionPhase::IDLE;

  Serial.println("Collection system initialized.");
}

// Begin five right then left collection cycles.

// Function: startCollection
// Purpose: Start five complete right then left paddle cycles.
// Notes: Each player gets a five cycle sequence to collect any discarded cards.
void startCollection() {
  if (!initialized) {
    Serial.println("ERROR: Collection servos not initialized.");
    return;
  }

  if (collecting) {
    Serial.println("Collection is already running.");
    return;
  }

  completedCycles = 0;
  collecting = true;
  lastStepTime = millis();
  nextPhase = CollectionPhase::IDLE;

  // After stop, return any unfinished paddle movements to home
  // gradually rather than immediately jumping to the home position.
  if (rightPosition != RIGHT_HOME_US) {
    phase = CollectionPhase::RETURN_RIGHT_HOME;
    Serial.println("Collection: returning right paddle home.");
  }
  else if (leftPosition != LEFT_HOME_US) {
    phase = CollectionPhase::RETURN_LEFT_HOME;
    Serial.println("Collection: returning left paddle home.");
  }
  else {
    phase = CollectionPhase::RIGHT_IN;
  }

  Serial.println("Collection started: 5 right-then-left cycles.");
}

// Stop the current collection sequence without commanding a position jump.

// Function: stopCollection
// Purpose: Cancel collection phase without jumping the servos.
// Notes: Software stop does not disconnect external servo power.
void stopCollection() {
  collecting = false;
  phase = CollectionPhase::IDLE;
  nextPhase = CollectionPhase::IDLE;

  // Servos remain attached at their last commanded positions.
  // This is not an emergency power disconnect.
  Serial.println("Collection stopped; last servo commands held.");
}

// Report completion to the system controller.
bool collectionCycleFinished() {
  return phase == CollectionPhase::COMPLETE;
}

// Update the collection sequence without blocking the main program.
void runCollectionCycle() {
  if (!collecting) return;

  const unsigned long currentTime = millis();

  // Wait between movements without using delay().
  if (phase == CollectionPhase::PAUSE) {
    if (currentTime - pauseStartTime >= PAUSE_MS) {
      phase = nextPhase;
      lastStepTime = currentTime;
    }
    return;
  }

  // Allow at most one 10 us step every 20 ms.
  if (currentTime - lastStepTime < STEP_INTERVAL_MS) return;
  lastStepTime = currentTime;

  switch (phase) {
    case CollectionPhase::RETURN_RIGHT_HOME:
      if (moveToward(rightServo, rightPosition, RIGHT_HOME_US, RIGHT_STEP_US)) {
        pauseThen(leftPosition == LEFT_HOME_US
                  ? CollectionPhase::RIGHT_IN
                  : CollectionPhase::RETURN_LEFT_HOME);
      }
      break;

    case CollectionPhase::RETURN_LEFT_HOME:
      if (moveToward(leftServo, leftPosition, LEFT_HOME_US, LEFT_STEP_US)) {
        pauseThen(CollectionPhase::RIGHT_IN);
      }
      break;

    case CollectionPhase::RIGHT_IN:
      if (moveToward(rightServo, rightPosition, RIGHT_SWEEP_US, RIGHT_STEP_US)) {
        pauseThen(CollectionPhase::RIGHT_OUT);
      }
      break;

    case CollectionPhase::RIGHT_OUT:
      if (moveToward(rightServo, rightPosition, RIGHT_HOME_US, RIGHT_STEP_US)) {
        pauseThen(CollectionPhase::LEFT_IN);
      }
      break;

    case CollectionPhase::LEFT_IN:
      if (moveToward(leftServo, leftPosition, LEFT_SWEEP_US, LEFT_STEP_US)) {
        pauseThen(CollectionPhase::LEFT_OUT);
      }
      break;

    case CollectionPhase::LEFT_OUT:
      if (moveToward(leftServo, leftPosition, LEFT_HOME_US, LEFT_STEP_US)) {
        ++completedCycles;

        Serial.print("Collection cycle complete: ");
        Serial.print(completedCycles);
        Serial.print(" / ");
        Serial.println(MAX_COLLECTION_CYCLES);

        if (completedCycles >= MAX_COLLECTION_CYCLES) {
          collecting = false;
          phase = CollectionPhase::COMPLETE;
          nextPhase = CollectionPhase::IDLE;
          Serial.println("Collection complete.");
        }
        else {
          pauseThen(CollectionPhase::RIGHT_IN);
        }
      }
      break;

    default:
      break;
  }
}
