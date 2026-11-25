#include "cpulp/kernel_i8.hpp"

namespace cpulp {

void i8_region_entry(const void* ctx, const Region& region) noexcept {
    const auto* args = static_cast<const I8RegionArgs*>(ctx);

    i8_region_accumulate(
        args->xq,
        args->wq,
        args->acc,
        region
    );
}

void i8_region_accumulate(const ConstI8View& xq, const ConstI8View& wq, const I32View& acc, const Region& region) noexcept {
	for(std::size_t i = region.m_begin; i < region.m_end; i++) {
        const std::int8_t* x_row = xq.data + i * xq.ld;
        std::int32_t* acc_row = acc.data + i * acc.ld;

        for(std::size_t k = 0; k < xq.cols; k++) {
            const std::int32_t x =
                static_cast<std::int32_t>(x_row[k]);

            const std::int8_t* w_row = wq.data + k * wq.ld;

            for(std::size_t j = region.n_begin; j < region.n_end; j++) {
                acc_row[j] +=
                    x * static_cast<std::int32_t>(w_row[j]);
            }
        }
    }

}

ComputeJob make_i8_job(const I8RegionArgs* args, const PartitionPlan* plan) noexcept {
	return ComputeJob{
        &i8_region_entry,
        args,
        plan,
        JobKind::kI8
    };
}

}  // namespace cpulp
