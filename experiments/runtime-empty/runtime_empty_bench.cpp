#include <array>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "cpulp/affinity.hpp"
#include "cpulp/compute_job.hpp"
#include "cpulp/executor.hpp"
#include "cpulp/partition.hpp"
#include "bench/timing.hpp"

using namespace cpulp;

struct Config {
    ExecutorKind kind;
    const char* name;
    std::size_t p;
};

struct Sample {
    std::size_t order;
    std::string executor;
    std::size_t p;
    int index;
    bool timed;
    std::int64_t elapsed;
    std::size_t created;
    std::size_t joined;
    std::uint64_t generation;
    std::string cpus;
};

void require(bool condition, const char* site) {
    if (!condition) {
        std::cerr << "FAIL: " << site << '\n';
        std::exit(2);
    }
}

void check(Status status, const char* site) {
    if (!status.ok()) {
        std::cerr << "FAIL: " << site
                  << ": " << to_string(status.code)
                  << " errno=" << status.sys_errno << '\n';
        std::exit(2);
    }
}

int main(int argc, char** argv) {
    require(argc == 2, "usage: runtime_empty_bench replicate");

    int replicate = std::atoi(argv[1]);
    require(replicate >= 1 && replicate <= 6, "replicate");

    const Shape shape{1, 2048, 2048};

    CpuMap map{};
    check(parse_cpu_map("0,2,4,6,8,10,12,14", &map),
          "parse_cpu_map");

    const std::array<Config, 7> configs{{
        {ExecutorKind::kDirect, "direct", 1},
        {ExecutorKind::kSpawn,  "spawn",  2},
        {ExecutorKind::kSpawn,  "spawn",  4},
        {ExecutorKind::kSpawn,  "spawn",  8},
        {ExecutorKind::kPool,   "pool",   2},
        {ExecutorKind::kPool,   "pool",   4},
        {ExecutorKind::kPool,   "pool",   8}
    }};

    std::vector<Sample> samples;
    samples.reserve(105);

    for (std::size_t order = 0; order < configs.size(); ++order) {
        const auto& cfg =
            configs[(order + replicate - 1) % configs.size()];

        PartitionPlan plan{};

        check(make_plan(
            shape,
            cfg.p == 1 ? PartitionKind::kNone : PartitionKind::kN,
            cfg.p,
            &plan
        ), "make_plan");

        require(plan.active_p == cfg.p, "plan.active_p");

        CallerPlacement placement;
        check(placement.acquire(map, cfg.p), "placement.acquire");

        std::unique_ptr<Executor> executor;

        check(make_executor({
            cfg.kind,
            cfg.p,
            AffinityPolicy::kPinAndVerify
        }, &executor), "make_executor");

        check(executor->start(placement), "executor.start");

        const ComputeJob job = make_empty_job(&plan);

        for (int i = 0; i < 15; ++i) {
            ExecutionInfo info{};
            bool timed = i >= 5;
            std::int64_t elapsed = 0;
            Status status;

            if (timed) {
                const auto begin = bench::now_ns();

                status = executor->run(job, &info);

                elapsed = bench::now_ns() - begin;
            } else {
                status = executor->run(job, &info);
            }

            check(status, "executor.run");
            check(info.cleanup_status, "cleanup_status");

            require(info.requested_p == cfg.p, "requested_p");
            require(info.active_p == cfg.p, "active_p");
            require(!timed || elapsed > 0, "elapsed");

            const std::size_t expected_created =
                cfg.kind == ExecutorKind::kSpawn ? cfg.p - 1 : 0;

            require(info.threads_created == expected_created,
                    "threads_created");

            require(info.threads_joined == expected_created,
                    "threads_joined");

            require(placement.caller_observed_cpu() == map.cpu[0],
                    "caller affinity");

            const auto& report = executor->worker_affinity_report();

            require(report.workers == cfg.p - 1, "worker count");

            std::string cpus = std::to_string(map.cpu[0]);

            for (std::size_t r = 1; r < cfg.p; ++r) {
                require(report.worker_requested_cpu[r] == map.cpu[r],
                        "requested worker cpu");

                require(report.worker_observed_cpu[r] == map.cpu[r],
                        "observed worker cpu");

                cpus += ";" + std::to_string(report.worker_observed_cpu[r]);
            }

            samples.push_back({
                order, cfg.name, cfg.p,
                timed ? i - 5 : i,
                timed, elapsed,
                info.threads_created,
                info.threads_joined,
                info.generation,
                cpus
            });
        }

        check(executor->stop(), "executor.stop");
        check(placement.release(), "placement.release");
    }

    require(samples.size() == 105, "sample count");

    std::cout
        << "replicate,execution_order,executor,threads,"
        << "scope,sample_kind,sample_index,elapsed_ns,"
        << "threads_created,threads_joined,generation,"
        << "observed_cpus,status\n";

    for (const auto& s : samples) {
        std::cout
            << replicate << ',' << s.order << ','
            << s.executor << ',' << s.p << ','
            << "runtime_empty_v1,"
            << (s.timed ? "timed" : "warmup") << ','
            << s.index << ',';

        if (s.timed) {
            std::cout << s.elapsed;
        }

        std::cout
            << ',' << s.created
            << ',' << s.joined
            << ',' << s.generation
            << ',' << s.cpus
            << ",valid\n";
    }

    std::cerr << "RUNTIME_EMPTY_PASS\n";
    return 0;
}
