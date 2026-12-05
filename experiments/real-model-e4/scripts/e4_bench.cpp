#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "bench/config_table.hpp"
#include "bench/inputs.hpp"
#include "bench/scopes.hpp"
#include "bench/validation.hpp"

using namespace cpulp;
using namespace cpulp::bench;
namespace fs = std::filesystem;

void require(Status st) {
    if (!st.ok()) {
        throw std::runtime_error(
            std::string(to_string(st.code)) +
            " @ " + (st.site ? st.site : "unknown")
        );
    }
}

void ensure(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}

void load_matrix(
    const fs::path& path,
    std::size_t rows,
    std::size_t cols,
    Matrix<float>& matrix
) {
    require(Matrix<float>::allocate(
        rows, cols, cols, &matrix
    ));

    const auto bytes = rows * cols * sizeof(float);

    ensure(fs::file_size(path) == bytes,
           "Incorrect file size: " + path.string());

    std::ifstream f(path, std::ios::binary);

    ensure(static_cast<bool>(f.read(
        reinterpret_cast<char*>(matrix.view().data),
        bytes
    )), "Read failed: " + path.string());

    require(validate_finite(as_const(matrix.view())));
}

void prepare_real(
    const fs::path& root,
    const ConfigRow& row,
    BlockInputs& in
) {
    in.family = row.family;
    in.shape = row.shape;

    const auto s = in.shape;

    load_matrix(
        root / (in.family + "_W.f32"),
        s.k, s.n, in.w
    );

    load_matrix(
        root / (in.family + "_X_m" +
                std::to_string(s.m) + ".f32"),
        s.m, s.k, in.x
    );

    const auto x = as_const(in.x.view());
    const auto w = as_const(in.w.view());

    in.x_hash = fnv1a64_logical(
        x.data, sizeof(float), x.rows, x.cols, x.ld
    );

    in.w_hash = fnv1a64_logical(
        w.data, sizeof(float), w.rows, w.cols, w.ld
    );

    require(build_fp32_reference(x, w, &in.ref));
    require(build_w8a8_reference(x, w, &in.ref));

    in.ready = true;
}

void write_error(
    const std::string& path,
    const std::string& dataset,
    int round,
    const BlockInputs& in
) {
    const auto& r = in.ref.r;
    const auto& y = in.ref.y;

    ensure(!r.empty() && r.size() == y.size(),
           "Reference size mismatch");

    double abs_sum = 0;
    double sq_sum = 0;
    double max_abs = 0;
    double rr = 0;
    double yy = 0;
    double dot = 0;

    for (std::size_t i = 0; i < r.size(); ++i) {
        const double a = r[i];
        const double b = y[i];
        const double e = std::abs(a - b);

        abs_sum += e;
        sq_sum += e * e;
        max_abs = std::max(max_abs, e);

        rr += a * a;
        yy += b * b;
        dot += a * b;
    }

    ensure(rr > 0 && yy > 0,
           "Undefined relative error or cosine");

    std::ofstream f(path);

    f << "dataset,round,family,m,k,n,"
         "scale_x,scale_w,mae,rmse,max_abs,"
         "relative_l2,cosine_similarity\n";

    f << std::setprecision(17)
      << dataset << ',' << round << ','
      << in.family << ','
      << in.shape.m << ','
      << in.shape.k << ','
      << in.shape.n << ','
      << in.ref.scale_x << ','
      << in.ref.scale_w << ','
      << abs_sum / r.size() << ','
      << std::sqrt(sq_sum / r.size()) << ','
      << max_abs << ','
      << std::sqrt(sq_sum / rr) << ','
      << dot / std::sqrt(rr * yy) << '\n';

    f.flush();
    ensure(static_cast<bool>(f), "Error CSV write failed");
}

