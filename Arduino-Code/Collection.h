// ACCSD: Collection module interface
// Purpose: Declare callable functions used to start, update, stop, and check the collector.
// Coding conventions: Descriptive names, upper snake case for fixed settings, and nonblocking operations

#pragma once

// Initialize the two collector elbow servos
void initCollection();

// Begin five non-blocking right then left collection cycles
void startCollection();

// Cancel active collection movement and hold last commmanded positions
void stopCollection();

// Call repeatedly from the main system controller while collecting
void runCollectionCycle();

// True only after all five cycles have been finished
bool collectionCycleFinished();
