# tests/fixtures — synthetic inputs for negative tests (primary implementer: A, WP-0)

Nothing here is compiled into any target (CMake only globs `tests/{unit,integration,stress}/*_test.cpp`)
and nothing here is in the formal candidate's stub-scan scope (errata C2). These trees exist only so
that `tests/support/py_cases.py` can prove the guards reject what they must reject:

| Fixture | Used by | Content |
|---|---|---|
| `stub_tree/` | E0-U-STUB-01 | one `CPULP_STUB(...)` |
| `status_stub_tree/` | E0-U-STUB-02 | one `CPULP_STATUS_STUB(...)` |
| `bypass_tree/` | E0-U-STUB-03 | a hand-written not-implemented return that bypasses the macros |
| `clean_tree/` | positive controls | no stub |
| `registry/` | E0-U-GATE-04 | a 3-ID contract and registries that match / miss / add / duplicate IDs |
