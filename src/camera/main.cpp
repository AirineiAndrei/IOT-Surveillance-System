#include <Arduino.h>
// Camera firmware – not yet implemented.
// Use mock/camera_mock.py to simulate a camera for controller testing.

void setup()
{
    Serial.begin(115200);
    Serial.println("Camera firmware not yet implemented.");
}

void loop()
{
    delay(5000);
}
