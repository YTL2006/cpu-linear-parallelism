// Separate untimed diagnostic path.
// Never called from a formal measurement.

#include "bench/numerical_evidence.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <locale>
#include <memory>
#include <sstream>
#include <vector>

#include "bench/cleanup_guard.hpp"
#include "bench/inputs.hpp"
#include "bench/json_util.hpp"
#include "bench/scopes.hpp"
#include "bench/validation.hpp"

#include "cpulp/linear_operator.hpp"

namespace cpulp::bench {
namespace {

struct ReplayBuffers {
    Matrix<float> y;
    W8A8Workspace ws;
    W8A8PreparedWeights pw;
};

Status invalid(const char* site) {
    return Status{
        ErrorCode::kInvalidArgument, 0, site
    };
}

Status validation_failure(const char* site) {
    return Status{
        ErrorCode::kValidationFailed, 0, site
    };
}

template<typename T>
void emit_hex_array(
    std::ostream& out,
    const std::vector<T>& values) {

    out << "[";

    for(std::size_t i = 0; i < values.size(); ++i) {
        if(i > 0) out << ",";

        // Hexadecimal floats preserve the exact binary value.
        out << "\"" << std::hexfloat
            << static_cast<double>(values[i])
            << std::defaultfloat << "\"";
    }

    out << "]";
}

Status write_exclusive(
    const std::string& path,
    const std::string& content) {

    errno = 0;

    std::FILE* f = std::fopen(path.c_str(), "wx");

    if(f == nullptr) {
        return Status{
            ErrorCode::kInternal,
            errno,
            "numerical_replay.open"
        };
    }

    const bool written =
        std::fwrite(
            content.data(), 1, content.size(), f
        ) == content.size();

    const int write_errno = errno;

    errno = 0;

    const bool closed = std::fclose(f) == 0;
    const int close_errno = errno;

    if(!written) {
        return Status{
            ErrorCode::kInternal,
            write_errno,
            "numerical_replay.write"
        };
    }

    if(!closed) {
        return Status{
            ErrorCode::kInternal,
            close_errno,
            "numerical_replay.close"
        };
    }

    return Status{};
}

}  // namespace


Status run_numerical_replay(
    const std::vector<ConfigRow>& rows,
    const SessionContext& session,
    const std::string& plan_sha256,
    const std::string& output_path) {

    if(session.mode != Mode::kDiagnostic || rows.empty()) {
        return invalid("numerical_replay.mode_or_rows");
    }

    const Shape shape = rows.front().shape;

    if(rows.front().family != "q" ||
       (shape.m != 1 && shape.m != 8 && shape.m != 128) ||
       shape.k != 2048 || shape.n != 2048) {
        return invalid("numerical_replay.shape");
    }

    const std::string expected_block =
        "q-m" + std::to_string(shape.m);

    const std::string expected_sid =
        session.campaign_id + "-" +
        session.replicate_id + "-" +
        expected_block;

    if(session.process_block_id != expected_block ||
       session.session_id != expected_sid) {
        return invalid("numerical_replay.session_identity");
    }

    // Require the real E3 Direct1 operator configurations.
    bool have_fp32 = false;
    bool have_w8 = false;

    for(const auto& row : rows) {
        if(row.executor != ExecutorKind::kDirect ||
           row.partition != PartitionKind::kNone ||
           row.requested_p != 1 ||
           row.scope != Scope::kOperatorPreallocatedV1) {
            continue;
        }

        if(row.dtype == DType::kFp32) {
            have_fp32 = true;
        } else if(row.dtype == DType::kW8A8) {
            have_w8 = true;
        }
    }

    if(!have_fp32 || !have_w8) {
        return invalid("numerical_replay.missing_counterpart");
    }

    // Reproduce exactly the campaign/replicate/family/M input.
    // Also construct both independent references.
    BlockInputs inputs{};

    Status st = prepare_block(
        rows,
        session,
        InjectNonFinite::kNone,
        &inputs
    );

    if(!st.ok()) return st;

    const std::size_t count = shape.m * shape.n;

    if(!inputs.ref.fp32_ready ||
       !inputs.ref.w8a8_ready ||
       inputs.ref.r.size() != count) {
        return validation_failure(
            "numerical_replay.reference"
        );
    }

    for(double value : inputs.ref.r) {
        if(!std::isfinite(value)) {
            return validation_failure(
                "numerical_replay.nonfinite_fp64"
            );
        }
    }

    CallerPlacement placement;
    std::unique_ptr<Executor> executor;
    auto buf = std::make_unique<ReplayBuffers>();

    CleanupGuard<ReplayBuffers> cleanup{
        placement, executor, buf
    };

    PartitionPlan plan{};
    OperatorCallInfo info{};

    std::vector<float> actual;
    std::string wq_hash;
    std::string output_checksum;
    float scale_w = 0.0f;

    // All operations below are untimed.
    st = placement.acquire(session.cpu_map, 1);

    if(st.ok()) {
        st = Matrix<float>::allocate(
            shape.m, shape.n, shape.n, &buf->y
        );
    }

    if(st.ok()) {
        zero_logical(buf->y.view());

        st = make_w8a8_workspace(
            shape, &buf->ws
        );
    }

    if(st.ok()) {
        st = prepare_w8a8_weights(
            as_const(inputs.w.view()),
            &buf->pw
        );
    }

    if(st.ok()) {
        buf->pw.w_hash = inputs.w_hash;
        scale_w = buf->pw.scale_w;

        st = check_prepared_weights(
            as_const(buf->pw.wq.view()),
            scale_w,
            inputs.ref
        );
    }

    if(st.ok()) {
        st = make_plan(
            shape,
            PartitionKind::kNone,
            1,
            &plan
        );
    }

    if(st.ok()) {
        st = validate_plan(plan);
    }

    if(st.ok()) {
        st = make_executor(
            ExecutorConfig{
                ExecutorKind::kDirect,
                1,
                AffinityPolicy::kPinAndVerify
            },
            &executor
        );
    }

    if(st.ok()) {
        st = executor->start(placement);
    }

    // Actual W8A8 operator, not a reference substitute.
    if(st.ok()) {
        st = linear_w8a8(
            as_const(inputs.x.view()),
            buf->pw,
            buf->y.view(),
            buf->ws,
            plan,
            *executor,
            &info
        );
    }

    // Finite output and exact numerical validation.
    if(st.ok()) {
        st = check_w8a8_operator(
            as_const(buf->y.view()),
            info.scale_x,
            inputs.ref
        );
    }

    if(st.ok()) {
        st = check_quantized_input(
            as_const(buf->ws.xq.view()),
            info.scale_x,
            inputs.ref
        );
    }

    if(st.ok()) {
        st = check_w8a8_compute(
            as_const(buf->ws.acc.view()),
            inputs.ref
        );
    }

    if(st.ok()) {
        st = check_prepared_weights(
            as_const(buf->pw.wq.view()),
            scale_w,
            inputs.ref
        );
    }

    if(st.ok()) {
        const ConstI8View wq =
            as_const(buf->pw.wq.view());

        wq_hash = hex64(
            fnv1a64_logical(
                wq.data,
                sizeof(std::int8_t),
                wq.rows,
                wq.cols,
                wq.ld
            )
        );

        const ConstF32View y =
            as_const(buf->y.view());

        output_checksum = hex64(
            checksum_f32(y)
        );

        // Copy only logical output elements, never padding.
        actual.resize(count);

        for(std::size_t i = 0; i < y.rows; ++i) {
            std::copy_n(
                y.data + i * y.ld,
                y.cols,
                actual.data() + i * y.cols
            );
        }
    }

    // Stop executor, release resources and restore affinity.
    const Status restored = cleanup.finish();

    if(!restored.ok()) return restored;
    if(!st.ok()) return st;

    st = verify_block_inputs(inputs);

    if(!st.ok()) return st;

    if(actual.size() != count) {
        return validation_failure(
            "numerical_replay.output_count"
        );
    }

    const std::string reference_hash = hex64(
        fnv1a64_logical(
            inputs.ref.r.data(),
            sizeof(double),
            shape.m,
            shape.n,
            shape.n
        )
    );

    // Serialization takes place only after successful cleanup.
    std::ostringstream out;
    out.imbue(std::locale::classic());

    out << "{\n"
        << "\"schema_version\":\"rq3_numerical_evidence_v1\",\n"
        << "\"mode\":\"diagnostic\",\n"
        << "\"method\":\"untimed_direct1_replay\",\n"
        << "\"validation\":\"pass\",\n"
        << "\"reference_kind\":\"original_fp32_fp64\",\n"
        << "\"campaign_id\":" << json_quote(session.campaign_id) << ",\n"
        << "\"replicate_id\":" << json_quote(session.replicate_id) << ",\n"
        << "\"source_session_id\":" << json_quote(session.session_id) << ",\n"
        << "\"source_rev\":" << json_quote(session.source_rev) << ",\n"
        << "\"build_variant_id\":" << json_quote(session.build_variant_id) << ",\n"
        << "\"binary_sha256\":" << json_quote(session.binary_sha256) << ",\n"
        << "\"plan_sha256\":" << json_quote(plan_sha256) << ",\n"
        << "\"cpu_map_id\":" << json_quote(session.cpu_map_id) << ",\n"
        << "\"family\":\"q\",\n"
        << "\"m\":" << shape.m << ",\n"
        << "\"k\":" << shape.k << ",\n"
        << "\"n\":" << shape.n << ",\n"
        << "\"count\":" << count << ",\n"
        << "\"input_seed_scheme\":\"cpulp-input-v2\",\n"
        << "\"input_seed\":" << json_quote(std::to_string(session.input_seed)) << ",\n"
        << "\"x_hash\":" << json_quote(hex64(inputs.x_hash)) << ",\n"
        << "\"w_hash\":" << json_quote(hex64(inputs.w_hash)) << ",\n"
        << "\"wq_hash\":" << json_quote(wq_hash) << ",\n"
        << "\"scale_x\":" << json_quote(hexfloat(info.scale_x)) << ",\n"
        << "\"scale_w\":" << json_quote(hexfloat(scale_w)) << ",\n"
        << "\"output_checksum\":" << json_quote(output_checksum) << ",\n"
        << "\"reference_hash\":" << json_quote(reference_hash) << ",\n"
        << "\"value_encoding\":\"hexfloat_row_major\",\n"
        << "\"y_w8a8\":";

    emit_hex_array(out, actual);

    out << ",\n\"r_fp64\":";

    emit_hex_array(out, inputs.ref.r);

    out << "\n}\n";

    if(!out.good()) {
        return Status{
            ErrorCode::kInternal,
            0,
            "numerical_replay.serialize"
        };
    }

    return write_exclusive(
        output_path, out.str()
    );
}

}  // namespace cpulp::bench
