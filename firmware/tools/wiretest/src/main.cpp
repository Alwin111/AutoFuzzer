// Line protocol (115200): "L <gpio>" pull one pin low, all others released (pull-up);
// "Z" release all; "R" report levels of every pin. "H <gpio>" drives one pin high (diagnostic only).
#include <Arduino.h>
static const int PINS[] = {23, 18, 5, 17, 21, 22, 19, 16, 26};
static void releaseAll() { for (int p : PINS) pinMode(p, INPUT_PULLUP); }
void setup() { Serial.begin(115200); releaseAll(); Serial.println("WT READY"); }
void loop() {
  if (!Serial.available()) return;
  String s = Serial.readStringUntil('\n'); s.trim();
  if (s == "Z") { releaseAll(); Serial.println("OK Z"); }
  else if (s.startsWith("U ")) {   // "U <baud> <n>": send a known VALID frame n times at <baud> on Serial2, print raw reply hex
    static const uint8_t F[] = {0xA5,0x01,0x08,0x00,0x00,0x1D,0xF8,0x4E,0x3F,0x81,0x07,0x8B,0xEB,0x7B};
    long baud = s.substring(2).toInt(); int sp = s.indexOf(' ', 2); int n = sp > 0 ? s.substring(sp + 1).toInt() : 1;
    Serial2.end(); Serial2.begin(baud, SERIAL_8N1, 16, 17);
    for (int i = 0; i < n; ++i) {
      while (Serial2.available()) Serial2.read();
      Serial2.write(F, sizeof(F)); Serial2.flush();
      uint32_t t = millis(); String r;
      while (millis() - t < 150) while (Serial2.available()) { char h[4]; snprintf(h, 4, "%02X", Serial2.read()); r += h; }
      Serial.printf("U %d [%s]\n", i, r.c_str()); delay(100);
    }
    Serial2.end(); Serial.println("OK U");
  }
  else if (s.startsWith("H ")) {   // drive one pin HIGH (only use on a line nothing else drives)
    int g = s.substring(2).toInt(); releaseAll();
    pinMode(g, OUTPUT); digitalWrite(g, HIGH); delay(20);
    Serial.printf("OK H %d\n", g);
  }
  else if (s.startsWith("L ")) {
    int g = s.substring(2).toInt(); releaseAll();
    pinMode(g, OUTPUT); digitalWrite(g, LOW); delay(20);
    Serial.printf("OK L %d\n", g);
  } else if (s == "A") {   // all-pin scan: every safe GPIO as input+pull-up (34..39 have no pull-up), print levels
    static const int ALL[] = {0,2,4,5,12,13,14,15,16,17,18,19,21,22,23,25,26,27,32,33,34,35};
    for (int p : ALL) pinMode(p, p >= 34 ? INPUT : INPUT_PULLUP);
    delay(20); Serial.print("A");
    for (int p : ALL) Serial.printf(" %d=%d", p, digitalRead(p));
    Serial.println();
  } else if (s == "R") {
    Serial.print("R");
    for (int p : PINS) Serial.printf(" %d=%d", p, digitalRead(p));
    Serial.println();
  }
}
