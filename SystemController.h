#pragma once

// Initialize the full-cycle state machine.
void initSystemController();

// Start player-by-player collection, then shuffle and coordinated dealing.
bool beginFullCycle();

// Call on every pass through the main loop.
void updateFullCycle();

// Current cycle state and human-readable diagnostics for Serial Monitor.
bool isFullCycleRunning();
const char* getSystemStageName();

// Stop running stages and cancel active motion commands.
void cancelFullCycle();
