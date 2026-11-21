#include "test_harness.hpp"

#include "cpulp/kernel_i8.hpp"
#include "cpulp/quantization.hpp"

#include "deterministic_rng.hpp"
#include "guarded_matrix.hpp"
#include "int64_gemm.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

using namespace cpulp;
using cpulp::test::DeterministicRng;
using cpulp::test::GuardedMatrix;

namespace {

void check_against_oracle(const GuardedMatrix<std::int8_t>& xq,
                          const GuardedMatrix<std::int8_t>& wq,
                          GuardedMatrix<std::int32_t>& acc,
                          const Region& region) {
    const I32View acc_view = acc.view();

    std::vector<std::int32_t> before(acc_view.rows * acc_view.ld);
    std::vector<std::int64_t> expected(acc_view.rows * acc_view.ld, 0);

    for(std::size_t i = 0; i < acc_view.rows; i++) {
        for(std::size_t j = 0; j < acc_view.ld; j++) {
            before[i * acc_view.ld + j] = acc.at(i, j);
        }
    }

    const Status status = reference::int64_gemm_reference(
        xq.cview(),
        wq.cview(),
        expected.data(),
        acc_view.ld
    );

    CPULP_REQUIRE_IMPLEMENTED(status);
    CPULP_CHECK_OK(status);

    i8_region_accumulate(
        xq.cview(),
        wq.cview(),
        acc_view,
        region
    );

    for(std::size_t i = 0; i < acc_view.rows; i++) {
        for(std::size_t j = 0; j < acc_view.cols; j++) {
            const bool inside =
                region.m_begin <= i && i < region.m_end &&
                region.n_begin <= j && j < region.n_end;

            std::int64_t result = before[i * acc_view.ld + j];

            if(inside) {
                result += expected[i * acc_view.ld + j];
            }

            CPULP_CHECK(
                static_cast<std::int64_t>(acc.at(i, j)) == result
            );
        }

        for(std::size_t j = acc_view.cols; j < acc_view.ld; j++) {
            CPULP_CHECK(
                acc.at(i, j) == before[i * acc_view.ld + j]
            );
        }
    }

    CPULP_CHECK(xq.intact());
    CPULP_CHECK(wq.intact());
    CPULP_CHECK(acc.intact());
}

}  // namespace

CPULP_CASE("E0-U-I8-01") {
    struct Shape3 {
        std::size_t m;
        std::size_t k;
        std::size_t n;
    };

    const Shape3 shapes[] = {
        {1, 1, 1},
        {2, 3, 5},
        {3, 7, 2},
        {7, 9, 13}
    };

    DeterministicRng rng(12345);

    for(const Shape3& s : shapes) {
        GuardedMatrix<std::int8_t> xq(
            s.m, s.k, s.k + 2, 55
        );

        GuardedMatrix<std::int8_t> wq(
            s.k, s.n, s.n + 3, 55
        );

        GuardedMatrix<std::int32_t> acc(
            s.m, s.n, s.n + 2, 123456
        );

        for(std::size_t i = 0; i < s.m; i++) {
            for(std::size_t k = 0; k < s.k; k++) {
                xq.at(i, k) = rng.next_int8_symmetric();
            }
        }

        for(std::size_t k = 0; k < s.k; k++) {
            for(std::size_t j = 0; j < s.n; j++) {
                wq.at(k, j) = rng.next_int8_symmetric();
            }
        }

        for(std::size_t i = 0; i < s.m; i++) {
            for(std::size_t j = 0; j < s.n; j++) {
                acc.at(i, j) = 0;
            }
        }

        check_against_oracle(
            xq,
            wq,
            acc,
            Region{0, s.m, 0, s.n}
        );
    }
}

