// tests/reference/int64_gemm.hpp — independent INT64 oracle for the INT8 kernel (03 §3.4).
// Owner: B (WP-B4). PROPOSED WP-0 placeholder signature; the owner may revise it before use.
#pragma once

#include <cstddef>
#include <cstdint>

#include "cpulp/matrix.hpp"

namespace cpulp::reference {

// acc[i*ld + j] = sum_k int64(xq[i][k]) * int64(wq[k][j]); ld >= wq.cols.
// Overwrites (does not accumulate into) the logical elements of acc; padding untouched.
// Errors: null pointer -> kInvalidArgument; K mismatch -> kInvalidShape; ld < N ->
// kInvalidStride; extent / byte-size overflow of xq, wq or acc (M x N, stride ld) ->
// kSizeOverflow; K > INT64_MAX / 16384 (sum could overflow int64) -> kRangeViolation.
Status int64_gemm_reference(const ConstI8View& xq, const ConstI8View& wq, std::int64_t* acc,
                            std::size_t ld) noexcept;

}  // namespace cpulp::reference
