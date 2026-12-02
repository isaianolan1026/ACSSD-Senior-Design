#pragma once

// Begin dealing. Table coordination is opt-in during initial hardware tests.
// activateMotor=false simulates card output; activateTable=true moves the
// table before each command and requires TABLE_HOME to have been set.
bool beginDealCycle(bool activateMotor = true, bool activateTable = false);

// Advance the dealing sequence.
void updateDealCycle();

// Check whether dealing has finished.
bool dealCycleFinished();

// Cancel the dealing sequence and stop the motor.
void cancelDealCycle();

// Physical dealer motor controls.
void initDealerMotor();
bool startDealerMotor();
void stopDealerMotor();