CPULP_CASE("E0-U-I8-02") {
    constexpr std::size_t M = 3;
    constexpr std::size_t K = 11;
    constexpr std::size_t N = 5;

    for(int mode = 0; mode < 3; mode++) {
        GuardedMatrix<std::int8_t> xq(M, K, K + 2, 33);
        GuardedMatrix<std::int8_t> wq(K, N, N + 2, 33);
        GuardedMatrix<std::int32_t> acc(M, N, N + 2, 999);

        for(std::size_t i = 0; i < M; i++) {
            for(std::size_t k = 0; k < K; k++) {
                if(mode == 0) {
                    xq.at(i, k) = 127;
                } else if(mode == 1) {
                    xq.at(i, k) = -127;
                } else {
                    xq.at(i, k) = ((i + k) % 2 == 0) ? 127 : -127;
                }
            }
        }

        for(std::size_t k = 0; k < K; k++) {
            for(std::size_t j = 0; j < N; j++) {
                if(mode == 0) {
                    wq.at(k, j) = 127;
                } else if(mode == 1) {
                    wq.at(k, j) = 127;
                } else {
                    wq.at(k, j) = ((k + j) % 2 == 0) ? -127 : 127;
                }
            }
        }

        for(std::size_t i = 0; i < M; i++) {
            for(std::size_t j = 0; j < N; j++) {
                acc.at(i, j) = 0;
            }
        }

        check_against_oracle(
            xq,
            wq,
            acc,
            Region{0, M, 0, N}
        );
    }
}

CPULP_CASE("E0-U-I8-03") {
    constexpr std::size_t M = 4;
    constexpr std::size_t K = 7;
    constexpr std::size_t N = 6;

    GuardedMatrix<std::int8_t> xq(M, K, K + 5, 42);
    GuardedMatrix<std::int8_t> wq(K, N, N + 4, 42);
    GuardedMatrix<std::int32_t> acc(M, N, N + 6, 7654321);

    for(std::size_t i = 0; i < M; i++) {
        for(std::size_t k = 0; k < K; k++) {
            xq.at(i, k) = static_cast<std::int8_t>(
                static_cast<int>((i * 7 + k * 3) % 19) - 9
            );
        }
    }

    for(std::size_t k = 0; k < K; k++) {
        for(std::size_t j = 0; j < N; j++) {
            wq.at(k, j) = static_cast<std::int8_t>(
                static_cast<int>((k * 5 + j * 7) % 23) - 11
            );
        }
    }

    for(std::size_t i = 0; i < M; i++) {
        for(std::size_t j = 0; j < N; j++) {
            acc.at(i, j) = ((i + j) % 2 == 0) ? 100 : -200;
        }
    }

    check_against_oracle(
        xq,
        wq,
        acc,
        Region{1, 3, 1, 5}
    );
}

CPULP_CASE("E0-U-I8-04") {
    constexpr std::size_t K = kMaxKForInt32;

    GuardedMatrix<std::int8_t> xq(1, K, K, 0);
    GuardedMatrix<std::int8_t> wq(K, 1, 1, 0);
    GuardedMatrix<std::int32_t> acc(1, 1, 1, 0);

    for(std::size_t k = 0; k < K; k++) {
        xq.at(0, k) = 127;
        wq.at(k, 0) = 127;
    }

    acc.at(0, 0) = 0;

    check_against_oracle(
        xq,
        wq,
        acc,
        Region{0, 1, 0, 1}
    );

    CPULP_CHECK(acc.at(0, 0) == 2147479576);
}

CPULP_CASE("E0-U-I8-05") {
    CPULP_CHECK_OK(
        validate_k_bound(kMaxKForInt32)
    );

    CPULP_EXPECT_CODE(
        validate_k_bound(kMaxKForInt32 + 1),
        ErrorCode::kRangeViolation
    );
}

CPULP_CASE("E0-U-I8-06") {
    GuardedMatrix<std::int8_t> xq(2, 3, 5, -128);

    for(std::size_t i = 0; i < 2; i++) {
        for(std::size_t j = 0; j < 3; j++) {
            xq.at(i, j) = 127;
        }
    }

    CPULP_CHECK_OK(
        validate_symmetric_int8(xq.cview())
    );

    xq.at(1, 1) = -128;

    CPULP_EXPECT_CODE(
        validate_symmetric_int8(xq.cview()),
        ErrorCode::kRangeViolation
    );

    CPULP_CHECK(xq.intact());
}
