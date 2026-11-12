// FIXTURE (not compiled): a stub written without the macros, for E0-U-STUB-03.
#include "cpulp/status.hpp"
cpulp::Status fixture_bypass() noexcept {
  return cpulp::Status{cpulp::ErrorCode::kNotImplemented, 0, "FIXTURE bypass"};
}
