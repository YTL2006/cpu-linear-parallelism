// tests/stress/runtime_stress_test.cpp — E0-S-REPEAT-01 .. E0-S-BUSY-02 except E0-S-REPEAT-02 and
// E0-S-FAULT-03 (16 cases) (05). Owner: C (WP-C4). The two Spawn-only cases live in
// tests/integration/spawn_test.cpp (WP-C2b, A); their registry label stays `stress`.
// WP-0 SHELL: every case reports NOT_RUN until its owner writes it. Replace the
// CPULP_TEST_NOT_WRITTEN line with real checks; a case with 0 executed checks is FAIL,
// never PASS (07 §5.1). Case IDs must stay in sync with tests/e0_registry.tsv.
#include "test_harness.hpp"
#include "cpulp/executor.hpp"
#include "probe_job.hpp"

CPULP_CASE("E0-S-REPEAT-01") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-UAR-01") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-FAULT-01") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-FAULT-02") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-FAULT-04") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-FAULT-05") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-FAULT-06") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-SHUT-01") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-SHUT-02") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-SHUT-03") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-SHUT-04") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-SHUT-05") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-SHUT-06") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-SHUT-07") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-BUSY-01") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
CPULP_CASE("E0-S-BUSY-02") { CPULP_TEST_NOT_WRITTEN("WP-C4 (owner C)"); }
