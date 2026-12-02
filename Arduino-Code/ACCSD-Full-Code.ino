#include <Arduino.h>

// All modules
#include "SystemController.h"
#include "TableMotor.h"
#include "Dealer.h"
#include "GameState.h"
#include "SerialHandler.h"
#include "Collection.h"
#include "Shuffle.h"


void setup() {

  Serial.begin(9600); // Debugging serial
  Serial1.begin(9600); // Nextion serial

  // Initialize hardware
  initMotor(); // Motor hardware initializer
  initCollection(); // Collection hardware initializer
  initShuffle(); // Shuffle hardware initializer
  initDealerMotor(); // Dealer motor hardware initializer
  initSystemController(); // System Controller hardware initializer

  Serial.println("Card Dealer System Ready");
}

void loop() {
  // Check USB Serial Monitor commands
  pollDebugSerial();

  // Receive touchscreen command without blocking
  pollNextion();

  // Advance the current system operation
  updateFullCycle();
}
