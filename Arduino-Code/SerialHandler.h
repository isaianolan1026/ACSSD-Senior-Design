#pragma once
#include <Arduino.h>

// Handles incoming data from Nextion display
bool sendData(String gameData); // Process game selection or special command
void pollNextion();
void pollDebugSerial();
