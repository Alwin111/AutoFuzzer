// monitoring/heartbeat_ring.h -- ISR-safe single-producer/single-consumer edge ring (NC-09). Arduino-free, host-tested.
// The producer (GPIO ISR) ONLY stores {t_us, level}, bumps an atomic edge counter and, if the ring is full, bumps an
// atomic overflow counter (the NEWEST edge is dropped). No filtering here (NC-09: the ISR must not hide legitimate edges);
// the 10 ms filter is applied by the foreground evaluator in core/oracle (heartbeat_edge). Liveness is computed in the
// foreground only. Overflow => heartbeat_note_overflow() => liveness evidence invalid (never a DUT failure).
#ifndef AF_MONITORING_HEARTBEAT_RING_H
#define AF_MONITORING_HEARTBEAT_RING_H
#include <stdint.h>
#include <stddef.h>
#include <atomic>

struct HbEdge { uint64_t t_us; uint8_t level; };

class HbRing {
 public:
    static const uint32_t CAP = 64;                       // power of two
    HbRing() { reset(); }
    void reset() { head_.store(0); tail_.store(0); overflow_.store(0); edges_.store(0); last_level_.store(0); overflow_reported_ = 0; }
    // Producer (ISR). No heap, no I/O, O(1). Returns false when the ring was full (edge dropped, overflow counted).
    bool push_from_isr(uint64_t t_us, uint8_t level) {
        const uint32_t h = head_.load(std::memory_order_relaxed);
        const uint32_t t = tail_.load(std::memory_order_acquire);
        edges_.fetch_add(1, std::memory_order_relaxed);
        last_level_.store(level, std::memory_order_relaxed);
        if (h - t >= CAP) { overflow_.fetch_add(1, std::memory_order_relaxed); return false; }
        buf_[h & (CAP - 1)].t_us = t_us; buf_[h & (CAP - 1)].level = level;
        head_.store(h + 1, std::memory_order_release);
        return true;
    }
    // Consumer (foreground).
    bool pop(HbEdge& e) {
        const uint32_t t = tail_.load(std::memory_order_relaxed);
        if (t == head_.load(std::memory_order_acquire)) return false;
        e = buf_[t & (CAP - 1)];
        tail_.store(t + 1, std::memory_order_release);
        return true;
    }
    uint32_t depth() const { return head_.load() - tail_.load(); }
    uint32_t edge_count() const { return edges_.load(); }          // every edge seen by the ISR incl. dropped ones
    uint32_t overflow_count() const { return overflow_.load(); }
    uint8_t  last_level() const { return last_level_.load(); }
    // Foreground: returns overflow increments since the last call (for heartbeat_note_overflow).
    uint32_t take_new_overflow() { const uint32_t o = overflow_.load(); const uint32_t d = o - overflow_reported_; overflow_reported_ = o; return d; }
 private:
    HbEdge buf_[CAP];
    std::atomic<uint32_t> head_, tail_, overflow_, edges_;
    std::atomic<uint8_t> last_level_;
    uint32_t overflow_reported_;
};

// Foreground: move every queued edge into the core evaluator (heartbeat_edge) and report new overflow
// (heartbeat_note_overflow). Returns the number of edges drained. Bounded by ring capacity.
size_t   hb_drain(HbRing& r);
#endif
