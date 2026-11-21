#include "test_harness.hpp"
#include "cpulp/quantization.hpp"
#include "guarded_matrix.hpp"
#include "quant_reference.hpp"
#include "cpulp/linear_operator.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

using namespace cpulp;
using cpulp::test::GuardedMatrix;

namespace {

bool same_bits(float a, float b) noexcept {
    return std::memcmp(&a, &b, sizeof(float)) == 0;
}

}  // namespace

// Q-01: all-zero input => scale 1 and all-zero INT8.
CPULP_CASE("E0-U-Q-01") {
    GuardedMatrix<float> x(2, 3, 5, 12345.0f);
    GuardedMatrix<std::int8_t> q(2, 3, 5, 99);

    float scale = -1.0f;
    CPULP_CHECK_OK(compute_symmetric_scale(x.cview(), &scale));
    CPULP_CHECK(same_bits(scale, 1.0f));
    CPULP_CHECK_OK(quantize_symmetric(x.cview(), scale, q.view()));

    for(std::size_t i = 0; i < 2; i++) {
        for(std::size_t j = 0; j < 3; j++) {
            CPULP_CHECK(q.at(i, j) == 0);
        }
    }

    CPULP_CHECK(x.intact());
    CPULP_CHECK(q.intact());
}

// Q-02: first, middle, last, and negative maximum absolute value.
CPULP_CASE("E0-U-Q-02") {
    const std::array<std::array<float, 5>, 4> values{{
        {{1000.0f, 1.0f, 2.0f, 3.0f, 4.0f}},
        {{1.0f, 2.0f, 3.0f, 4.0f, 1000.0f}},
        {{1.0f, 2.0f, 1000.0f, 3.0f, 4.0f}},
        {{1.0f, -1000.0f, 30.0f, 4.0f, 5.0f}}
    }};

    const float expected = 1000.0f / 127.0f;

    for(const auto& data : values) {
        const ConstF32View x{data.data(), 1, 5, 5};
        float scale = 0.0f;

        CPULP_CHECK_OK(compute_symmetric_scale(x, &scale));
        CPULP_CHECK(same_bits(scale, expected));
    }
}

// Q-03: NaN/+Inf/-Inf at different logical positions.
CPULP_CASE("E0-U-Q-03") {
    const float invalid[] = {
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity()
    };

    for(int t = 0; t < 3; t++) {
        float data[] = {1.0f, 2.0f, 3.0f};
        data[t] = invalid[t];

        const ConstF32View x{data, 1, 3, 3};
        float scale = 42.0f;

        CPULP_EXPECT_CODE(
            compute_symmetric_scale(x, &scale),
            ErrorCode::kNonFiniteInput
        );

        CPULP_CHECK(same_bits(scale, 42.0f));
    }
}

// Q-04: smallest positive subnormal / 127 rounds to zero.
CPULP_CASE("E0-U-Q-04") {
    const float data[] = {
        std::numeric_limits<float>::denorm_min()
    };

    const ConstF32View x{data, 1, 1, 1};
    float scale = 42.0f;

    CPULP_EXPECT_CODE(
        compute_symmetric_scale(x, &scale),
        ErrorCode::kInvalidScale
    );

    CPULP_CHECK(same_bits(scale, 42.0f));
}

// Q-05: std::round must use half-away-from-zero.
CPULP_CASE("E0-U-Q-05") {
    const float data[] = {
        0.5f, 1.5f, 2.5f,
        -0.5f, -1.5f, -2.5f,
        127.0f
    };

    const std::int8_t expected[] = {
        1, 2, 3, -1, -2, -3, 127
    };

    std::int8_t output[7] = {};

    const ConstF32View x{data, 1, 7, 7};
    const I8View q{output, 1, 7, 7};

    float scale = 0.0f;

    CPULP_CHECK_OK(compute_symmetric_scale(x, &scale));
    CPULP_CHECK(same_bits(scale, 1.0f));
    CPULP_CHECK_OK(quantize_symmetric(x, scale, q));

    for(std::size_t j = 0; j < 7; j++) {
        CPULP_CHECK(output[j] == expected[j]);
    }
}

