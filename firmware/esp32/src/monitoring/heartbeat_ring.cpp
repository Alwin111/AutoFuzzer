#include "heartbeat_ring.h"
#include "core/oracle.h"

size_t hb_drain(HbRing& r) {
    size_t n = 0; HbEdge e;
    while (n < HbRing::CAP && r.pop(e)) { heartbeat_edge(e.t_us); ++n; }
    const uint32_t ov = r.take_new_overflow();
    if (ov) heartbeat_note_overflow(ov);
    return n;
}
