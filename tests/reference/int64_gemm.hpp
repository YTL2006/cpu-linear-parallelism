// tests/reference/int64_gemm.hpp — independent INT64 oracle for the INT8 kernel (03 §3.4).
// Owner: B (WP-B4). PROPOSED WP-0 placeholder signature; the owner may revise it before use.
#pragma once

#include <cstddef>
#include <cstdint>

#include "cpulp/matrix.hpp"

namespace cpulp::reference {

// acc[i*ld + j] = sum_k int64(xq[i][k]) * int64(wq[k][j]); ld >= wq.cols.
Status int64_gemm_reference(const ConstI8View& xq, const ConstI8View& wq, std::int64_t* acc,
                            std::size_t ld) noexcept;

}  // namespace cpulp::reference