// Q-06: clamp ensures results are in [-127, 127].
CPULP_CASE("E0-U-Q-06") {
    const float data[] = {
        -1e30f, -1000.0f, -127.0f, -1.0f,
        0.0f, 1.0f, 127.0f, 1000.0f, 1e30f
    };

    std::int8_t output[9] = {};

    const ConstF32View x{data, 1, 9, 9};
    const I8View q{output, 1, 9, 9};

    float scanned_scale = 0.0f;
    CPULP_CHECK_OK(compute_symmetric_scale(x, &scanned_scale));

    // Small valid scale deliberately makes division overflow to Inf.
    CPULP_CHECK_OK(quantize_symmetric(x, 1e-30f, q));

    for(std::size_t j = 0; j < 9; j++) {
        const int value = static_cast<int>(output[j]);
        CPULP_CHECK(value >= -127 && value <= 127);
    }

    CPULP_CHECK(output[0] == -127);
    CPULP_CHECK(output[8] == 127);

    CPULP_CHECK_OK(validate_symmetric_int8(as_const(q)));

    // External INT8 input may contain -128.
    output[0] = static_cast<std::int8_t>(-128);

    CPULP_EXPECT_CODE(
        validate_symmetric_int8(as_const(q)),
        ErrorCode::kRangeViolation
    );
}

// Q-07: compare with B's independent reference.
// Until WP-B4 is implemented, correctly remains NOT_RUN.
CPULP_CASE("E0-U-Q-07") {
    const float magnitudes[] = {
        1e-30f, 1e-15f, 1e-3f,
        1.0f, 1e3f, 1e15f, 1e30f
    };

    std::uint32_t seed = 1234567u;

    for(float magnitude : magnitudes) {
        GuardedMatrix<float> x(
            4, 8, 11,
            std::numeric_limits<float>::quiet_NaN()
        );

        GuardedMatrix<std::int8_t> actual(4, 8, 11, 99);
        GuardedMatrix<std::int8_t> expected(4, 8, 11, 99);

        for(std::size_t i = 0; i < 4; i++) {
            for(std::size_t j = 0; j < 8; j++) {
                seed = seed * 1664525u + 1013904223u;

                const int v =
                    static_cast<int>(seed % 2001u) - 1000;

                x.at(i, j) =
                    (static_cast<float>(v) / 1000.0f) * magnitude;
            }
        }

        x.at(0, 0) = magnitude;
        x.at(0, 1) = -magnitude;

        float real_scale = 0.0f;
        float ref_scale = 0.0f;

        const Status ref_status =
            reference::reference_symmetric_scale(
                x.cview(), &ref_scale
            );

        CPULP_REQUIRE_IMPLEMENTED(ref_status);
        CPULP_CHECK_OK(ref_status);

        CPULP_CHECK_OK(
            compute_symmetric_scale(x.cview(), &real_scale)
        );

        CPULP_CHECK(same_bits(real_scale, ref_scale));

        const Status ref_quant_status =
            reference::reference_quantize(
                x.cview(), ref_scale, expected.view()
            );

        CPULP_REQUIRE_IMPLEMENTED(ref_quant_status);
        CPULP_CHECK_OK(ref_quant_status);

        CPULP_CHECK_OK(
            quantize_symmetric(
                x.cview(), real_scale, actual.view()
            )
        );

        for(std::size_t i = 0; i < 4; i++) {
            for(std::size_t j = 0; j < 8; j++) {
                CPULP_CHECK(
                    actual.at(i, j) == expected.at(i, j)
                );
            }
        }

        CPULP_CHECK(x.intact());
        CPULP_CHECK(actual.intact());
        CPULP_CHECK(expected.intact());
    }
}

// Q-08: padding containing huge values or NaN must be ignored.
CPULP_CASE("E0-U-Q-08") {
    GuardedMatrix<float> huge_pad(2, 3, 5, 1e30f);

    GuardedMatrix<float> nan_pad(
        2, 3, 5,
        std::numeric_limits<float>::quiet_NaN()
    );

    GuardedMatrix<std::int8_t> q1(2, 3, 6, 99);
    GuardedMatrix<std::int8_t> q2(2, 3, 6, 99);

    const float values[2][3] = {
        {1.0f, -2.0f, 3.0f},
        {-4.0f, 2.0f, -1.0f}
    };

    for(std::size_t i = 0; i < 2; i++) {
        for(std::size_t j = 0; j < 3; j++) {
            huge_pad.at(i, j) = values[i][j];
            nan_pad.at(i, j) = values[i][j];
        }
    }

    float s1 = 0.0f;
    float s2 = 0.0f;

    CPULP_CHECK_OK(
        compute_symmetric_scale(huge_pad.cview(), &s1)
    );

    CPULP_CHECK_OK(
        compute_symmetric_scale(nan_pad.cview(), &s2)
    );

    CPULP_CHECK(same_bits(s1, 4.0f / 127.0f));
    CPULP_CHECK(same_bits(s1, s2));

    CPULP_CHECK_OK(
        quantize_symmetric(huge_pad.cview(), s1, q1.view())
    );

    CPULP_CHECK_OK(
        quantize_symmetric(nan_pad.cview(), s2, q2.view())
    );

    for(std::size_t i = 0; i < 2; i++) {
        for(std::size_t j = 0; j < 3; j++) {
            CPULP_CHECK(q1.at(i, j) == q2.at(i, j));
        }
    }

    CPULP_CHECK(huge_pad.intact());
    CPULP_CHECK(nan_pad.intact());
    CPULP_CHECK(q1.intact());
    CPULP_CHECK(q2.intact());
}

