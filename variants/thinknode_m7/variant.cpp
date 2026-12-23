#include "variant.h"
#include "Arduino.h"

/// Configure the active-low transmit LED as an output and leave it off.
void initVariant()
{
    pinMode(P_LORA_TX_LED, OUTPUT);
    digitalWrite(P_LORA_TX_LED, HIGH);
}