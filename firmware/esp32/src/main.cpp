// main.cpp -- setup()/loop() only (spec 9.3). No logic; no delay() anywhere in the campaign loop.
#include <Arduino.h>
#include "campaign_runner/app_main.h"
void setup() { app_setup(); }
void loop() { app_loop(); }
