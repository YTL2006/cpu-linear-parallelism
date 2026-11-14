// tests/integration/executor_test.cpp — E0-I-COVER-01 .. E0-I-AFF-04 except E0-I-AFF-02 (8 cases) (05).
// Owner: C (WP-C2a/C2b/C3, WP-C2b/C3). E0-I-AFF-02 (Spawn pin/readback) lives in spawn_test.cpp (WP-C2b, A).
// WP-0 SHELL: every case reports NOT_RUN until its owner writes it. Replace the
// CPULP_TEST_NOT_WRITTEN line with real checks; a case with 0 executed checks is FAIL,
// never PASS (07 §5.1). Case IDs must stay in sync with tests/e0_registry.tsv.
#include "test_harness.hpp"
#include "cpulp/executor.hpp"
#include "probe_job.hpp"

CPULP_CASE("E0-I-COVER-01") { CPULP_TEST_NOT_WRITTEN("WP-C2a/C2b/C3 (owner C)"); }
CPULP_CASE("E0-I-COVER-02") { CPULP_TEST_NOT_WRITTEN("WP-C2a/C2b/C3 (owner C)"); }
CPULP_CASE("E0-I-COVER-03") { CPULP_TEST_NOT_WRITTEN("WP-C2a/C2b/C3 (owner C)"); }
CPULP_CASE("E0-I-COVER-04") { CPULP_TEST_NOT_WRITTEN("WP-C2a/C2b/C3 (owner C)"); }
CPULP_CASE("E0-I-M1-01") { CPULP_TEST_NOT_WRITTEN("WP-C2b/C3 (owner C)"); }
CPULP_CASE("E0-I-AFF-01") { CPULP_TEST_NOT_WRITTEN("WP-C2a/C2b/C3 (owner C)"); }
CPULP_CASE("E0-I-AFF-03") { CPULP_TEST_NOT_WRITTEN("WP-C2a/C2b/C3 (owner C)"); }
CPULP_CASE("E0-I-AFF-04") { CPULP_TEST_NOT_WRITTEN("WP-C2a/C2b/C3 (owner C)"); }
