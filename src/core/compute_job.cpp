// src/core/compute_job.cpp — validate_job (02 C3.1). Owner: A (contract file owner).
// 01/06 assign the job *factories* to B/A/C; validate_job lives here and A completes it before
// WP-C2a integration (06 §4). Checks observable fields only (02 C3.1). SKELETON: stub.
#include "cpulp/compute_job.hpp"

namespace cpulp {

Status validate_job(const ComputeJob&) noexcept {
  CPULP_STATUS_STUB("WP-0/A validate_job");
}

}  // namespace cpulp
