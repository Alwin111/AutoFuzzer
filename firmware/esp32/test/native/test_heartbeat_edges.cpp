// NC-09 heartbeat ISR ring + foreground liveness; registration of all application-layer suites. HOST_TESTED.
#include "test_logger_fmt_sim.h"

static void test_hb_ring_fifo_wrap_and_depth(void) {
    HbRing r; HbEdge e;
    for (uint32_t i = 0; i < 200; ++i) { TEST_ASSERT_TRUE(r.push_from_isr(1000u * i, i & 1)); TEST_ASSERT_TRUE(r.pop(e)); TEST_ASSERT_EQUAL_UINT64(1000u * i, e.t_us); TEST_ASSERT_EQUAL_UINT8(i & 1, e.level); }
    TEST_ASSERT_EQUAL_UINT32(0, r.depth()); TEST_ASSERT_EQUAL_UINT32(200, r.edge_count()); TEST_ASSERT_EQUAL_UINT32(0, r.overflow_count());
    TEST_ASSERT_FALSE(r.pop(e));
}
static void test_hb_ring_overflow_counts_and_drops_newest(void) {
    HbRing r; HbEdge e;
    for (uint32_t i = 0; i < HbRing::CAP + 5; ++i) r.push_from_isr(i, 0);
    TEST_ASSERT_EQUAL_UINT32(5, r.overflow_count()); TEST_ASSERT_EQUAL_UINT32(HbRing::CAP, r.depth()); TEST_ASSERT_EQUAL_UINT32(HbRing::CAP + 5, r.edge_count());
    TEST_ASSERT_TRUE(r.pop(e)); TEST_ASSERT_EQUAL_UINT64(0, e.t_us);                    // oldest preserved
    TEST_ASSERT_EQUAL_UINT32(5, r.take_new_overflow()); TEST_ASSERT_EQUAL_UINT32(0, r.take_new_overflow());
}
static void test_hb_isr_does_not_filter_but_core_does(void) {
    HbRing r; heartbeat_run_start();
    r.push_from_isr(1000000, 1); r.push_from_isr(1003000, 0); r.push_from_isr(1100000, 1);      // 3 ms edge is NOT hidden in the ring
    TEST_ASSERT_EQUAL_UINT32(3, r.depth());
    TEST_ASSERT_EQUAL_UINT32(3, (uint32_t)hb_drain(r));
    TEST_ASSERT_EQUAL_UINT64(1100000, heartbeat_last_edge_us());                              // foreground evaluator filtered the glitch (10 ms rule)
    TEST_ASSERT_TRUE(heartbeat_alive(1100000 + 349000, 350)); TEST_ASSERT_FALSE(heartbeat_alive(1100000 + 351000, 350));
}
static void test_hb_overflow_is_invalid_instrumentation_not_dut_loss(void) {
    HbRing r; heartbeat_run_start(); r.push_from_isr(1000000, 1); hb_drain(r);
    TEST_ASSERT_TRUE(heartbeat_loss(2000000, 350));                       // silent DUT => loss
    for (uint32_t i = 0; i < HbRing::CAP + 3; ++i) r.push_from_isr(2000000 + i, 0);
    hb_drain(r);
    TEST_ASSERT_TRUE(heartbeat_overflowed()); TEST_ASSERT_EQUAL_UINT32(3, heartbeat_overflow_count());
    TEST_ASSERT_FALSE(heartbeat_loss(9000000, 350));                      // overflow => liveness evidence invalid, no HEARTBEAT_LOSS claimed
}
static void test_hb_runner_flags_overflow_invalid_run(void) {
    Rig r; auto c = r.cfg("uno_uart", 5, 5); const char* e = ""; r.io.silent = false;
    TEST_ASSERT_TRUE(r.run.start(c, r.deps(), now_us(), &e));
    r.step(200);
    for (uint32_t i = 0; i < HbRing::CAP + 10; ++i) r.hb.push_from_isr(now_us() + i * 20000u, i & 1);   // burst > ring
    r.step(5);
    TEST_ASSERT_TRUE(evlog::invalid_mask() & evlog::INV_HB_OVERFLOW);
    r.hbs.on = false;                                                     // now the heartbeat stops: must NOT become a DUT failure
    r.step(3000);
    std::vector<std::string> v = lines_of(r.sink.out);
    TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)count_ev(v, "liveness_loss"));
    r.run.request_stop(); r.run_until_idle(2000);
    v = lines_of(r.sink.out); TEST_ASSERT_TRUE(jnum(v.back(), "hb_overflow") > 0);
}

static void test_hb_edge_newer_than_now_is_alive_not_wrapped(void) {   // DBG-002: ISR timestamp raced the runner's sampled now
    heartbeat_run_start(); heartbeat_edge(1000000);
    heartbeat_edge(1100000);                                           // edge at 1.100 s ...
    TEST_ASSERT_EQUAL_UINT64(0, heartbeat_age_us(1095000));            // ... while the caller sampled now = 1.095 s
    TEST_ASSERT_TRUE(heartbeat_alive(1095000, 350));
    TEST_ASSERT_FALSE(heartbeat_loss(1095000, 350));
    TEST_ASSERT_EQUAL_UINT64(40000, heartbeat_age_us(1140000));
}

void run_hb_tests() {
    RUN_TEST(test_hb_edge_newer_than_now_is_alive_not_wrapped);
    RUN_TEST(test_hb_ring_fifo_wrap_and_depth);
    RUN_TEST(test_hb_ring_overflow_counts_and_drops_newest);
    RUN_TEST(test_hb_isr_does_not_filter_but_core_does);
    RUN_TEST(test_hb_overflow_is_invalid_instrumentation_not_dut_loss);
    RUN_TEST(test_hb_runner_flags_overflow_invalid_run);
}

void run_app_tests() { run_logger_tests(); run_cli_tests(); run_hb_tests(); run_runner_tests(); run_failure_tests(); }

// test_main.cpp is owned by the core agent; application-layer suites are appended after run_parity_tests() with a linker
// wrap (-Wl,--wrap=_Z16run_parity_testsv in platformio.ini [env:native]). If test_main.cpp ever calls run_app_tests() itself, drop the wrap.
extern "C" void __real__Z16run_parity_testsv();
extern "C" void __wrap__Z16run_parity_testsv() { __real__Z16run_parity_testsv(); run_app_tests(); }
