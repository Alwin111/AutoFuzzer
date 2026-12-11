#include "store.h"

uint32_t FailureStore::save(const FailureRecord& r) {
    FailureRecord& d = rec_[head_];
    d = r; d.id = next_id_; d.signature = 0; d.crc = failure_record_crc(d);
    head_ = (head_ + 1) % AF_STORE_CAP; if (count_ < AF_STORE_CAP) ++count_;
    return next_id_++;
}
const FailureRecord* FailureStore::get(uint32_t id) const {
    if (id >= next_id_ || next_id_ - id > count_) return nullptr;
    const FailureRecord& d = rec_[id % AF_STORE_CAP];     // slot = id mod CAP holds because ids are contiguous and head advances with ids
    if (d.id != id || d.crc != failure_record_crc(d)) return nullptr;
    return &d;
}
bool FailureStore::set_signature(uint32_t id, uint8_t sig) {
    if (!get(id)) return false;
    rec_[id % AF_STORE_CAP].signature = sig; return true;
}
