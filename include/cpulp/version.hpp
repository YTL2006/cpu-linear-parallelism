// include/cpulp/version.hpp — contract version strings (02 C0). Owner: A (WP-0).
#pragma once

namespace cpulp {
inline constexpr char kApiContractVersion[]    = "cpulp_api_v0.1";
inline constexpr char kFp32NumericalContract[] = "fp32_ikj_v1";
inline constexpr char kW8A8NumericalContract[] = "symmetric_w8a8_tensor_v1";
inline constexpr char kRawSchemaVersion[]      = "raw_v1";
inline constexpr char kMatrixVersion[]         = "matrix_v1";
}  // namespace cpulp
