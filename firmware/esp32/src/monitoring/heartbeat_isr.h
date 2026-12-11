// monitoring/heartbeat_isr.h -- Arduino glue: attachInterrupt(GPIO26, CHANGE) feeding the global HbRing. COMPILED only.
#ifndef AF_MONITORING_HEARTBEAT_ISR_H
#define AF_MONITORING_HEARTBEAT_ISR_H
#include "heartbeat_ring.h"
HbRing& heartbeat_ring();
void    heartbeat_begin(uint8_t pin);     // INPUT_PULLDOWN + CHANGE interrupt
void    heartbeat_end();
#endif
