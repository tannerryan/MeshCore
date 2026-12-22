#include "ThinkNodeM7Board.h"

void ThinkNodeM7Board::begin() {
  ESP32Board::begin();
}

void ThinkNodeM7Board::powerOff()  {
  digitalWrite(P_LORA_TX_LED, HIGH);
  ESP32Board::powerOff();
}

const char* ThinkNodeM7Board::getManufacturerName() const {
  return "Elecrow ThinkNode M7";
}
