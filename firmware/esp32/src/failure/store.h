// failure/store.h -- RAM failure store (20-record ring, CRC-checked, immutable once saved). Spec 9.3 failure_store, 19.8.
// PERSISTENCE: NOT implemented (RAM only; lost at reboot). storage/nvs_index is a Stage 3 stub => no persistence claim.
#ifndef AF_FAILURE_STORE_H
#define AF_FAILURE_STORE_H
#include "failure_record.h"

#ifndef AF_STORE_CAP
#define AF_STORE_CAP 20
#endif

class FailureStore {
 public:
    FailureStore() { clear(); }
    void clear() { next_id_ = 0; count_ = 0; head_ = 0; }
    // Assigns id, computes CRC, stores a copy. Returns the id. Oldest record is overwritten when full.
    uint32_t save(const FailureRecord& r);
    // nullptr if id was never stored, was overwritten, or fails its CRC (corruption => replay is rejected).
    const FailureRecord* get(uint32_t id) const;
    uint32_t count() const { return count_; }
    uint32_t next_id() const { return next_id_; }
    uint32_t oldest_id() const { return next_id_ - count_; }
    // The only allowed mutation: the replay-measured signature (excluded from the CRC). Returns false if id missing.
    bool set_signature(uint32_t id, uint8_t sig);
 private:
    FailureRecord rec_[AF_STORE_CAP]; uint32_t next_id_, count_, head_;
};
#endif