// Q-09: invalid scale must be rejected before modifying q.
CPULP_CASE("E0-U-Q-09") {
    const float data[] = {1.0f, -2.0f};
    std::int8_t output[] = {55, 66};

    const ConstF32View x{data, 1, 2, 2};
    const I8View q{output, 1, 2, 2};

    float scanned_scale = 0.0f;

    CPULP_CHECK_OK(
        compute_symmetric_scale(x, &scanned_scale)
    );

    const float invalid[] = {
        0.0f,
        -1.0f,
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity()
    };

    for(float scale : invalid) {
        CPULP_EXPECT_CODE(
            quantize_symmetric(x, scale, q),
            ErrorCode::kInvalidScale
        );

        CPULP_CHECK(
            output[0] == 55 && output[1] == 66
        );
    }
}

// Q-10: scale multiplication overflow/underflow.
CPULP_CASE("E0-U-Q-10") {
    float result = 42.0f;

    CPULP_EXPECT_CODE(
        combine_scales(1e30f, 1e30f, &result),
        ErrorCode::kInvalidScale
    );

    CPULP_CHECK(same_bits(result, 42.0f));

    CPULP_EXPECT_CODE(
        combine_scales(1e-30f, 1e-30f, &result),
        ErrorCode::kInvalidScale
    );

    CPULP_CHECK(same_bits(result, 42.0f));

    CPULP_EXPECT_CODE(
        combine_scales(0.0f, 1.0f, &result),
        ErrorCode::kInvalidScale
    );

    CPULP_EXPECT_CODE(
        combine_scales(
            std::numeric_limits<float>::infinity(),
            1.0f,
            &result
        ),
        ErrorCode::kInvalidScale
    );

    CPULP_EXPECT_CODE(
        combine_scales(1.0f, 1.0f, nullptr),
        ErrorCode::kInvalidArgument
    );

    CPULP_CHECK_OK(
        combine_scales(0.5f, 0.25f, &result)
    );

    CPULP_CHECK(same_bits(result, 0.125f));
}

// Q-11 belongs to WP-A3 (prepare_w8a8_weights).
CPULP_CASE("E0-U-Q-11") {
    // Part 1: Reject non-finite weights.
    const float invalid[] = {
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity()
    };

    for(float value : invalid) {
        float data[] = {
            1.0f, 2.0f,
            3.0f, value
        };

        ConstF32View w{data, 2, 2, 2};
        W8A8PreparedWeights prepared;

        Status status = prepare_w8a8_weights(w, &prepared);

        CPULP_REQUIRE_IMPLEMENTED(status);

        CPULP_EXPECT_CODE(
            status,
            ErrorCode::kNonFiniteInput
        );

        CPULP_CHECK(prepared.wq.empty());
        CPULP_CHECK(same_bits(prepared.scale_w, 0.0f));
    }

    // Part 2: Reject K larger than the INT32-safe bound.
    constexpr std::size_t bad_k = kMaxKForInt32 + 1;

    GuardedMatrix<float> large_w(
        bad_k, 1, 1, 0.0f
    );

    W8A8PreparedWeights prepared;

    Status status = prepare_w8a8_weights(
        large_w.cview(), &prepared
    );

    CPULP_REQUIRE_IMPLEMENTED(status);

    CPULP_EXPECT_CODE(
        status,
        ErrorCode::kRangeViolation
    );

    CPULP_CHECK(prepared.wq.empty());
    CPULP_CHECK(same_bits(prepared.scale_w, 0.0f));
    CPULP_CHECK(large_w.intact());
}

// Q-12: repeated quantization must be bitwise deterministic.
CPULP_CASE("E0-U-Q-12") {
    const float data[] = {
        127.0f, -126.0f, 2.5f,
        -2.5f, 0.5f, -0.5f,
        1.5f, -1.5f, 0.0f
    };

    std::int8_t baseline[9] = {};
    std::int8_t current[9] = {};

    const ConstF32View x{data, 1, 9, 9};
    const I8View q_base{baseline, 1, 9, 9};
    const I8View q_current{current, 1, 9, 9};

    float base_scale = 0.0f;

    CPULP_CHECK_OK(
        compute_symmetric_scale(x, &base_scale)
    );

    CPULP_CHECK_OK(
        quantize_symmetric(x, base_scale, q_base)
    );

    for(int repeat = 0; repeat < 100; repeat++) {
        float scale = 0.0f;

        CPULP_CHECK_OK(
            compute_symmetric_scale(x, &scale)
        );

        CPULP_CHECK(same_bits(scale, base_scale));

        CPULP_CHECK_OK(
            quantize_symmetric(x, scale, q_current)
        );

        CPULP_CHECK(
            std::memcmp(
                baseline, current, sizeof(baseline)
            ) == 0
        );
    }
}

