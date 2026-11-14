// tests/integration/spawn_test.cpp — E0-I-AFF-02, E0-S-REPEAT-02, E0-S-FAULT-03 (3 cases) (05).
// Primary implementer: A (WP-C2b Spawn/Join); reviewer: C. Moved from executor_test.cpp and
// runtime_stress_test.cpp; IDs, selectors, labels (integration / stress) and required variants
// are unchanged in tests/e0_registry.tsv. Shared cross-executor cases stay with C.
// WP-0 SHELL: every case reports NOT_RUN until its owner writes it. Replace the
// CPULP_TEST_NOT_WRITTEN line with real checks; a case with 0 executed checks is FAIL,
// never PASS (07 §5.1). Case IDs must stay in sync with tests/e0_registry.tsv.
#include "test_harness.hpp"
#include "cpulp/executor.hpp"
#include "probe_job.hpp"

CPULP_CASE("E0-I-AFF-02") { CPULP_TEST_NOT_WRITTEN("WP-C2b (implementer A)"); }
CPULP_CASE("E0-S-REPEAT-02") { CPULP_TEST_NOT_WRITTEN("WP-C2b (implementer A)"); }
CPULP_CASE("E0-S-FAULT-03") { CPULP_TEST_NOT_WRITTEN("WP-C2b (implementer A)"); }
