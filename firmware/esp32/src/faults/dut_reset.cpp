#include "dut_reset.h"

DutReset::Result DutReset::request_pulse(uint64_t now_us, uint32_t ms) {
    Result r = Result::OK;
    if (!validated_) r = Result::REFUSED_NOT_VALIDATED;
    else if (!pin_.set_asserted) r = Result::REFUSED_NO_PIN;
    else if (active_) r = Result::REFUSED_BUSY;
    else if (ms < kMinPulseMs || ms > kMaxPulseMs) r = Result::REFUSED_BAD_WIDTH;
    if (r != Result::OK) { ++refused_; return r; }
    pin_.set_asserted(pin_.ctx, true);
    active_ = true; end_us_ = now_us + (uint64_t)ms * 1000u; ++pulses_;
    return Result::OK;
}
const char* DutReset::result_name(Result r) {
    switch (r) { case Result::OK: return "ok"; case Result::REFUSED_NOT_VALIDATED: return "reset_path_not_validated";
                 case Result::REFUSED_BUSY: return "busy"; case Result::REFUSED_NO_PIN: return "no_pin"; default: return "bad_width"; }
}
