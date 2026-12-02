#include <Arduino.h>
#include "GameState.h"
// #include "Dealer.h" // Optional for right now

// Define global variables
String currentGame = "";
int currentPlayerNum = 0;

void playerNumData(int numData) {
  Serial.println(numData);

  switch (numData) {
    case 2: Serial.println("Two players in game."); break;
    case 3: Serial.println("Three players in game."); break;
    case 4: Serial.println("Four players in game."); break;
    case 5: Serial.println("Five players in game."); break;
    case 6: Serial.println("Six players in game."); break;
    case 7: Serial.println("Seven players in game."); break;
    case 8: Serial.println("Eight players in game."); break;
    case 9: Serial.println("Nine players in game."); break;
    case 10: Serial.println("Ten players in game."); break;
    default: Serial.println("Invalid command!"); break;
  }
}

void endOfHand() {
  Serial.println("End of Hand selected! EOH procedures initiated!");

  // Clear player number
  currentPlayerNum = 0;
  Serial.println("Player number data cleared.");
  Serial.print("Game selected is: ");
  Serial.println(currentGame);

}

void endOfGame() {
  Serial.println("End of Game selected! EOG procedures initiated!");

  // Clear game and player data
  currentGame = "";
  currentPlayerNum = 0;
  Serial.println("All data cleared!");

}
