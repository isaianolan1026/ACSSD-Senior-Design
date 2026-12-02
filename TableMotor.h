#pragma once

// Initialize the table's closed-loop stepper driver interface.
void initMotor();

// Start a non-blocking, relative rotation. speedDelay is the former
// half-period in microseconds (1500 gives a 3000-us step period).
bool startTableRotation(long steps, unsigned int speedDelay);
void updateTableRotation();
void stopTableRotation();
bool isTableRotationRunning();
long getTablePosition();

// Preserve the existing ACCSD interfaces. Both functions now only START
// a rotation; updateTableRotation() must be called each loop iteration.
void rotateFunction(long steps, unsigned int speedDelay);
void rotateToPlayer(int playerNum, int totalPlayers, unsigned int speedDelay);

// Return true when a player-target command was accepted (including no move).
// The original void interface above is retained for compatibility.
bool startPlayerRotation(int playerNum, int totalPlayers, unsigned int speedDelay);
bool isTableHomeKnown();

// Software-only home reference. Use only after physically aligning the table.
void setTableHome();

// Provisional community-card area at 90 degrees within the half-table arc.
// Requires a software home reference; returns false if the move is rejected.
bool startCommunityRotation(unsigned int speedDelay);
