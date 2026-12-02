#pragma once
#include <Arduino.h>

// Global game state variables
extern String currentGame;
extern int currentPlayerNum;

// Functions for handling game state
void playerNumData(int numData);
void endOfHand();
void endOfGame();