int main(int argc, char** argv) {
    try {
        ensure(argc == 8,
            "Usage: e4_bench DATASET FAMILY M ROUND "
            "TENSOR_DIR MATRIX_TSV OUTPUT_PREFIX");

        const std::string dataset = argv[1];
        const std::string family = argv[2];
        const auto m = std::stoul(argv[3]);
        const int round = std::stoi(argv[4]);
        const fs::path tensor_dir = argv[5];
        const std::string matrix_tsv = argv[6];
        const std::string prefix = argv[7];

        ensure(dataset == "real" || dataset == "synthetic",
               "Unknown dataset");

        ensure(round >= 1 && round <= 3,
               "Round must be 1..3");

        std::vector<ConfigRow> all, rows;

        require(load_config_table(
            matrix_tsv.c_str(), &all
        ));

        // Reuse configurations from the formal matrix.
        for (auto row : all) {
            if (row.family != family ||
                row.shape.m != m ||
                row.scope != Scope::kOperatorPreallocatedV1)
                continue;

            const bool direct =
                row.executor == ExecutorKind::kDirect &&
                row.requested_p == 1;

            const auto partition = m == 1
                ? PartitionKind::kN
                : PartitionKind::kM;

            const bool pool =
                row.executor == ExecutorKind::kPool &&
                row.partition == partition &&
                (row.requested_p == 4 ||
                 row.requested_p == 8);

            if (!direct && !pool) continue;

            row.experiments = "E4";
            row.warmups = 5;
            row.timed = 10;

            rows.push_back(row);
        }

        ensure(rows.size() == 6,
               "Expected exactly six configurations");

        // Same order for matched real/synthetic blocks.
        std::mt19937 rng(42);
        std::shuffle(rows.begin(), rows.end(), rng);

        std::rotate(
            rows.begin(),
            rows.begin() + 2 * (round - 1),
            rows.end()
        );

        SessionContext session;

        session.mode = Mode::kDiagnostic;
        session.campaign_id = "e4-" + dataset;
        session.replicate_id = "r" + std::to_string(round);

        session.process_block_id =
            family + "-m" + std::to_string(m);

        session.session_id =
            session.campaign_id + "-" +
            session.replicate_id + "-" +
            session.process_block_id;

        session.input_seed = 1;
        session.cpu_map_text = "0,2,4,6,8,10,12,14";
        session.cpu_map_id = "e4-even8";

        require(parse_cpu_map(
            session.cpu_map_text.c_str(),
            &session.cpu_map
        ));

        if (const char* s = std::getenv("E4_SOURCE_REV"))
            session.source_rev = s;

        if (const char* s = std::getenv("E4_BINARY_SHA256"))
            session.binary_sha256 = s;

        session.build_variant_id = "e4-external-avx2";

        BlockInputs in;

        std::cerr << "Preparing " << dataset << " "
                  << family << " M=" << m << '\n';

        if (dataset == "real") {
            prepare_real(tensor_dir, rows.front(), in);
        } else {
            // Keep synthetic tensors fixed across rounds,
            // matching the fixed real tensors.
            SessionContext fixed = session;
            fixed.replicate_id = "r1";

            require(prepare_block(
                rows, fixed, InjectNonFinite::kNone, &in
            ));
        }

        const std::string expected_w8_checksum = hex64(
            checksum_f32(ConstF32View{
                in.ref.y.data(),
                in.shape.m,
                in.shape.n,
                in.shape.n
            })
        );

        RawWriter writer;
        require(writer.open(
            (prefix + "-raw.csv").c_str(), session
        ));

        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto& row = rows[i];

            std::cerr << "Running "
                      << row.config_id << '\n';

            std::vector<SampleRecord> records;

            const Status st = run_config(
                row, session, in,
                static_cast<std::int64_t>(i + 1),
                &records
            );

            for (const auto& rec : records)
                require(writer.write(rec));

            require(st);

            int timed = 0;
            int pre = 0;
            int post = 0;

            for (const auto& rec : records) {
                if (rec.sample_kind == SampleKind::kTimed) {
                    ensure(
                        rec.status == RecordStatus::kValid &&
                        rec.elapsed_ns > 0,
                        "Invalid timed sample"
                    );
                    ++timed;
                }

                if (rec.sample_kind == SampleKind::kValidationPre ||
                    rec.sample_kind == SampleKind::kValidationPost) {

                    ensure(
                        rec.correctness == Correctness::kPass &&
                        rec.status == RecordStatus::kValid,
                        "Correctness check failed"
                    );

                    if (row.dtype == DType::kW8A8)
                        ensure(rec.checksum == expected_w8_checksum,
                               "W8A8 reference checksum mismatch");

                    if (rec.sample_kind == SampleKind::kValidationPre)
                        ++pre;
                    else
                        ++post;
                }
            }

            ensure(timed == 10 && pre == 1 && post == 1,
                   "Incomplete configuration");
        }

        require(verify_block_inputs(in));
        require(writer.close());

        write_error(
            prefix + "-error.csv", dataset, round, in
        );

        std::cerr << "PASS: 6 configurations, "
                     "60 timed calls, 12 validation checks\n";

        return 0;

    } catch (const std::exception& e) {
        std::cerr << "E4 FAILED: " << e.what() << '\n';
        return 1;
    }
}
