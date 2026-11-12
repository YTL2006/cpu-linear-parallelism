// src/kernels/fp32_region.cpp — WP-B3 (owner B). SKELETON: every function is a stub.
// Contains the FP32 kernel and make_fp32_job (the only way executors obtain the FP32 RegionFn).
#include "cpulp/kernel_fp32.hpp"

namespace cpulp {

void fp32_region_accumulate(const ConstF32View&, const ConstF32View&, const F32View&,
                            const Region&) noexcept {
  CPULP_STUB("WP-B3 fp32_region_accumulate");
}

ComputeJob make_fp32_job(const Fp32RegionArgs*, const PartitionPlan*) noexcept {
  CPULP_STUB("WP-B3 make_fp32_job");
}

}  // namespace cpulp
