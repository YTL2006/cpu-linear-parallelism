// tests/stress/tsan_test.cpp — E0-S-TSAN-01 (05). Owner: C (WP-C4).
// WP-0 SHELL: every case reports NOT_RUN until its owner writes it. Replace the
// CPULP_TEST_NOT_WRITTEN line with real checks; a case with 0 executed checks is FAIL,
// never PASS (07 §5.1). Case IDs must stay in sync with tests/e0_registry.tsv.
#include "test_harness.hpp"
#include "cpulp/executor.hpp"
#include "probe_job.hpp"

CPULP_CASE("E0-S-TSAN-01") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
