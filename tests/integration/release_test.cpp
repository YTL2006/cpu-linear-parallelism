// tests/integration/release_test.cpp — E0-I-REL-01, E0-I-REL-02 (05). Owner: A/C (WP-0, WP-C5).
// WP-0 SHELL: every case reports NOT_RUN until its owner writes it. Replace the
// CPULP_TEST_NOT_WRITTEN line with real checks; a case with 0 executed checks is FAIL,
// never PASS (07 §5.1). Case IDs must stay in sync with tests/e0_registry.tsv.
#include "test_harness.hpp"
#include "cpulp/version.hpp"

CPULP_CASE("E0-I-REL-01") { CPULP_TEST_NOT_WRITTEN("WP-0 (owner A)"); }
CPULP_CASE("E0-I-REL-02") { CPULP_TEST_NOT_WRITTEN("WP-C5 (owner C)"); }
