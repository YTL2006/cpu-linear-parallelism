// tests/integration/operator_test.cpp — E0-I-OPF32-01 .. E0-I-OPW8-05 (11 cases) (05). Owner: A (WP-A3).
// WP-0 SHELL: every case reports NOT_RUN until its owner writes it. Replace the
// CPULP_TEST_NOT_WRITTEN line with real checks; a case with 0 executed checks is FAIL,
// never PASS (07 §5.1). Case IDs must stay in sync with tests/e0_registry.tsv.
#include "test_harness.hpp"
#include "cpulp/linear_operator.hpp"
#include "guarded_matrix.hpp"

#include <limits>

using namespace cpulp;
using cpulp::test::GuardedMatrix;

CPULP_CASE("E0-I-OPF32-01") { CPULP_TEST_NOT_WRITTEN("WP-A3 (owner A)"); }
CPULP_CASE("E0-I-OPF32-02") { CPULP_TEST_NOT_WRITTEN("WP-A3 (owner A)"); }
CPULP_CASE("E0-I-OPF32-03") { CPULP_TEST_NOT_WRITTEN("WP-A3 (owner A)"); }

CPULP_CASE("E0-I-OPF32-04") {
    GuardedMatrix<float> x(2, 3, 5, 999.0f);
    GuardedMatrix<float> w(3, 2, 4, 888.0f);
    GuardedMatrix<float> y(2, 2, 6, 777.0f);

    const float x_data[2][3] = {
        {1.0f, 2.0f, 3.0f},
        {4.0f, 5.0f, 6.0f}
    };

    const float w_data[3][2] = {
        {7.0f, 8.0f},
        {9.0f, 10.0f},
        {11.0f, 12.0f}
    };

    [[maybe_unused]] const float expected[2][2] = {
        {58.0f, 64.0f},
        {139.0f, 154.0f}
    };

    for(std::size_t i = 0; i < 2; i++){
        for(std::size_t k = 0; k < 3; k++){
            x.at(i, k) = x_data[i][k];
        }
    }

    for(std::size_t k = 0; k < 3; k++){
        for(std::size_t j = 0; j < 2; j++){
            w.at(k, j) = w_data[k][j];
        }
    }

    for(std::size_t i = 0; i < 2; i++){
        for(std::size_t j = 0; j < 2; j++){
            y.at(i, j) =
                std::numeric_limits<float>::quiet_NaN();
        }
    }

    // TODO: 建立 PartitionPlan。
    // TODO: 建立並啟動 Executor。
    // TODO: 呼叫 linear_fp32()。
    // TODO: 停止 Executor，恢復 affinity。
    // TODO: 比對 expected、檢查 padding/canary。

    CPULP_TEST_NOT_WRITTEN(
        "E0-I-OPF32-04 executor integration pending"
    );
}

CPULP_CASE("E0-I-OPF32-05") { CPULP_TEST_NOT_WRITTEN("WP-A3 (owner A)"); }
CPULP_CASE("E0-I-OPF32-06") { CPULP_TEST_NOT_WRITTEN("WP-A3 (owner A)"); }
CPULP_CASE("E0-I-OPW8-01") { CPULP_TEST_NOT_WRITTEN("WP-A3 (owner A)"); }
CPULP_CASE("E0-I-OPW8-02") { CPULP_TEST_NOT_WRITTEN("WP-A3 (owner A)"); }
CPULP_CASE("E0-I-OPW8-03") { CPULP_TEST_NOT_WRITTEN("WP-A3 (owner A)"); }
CPULP_CASE("E0-I-OPW8-04") { CPULP_TEST_NOT_WRITTEN("WP-A3 (owner A)"); }
CPULP_CASE("E0-I-OPW8-05") { CPULP_TEST_NOT_WRITTEN("WP-A3 (owner A)"); }
