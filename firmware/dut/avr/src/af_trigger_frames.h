// af_trigger_frames.h -- builds the documented fault-trigger frame for each seeded fault (spec 9.4.2, HW-12).
// Arduino-free C++11, bounded, host-checkable. Used (a) by the optional on-board manual trigger
// (-DAF_MANUAL_TRIGGER=1) and (b) as the reference for the hand/CLI trigger frames sent from the controller.
// SYNTHETIC: these frames exercise deliberately seeded faults and are disclosed as such.
#ifndef AF_TRIGGER_FRAMES_H
#define AF_TRIGGER_FRAMES_H
#include <stdint.h>

// Writes the trigger frame for fault `fault` (1..5) into out[] (capacity >= 64) for a profile with
// `max_payload` (32 UART, 16 I2C). Returns the number of bytes to SEND (0 = no frame for this fault).
// F3 = truncated frame: send the bytes, then stay idle > 30 ms (inter-byte timeout fires the fault).
// F1 = only the 5-byte header is needed (parser fires after SEQ_H); no payload is sent.
// seq must not contain 0xA5 in either byte (a hunting parser would read it as SYNC; DL-C02 AMBIGUOUS).
inline uint8_t af_build_trigger(uint8_t fault, uint8_t max_payload, uint16_t seq, uint8_t* out) {
    uint8_t len = 0, n = 0, i;
    if (fault < 1 || fault > 5 || max_payload > 58) return 0;
    out[n++] = 0xA5; out[n++] = 0x01;
    switch (fault) {
        case 1: len = (uint8_t)(max_payload + 1); break;      // overlength: LEN > maxPayload
        case 2: len = 0; break;                                // bad XOR (below)
        case 3: len = 8; break;                                // declares 8, only 3 payload bytes sent
        case 4: len = 16; break;                               // LEN >= 16, payload[0] == 0x7E
        case 5: len = max_payload; break;                      // LEN == maxPayload, payload[0] == 0xFF
    }
    out[n++] = len; out[n++] = (uint8_t)(seq & 0xFF); out[n++] = (uint8_t)(seq >> 8);
    if (fault == 1) return n;
    uint8_t sent = (fault == 3) ? 3 : len;
    for (i = 0; i < sent; ++i) out[n++] = (i == 0) ? (fault == 4 ? 0x7E : fault == 5 ? 0xFF : 0x11) : (uint8_t)(0x20 + i);
    if (fault == 3) return n;                                  // no checksum byte
    uint8_t x = 0; for (i = 1; i < n; ++i) x ^= out[i];        // XOR over CMD..payload (SYNC excluded)
    if (fault == 2) x ^= 0xFF;                                 // deliberately wrong
    out[n++] = x;
    return n;
}
#endif
