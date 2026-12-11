// Native (host) implementation of core/platform.h: virtual clock, advanced only by the tests.
#include "core/platform.h"
#include "native_platform.h"
static uint64_t g_now_us = 0;
uint64_t now_us() { return g_now_us; }
uint32_t now_ms() { return (uint32_t)(g_now_us / 1000u); }
void native_clock_set_us(uint64_t t) { g_now_us = t; }
void native_clock_advance_us(uint64_t d) { g_now_us += d; }
