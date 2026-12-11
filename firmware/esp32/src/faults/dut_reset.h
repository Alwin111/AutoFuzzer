// faults/dut_reset.h -- DUT reset line control (spec 20.5, NC-10, 19.6). Arduino-free; the pin is injected.
// SAFETY: the controller GPIO (pins::DUT_RST) only drives the GATE of a low-side FET; asserting turns the FET on and pulls
// the DUT RESET line LOW. The DUT reset pin is never driven high by the ESP32. Default state = released (GPIO LOW).
// The reset path is considered unvalidated (HW-06 NOT TESTED) unless built with -DAF_RESET_VALIDATED=1; unvalidated =>
// every pulse request is REFUSED and nothing is driven.
#ifndef AF_FAULTS_DUT_RESET_H
#define AF_FAULTS_DUT_RESET_H
#include <stdint.h>

#ifndef AF_RESET_VALIDATED
#define AF_RESET_VALIDATED 0
#endif

class DutReset {
 public:
    struct Pin { void* ctx; void (*set_asserted)(void* ctx, bool asserted); };   // asserted==true => FET on => DUT RESET low
    enum class Result : uint8_t { OK, REFUSED_NOT_VALIDATED, REFUSED_BUSY, REFUSED_NO_PIN, REFUSED_BAD_WIDTH };
    static const uint32_t kDefaultPulseMs = 20, kMinPulseMs = 1, kMaxPulseMs = 500;
    DutReset() : pin_{nullptr, nullptr}, validated_(AF_RESET_VALIDATED != 0), active_(false), end_us_(0), pulses_(0), refused_(0) {}
    void init(const Pin& p) { pin_ = p; release(); }
    void set_validated(bool v) { validated_ = v; }
    bool validated() const { return validated_; }
    Result request_pulse(uint64_t now_us, uint32_t ms = kDefaultPulseMs);
    void tick(uint64_t now_us) { if (active_ && now_us >= end_us_) release(); }   // non-blocking end of pulse
    void release() { if (pin_.set_asserted) pin_.set_asserted(pin_.ctx, false); active_ = false; }
    bool active() const { return active_; }
    uint32_t pulses() const { return pulses_; }
    uint32_t refused() const { return refused_; }
    static const char* result_name(Result r);
 private:
    Pin pin_; bool validated_, active_; uint64_t end_us_; uint32_t pulses_, refused_;
};
#endif
