// Lab 00 (warm-up) - Blink the flash LED
//
// The big white LED next to the camera is connected to GPIO 4.
// Writing HIGH to the pin turns it on, LOW turns it off.
//
// Careful: the flash is VERY bright - don't look straight into it.

#include <Arduino.h>

const int FLASH_LED_PIN = 4;

void setup() {
  Serial.begin(115200);
  pinMode(FLASH_LED_PIN, OUTPUT);  // we want to drive this pin
  Serial.println("Blinking the flash LED...");
}

void loop() {
  digitalWrite(FLASH_LED_PIN, HIGH);  // LED on
  Serial.println("on");
  delay(100);                         // wait 100 ms

  digitalWrite(FLASH_LED_PIN, LOW);   // LED off
  Serial.println("off");
  delay(900);                         // wait 900 ms
}