// DQ-01: compare with B's independent reference.
// Until WP-B4 is implemented, correctly remains NOT_RUN.
CPULP_CASE("E0-U-DQ-01") {
    const std::int32_t data32[] = {
        0, 12345, -12345, 16777217, 0,
        -16777217, 2147483647, -2147483647, 42, 0
    };

    const std::int64_t data64[] = {
        0, 12345, -12345, 16777217, 0,
        -16777217, 2147483647, -2147483647, 42, 0
    };

    const ConstI32View acc{data32, 2, 4, 5};

    const float scale_x[] = {
        0.5f, 0.03125f, 1e-5f
    };

    const float scale_w[] = {
        0.25f, 3.0f, 1e-4f
    };

    for(int t = 0; t < 3; t++) {
        GuardedMatrix<float> actual(
            2, 4, 6, 9876.0f
        );

        GuardedMatrix<float> expected(
            2, 4, 6, 9876.0f
        );

        float combined = 0.0f;

        CPULP_CHECK_OK(
            combine_scales(
                scale_x[t],
                scale_w[t],
                &combined
            )
        );

        const Status rs =
            reference::reference_dequantize(
                data64,
                5,
                scale_x[t],
                scale_w[t],
                expected.view()
            );

        CPULP_REQUIRE_IMPLEMENTED(rs);
        CPULP_CHECK_OK(rs);

        CPULP_CHECK_OK(
            dequantize(acc, combined, actual.view())
        );

        for(std::size_t i = 0; i < 2; i++) {
            for(std::size_t j = 0; j < 4; j++) {
                CPULP_CHECK(
                    same_bits(
                        actual.at(i, j),
                        expected.at(i, j)
                    )
                );
            }
        }

        CPULP_CHECK(actual.intact());
        CPULP_CHECK(expected.intact());
    }
}

// DQ-02: INT32->FP32 rounding and output overflow.
CPULP_CASE("E0-U-DQ-02") {
    const std::int32_t data[] = {
        16777217, -16777217, 2147483647
    };

    float output[3] = {};

    const ConstI32View acc{data, 1, 3, 3};
    const F32View y{output, 1, 3, 3};

    CPULP_CHECK_OK(
        dequantize(acc, 1.0f, y)
    );

    for(std::size_t j = 0; j < 3; j++) {
        const float expected =
            static_cast<float>(data[j]) * 1.0f;

        CPULP_CHECK(
            same_bits(output[j], expected)
        );
    }

    CPULP_CHECK(
        same_bits(output[0], 16777216.0f)
    );

    CPULP_CHECK(
        same_bits(output[1], -16777216.0f)
    );

    const std::int32_t large_acc[] = {16129};
    float invalid_output[] = {123.0f};

    const ConstI32View big{large_acc, 1, 1, 1};
    const F32View dest{invalid_output, 1, 1, 1};

    const float finite_scale = 0x1.040c2p+116f;

    CPULP_CHECK(std::isfinite(finite_scale));

    CPULP_EXPECT_CODE(
        dequantize(big, finite_scale, dest),
        ErrorCode::kNonFiniteOutput
    );
}

// DQ-03: output padding must remain unchanged.
CPULP_CASE("E0-U-DQ-03") {
    GuardedMatrix<std::int32_t> acc(
        2, 2, 4, -999
    );

    GuardedMatrix<float> y(
        2, 2, 5, 9876.0f
    );

    acc.at(0, 0) = 3;
    acc.at(0, 1) = -4;
    acc.at(1, 0) = 0;
    acc.at(1, 1) = 200;

    CPULP_CHECK_OK(
        dequantize(acc.cview(), 0.5f, y.view())
    );

    CPULP_CHECK(
        same_bits(y.at(0, 0), 1.5f)
    );

    CPULP_CHECK(
        same_bits(y.at(0, 1), -2.0f)
    );

    CPULP_CHECK(
        same_bits(y.at(1, 0), 0.0f)
    );

    CPULP_CHECK(
        same_bits(y.at(1, 1), 100.0f)
    );

    CPULP_CHECK(acc.intact());
    CPULP_CHECK(y.intact());
}