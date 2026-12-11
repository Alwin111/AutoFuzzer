// storage/nvs_index.h -- Stage 3 STUB (spec 15.10, 19.10): NVS stores only compact summaries + a bounded failure index.
// Nothing is persisted yet; every call reports NOT_IMPLEMENTED. No persistence claim may be made (evidence: DESIGNED).
#ifndef AF_STORAGE_NVS_INDEX_H
#define AF_STORAGE_NVS_INDEX_H
#include <stdint.h>
namespace nvs_index {
enum class Status : uint8_t { OK, NOT_IMPLEMENTED };
inline Status save_summary(uint32_t /*run_id*/, uint32_t /*packets*/, const char* /*verdict*/) { return Status::NOT_IMPLEMENTED; }
inline Status save_failure_index(uint32_t /*rec_id*/) { return Status::NOT_IMPLEMENTED; }
inline bool   persistent() { return false; }
}
#endif
