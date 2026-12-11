#include <Arduino.h>
// Bench check: D14 (PB9) and D15 (PB8) driven HIGH (push-pull, constant); LD2 (PA5) blinks so you can see the program is running.
void setup() {
    pinMode(PB9, OUTPUT); digitalWrite(PB9, HIGH); pinMode(PB8, OUTPUT); digitalWrite(PB8, HIGH);
    pinMode(LED_BUILTIN, OUTPUT);
}
void loop() { digitalWrite(LED_BUILTIN, HIGH); delay(500); digitalWrite(LED_BUILTIN, LOW); delay(500); }
