// ui/ui_config.h -- compile-time UI switches. Defaults: no OLED, no buzzer (spec 8.7, builder wants results-only output).
#ifndef AF_UI_UI_CONFIG_H
#define AF_UI_UI_CONFIG_H
#ifndef AF_OLED
#define AF_OLED 0          // -DAF_OLED=1 enables the SSD1306 status screen; absence of the panel is never fatal
#endif
#ifndef AF_LOG_BAUD
#define AF_LOG_BAUD 115200 // host logger default; raise together with `logger.py --baud` if the log volume needs it
#endif
#endif
