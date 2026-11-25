
#include <cmath>
#include <cstddef>
#include <limits>

#include "fp64_gemm.hpp"
#include "test_harness.hpp"

// Test 1: Golden case and padded leading dimensions
CPULP_CASE("SELF-FP64-GOLDEN-01") {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const double dnan = std::numeric_limits<double>::quiet_NaN();

    // X: 2x3, ld=4
    float xdata[] = {
         1.0f, 2.0f, 3.0f, nan,
        -1.0f, 0.5f, 4.0f, nan
    };

    // W: 3x2, ld=3
    float wdata[] = {
         0.5f, -1.0f, nan,
         2.0f,  0.0f, nan,
        -3.0f,  1.0f, nan
    };

    cpulp::ConstF32View x{xdata, 2, 3, 4};
    cpulp::ConstF32View w{wdata, 3, 2, 3};

    // Output: 2x2, ldr=3
    double r[6] = {dnan, dnan, dnan, dnan, dnan, dnan};
    double a[6] = {dnan, dnan, dnan, dnan, dnan, dnan};

    cpulp::Status st = cpulp::reference::fp64_gemm_reference(
        x, w, r, a, 3
    );

    CPULP_CHECK_OK(st);

    // Expected r = XW
    CPULP_CHECK(r[0] == -4.5);
    CPULP_CHECK(r[1] == 2.0);
    CPULP_CHECK(r[3] == -11.5);
    CPULP_CHECK(r[4] == 5.0);

    // Expected a = sum of absolute products
    CPULP_CHECK(a[0] == 13.5);
    CPULP_CHECK(a[1] == 4.0);
    CPULP_CHECK(a[3] == 13.5);
    CPULP_CHECK(a[4] == 5.0);

    // Output padding must remain unchanged
    CPULP_CHECK(std::isnan(r[2]));
    CPULP_CHECK(std::isnan(r[5]));
    CPULP_CHECK(std::isnan(a[2]));
    CPULP_CHECK(std::isnan(a[5]));
}

// Test 2: Invalid pointers, shapes and strides
CPULP_CASE("SELF-FP64-INVALID-01") {
    float xdata[6] = {
        1.0f, 2.0f, 3.0f,
        4.0f, 5.0f, 6.0f
    };

    float wdata[6] = {
        1.0f, 2.0f,
        3.0f, 4.0f,
        5.0f, 6.0f
    };

    double r[4] = {};
    double a[4] = {};

    cpulp::ConstF32View x{xdata, 2, 3, 3};
    cpulp::ConstF32View w{wdata, 3, 2, 2};

    using cpulp::ErrorCode;

    // Null output
    CPULP_EXPECT_CODE(
        cpulp::reference::fp64_gemm_reference(x, w, nullptr, a, 2),
        ErrorCode::kInvalidArgument
    );

    CPULP_EXPECT_CODE(
        cpulp::reference::fp64_gemm_reference(x, w, r, nullptr, 2),
        ErrorCode::kInvalidArgument
    );

    // Null input
    cpulp::ConstF32View null_x{nullptr, 2, 3, 3};

    CPULP_EXPECT_CODE(
        cpulp::reference::fp64_gemm_reference(null_x, w, r, a, 2),
        ErrorCode::kInvalidArgument
    );

    // Zero dimension
    cpulp::ConstF32View empty_x{xdata, 0, 3, 3};

    CPULP_EXPECT_CODE(
        cpulp::reference::fp64_gemm_reference(empty_x, w, r, a, 2),
        ErrorCode::kInvalidShape
    );

    // K mismatch: X is 2x3, W is 2x2
    cpulp::ConstF32View wrong_w{wdata, 2, 2, 2};

    CPULP_EXPECT_CODE(
        cpulp::reference::fp64_gemm_reference(x, wrong_w, r, a, 2),
        ErrorCode::kInvalidShape
    );

    // Invalid input stride
    cpulp::ConstF32View bad_x{xdata, 2, 3, 2};

    CPULP_EXPECT_CODE(
        cpulp::reference::fp64_gemm_reference(bad_x, w, r, a, 2),
        ErrorCode::kInvalidStride
    );

    // Invalid output stride: ldr < N
    CPULP_EXPECT_CODE(
        cpulp::reference::fp64_gemm_reference(x, w, r, a, 1),
        ErrorCode::kInvalidStride
    );
}

// Test 3: Integer overflow guards
CPULP_CASE("SELF-FP64-OVERFLOW-01") {
    using cpulp::ErrorCode;

    const std::size_t max_size =
        std::numeric_limits<std::size_t>::max();

    float xdata[2] = {1.0f, 2.0f};
    float wdata[1] = {3.0f};

    double r[2] = {};
    double a[2] = {};

    cpulp::ConstF32View w{wdata, 1, 1, 1};

    // Input extent overflow
    cpulp::ConstF32View huge_x{xdata, 2, 1, max_size};

    CPULP_EXPECT_CODE(
        cpulp::reference::fp64_gemm_reference(
            huge_x, w, r, a, 1
        ),
        ErrorCode::kSizeOverflow
    );

    // Output byte-size overflow
    cpulp::ConstF32View x{xdata, 2, 1, 1};

    const std::size_t huge_ldr =
        max_size / sizeof(double) + 1;

    CPULP_EXPECT_CODE(
        cpulp::reference::fp64_gemm_reference(
            x, w, r, a, huge_ldr
        ),
        ErrorCode::kSizeOverflow
    );
}


CPULP_CASE("SELF-FP64-CANCEL-01") {
    // 2^27 is exactly representable in float.
    constexpr float big = 134217728.0f;

    float xdata[] = {big, 1.0f, -big};
    float wdata[] = {big, 1.0f, big};

    cpulp::ConstF32View x{xdata, 1, 3, 3};
    cpulp::ConstF32View w{wdata, 3, 1, 1};

    double r[1] = {};
    double a[1] = {};

    cpulp::Status st = cpulp::reference::fp64_gemm_reference(
        x, w, r, a, 1
    );

    CPULP_CHECK_OK(st);

    // Reference follows the specified double accumulation order.
    CPULP_CHECK(r[0] == 0.0);

    // The absolute-product sum is also accumulated in double.
    CPULP_CHECK(a[0] == 36028797018963968.0);

    // Independent accumulation using long double.
    long double exact_sum = 0.0L;
    long double exact_abs_sum = 0.0L;

    for(std::size_t k = 0; k < 3; k++) {
        long double xv = static_cast<long double>(xdata[k]);
        long double wv = static_cast<long double>(wdata[k]);

        long double product = xv * wv;

        exact_sum += product;
        exact_abs_sum += std::fabs(product);
    }

    // x86-64 long double normally has more precision than double.
    if(std::numeric_limits<long double>::digits >= 55) {
        CPULP_CHECK(exact_sum == 1.0L);
        CPULP_CHECK(exact_abs_sum == 36028797018963969.0L);
    }

    // Cancellation can cause a difference between double
    // accumulation and higher-precision accumulation.
    const long double error =
        std::fabs(static_cast<long double>(r[0]) - exact_sum);

    CPULP_CHECK(error <= 1.0L);
}

