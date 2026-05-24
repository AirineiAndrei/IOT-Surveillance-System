#include <Arduino.h>

void setup()
{
  // Initialize the serial port at 115200 baud
  Serial.begin(115200);

  // Wait a brief moment for the serial port to initialize
  delay(1000);

  Serial.println("ESP32 is starting up...");
}

void loop()
{
  Serial.println("Hello from the ESP32!");

  // Wait 2 seconds before printing again
  delay(2000);
}