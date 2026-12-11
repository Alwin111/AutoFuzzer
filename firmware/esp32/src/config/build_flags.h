// config/build_flags.h -- build-flag validation (spec 9.3, D-03, D-21).
#ifndef AF_CONFIG_BUILD_FLAGS_H
#define AF_CONFIG_BUILD_FLAGS_H
#if defined(AF_MEASUREMENT_BUILD) && defined(AF_TEST_BUILD)
#error "AF_MEASUREMENT_BUILD and AF_TEST_BUILD are mutually exclusive (SIMFAIL/FAKEHB only in test builds)"
#endif
// -DAF_BUZZER=NONE|PASSIVE|ACTIVE  (default NONE). Token-pasted values are compared via numeric codes.
#define AF_BUZZER_CODE_NONE 0
#define AF_BUZZER_CODE_PASSIVE 1
#define AF_BUZZER_CODE_ACTIVE 2
#ifndef AF_BUZZER
#define AF_BUZZER NONE
#endif
#define AF_CAT_(a, b) a##b
#define AF_CAT(a, b) AF_CAT_(a, b)
#define AF_BUZZER_MODE AF_CAT(AF_BUZZER_CODE_, AF_BUZZER)   /* undefined token => compile error below */
#if !(AF_BUZZER_MODE == 0 || AF_BUZZER_MODE == 1 || AF_BUZZER_MODE == 2)
#error "AF_BUZZER must be NONE, PASSIVE or ACTIVE"
#endif
#ifndef AF_FW_VERSION
#define AF_FW_VERSION "0.0.0-unversioned"
#endif
#ifndef AF_GIT_HASH
#define AF_GIT_HASH "unknown"
#endif
#endif
