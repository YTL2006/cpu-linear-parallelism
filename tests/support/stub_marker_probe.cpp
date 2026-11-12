// tests/support/stub_marker_probe.cpp — fixture executable for E0-U-STUB-04. Owner: A (WP-0).
// Contains one stub that is never called, to prove the binary scan of check_stubs.py counts
// stubs independent of execution. Test-only: not part of the candidate link closure, so it
// never affects the formal candidate's stub_count (errata C2).
#include <cstdio>

#include "cpulp/status.hpp"

void cpulp_fixture_never_called() noexcept;
void cpulp_fixture_never_called() noexcept { CPULP_STUB("FIXTURE stub_marker_probe never_called"); }

int main() {
  std::printf("stub_marker_probe: contains one never-called CPULP_STUB\n");
  return 0;
}
