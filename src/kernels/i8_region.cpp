// src/kernels/i8_region.cpp — WP-A2 (owner A). SKELETON: every function is a stub.
// Contains the INT8 kernel and make_i8_job (with its entry trampoline when implemented).
#include "cpulp/kernel_i8.hpp"

namespace cpulp {

void i8_region_accumulate(const ConstI8View&, const ConstI8View&, const I32View&,
                          const Region&) noexcept {
  CPULP_STUB("WP-A2 i8_region_accumulate");
}

ComputeJob make_i8_job(const I8RegionArgs*, const PartitionPlan*) noexcept {
  CPULP_STUB("WP-A2 make_i8_job");
}

}  // namespace cpulp
