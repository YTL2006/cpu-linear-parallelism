# cpu-linear-parallelism

When Does CPU Parallelism Pay? A Controlled Study of FP32 and W8A8 Linear Operators.
C++17 + Pthreads library `cpulp`, a benchmark runner `cpulp_bench`, and stdlib-only Python
orchestration. Contracts live in `docs/contracts/`; this README only lists commands.

**Status: Starter Development Baseline**

This repository provides the executable starter framework for our NYCU Parallel Programming Final Project.

**Current progress:**

- **Infrastructure:** Shared APIs, CMake/CTest, benchmark orchestration, experiment configurations, and E0 test infrastructure are available.
- **Core implementations:** FP32 GEMM, W8A8 quantization, INT8 GEMM, linear operators, and Pthreads executors are not yet implemented.
- **Testing:** Starter infrastructure tests pass. Unimplemented functionality is explicitly marked as `NOT_RUN`.
- **Formal benchmarks:** Not ready. Genuine E0 correctness has not passed, and formal performance measurements have not been performed.

The project is now ready for parallel implementation by the three team members. Shared API, numerical, and benchmark contracts are documented in `docs/contracts/`.

**Important:** Passing the Starter infrastructure tests does not imply that the complete operator or runtime implementations have been verified.

## Required tools

| Tool | Version used for M1 verification | Declared minimum |
|---|---|---|
| Linux (x86-64) | WSL2 Ubuntu 22.04, kernel 6.6.87.2 | Linux with glibc + Pthreads |
| GCC (`g++`) | 11.4.0 | GCC ≥ 11 (other compilers: unverified) |
| CMake / CTest | 4.1.2 | 3.21 (presets v3; **not tested on 3.21**) |
| Build tool | GNU Make 4.3 (presets use "Unix Makefiles") | — |
| Python | 3.10.12, standard library only for `scripts/` | 3.8 (**not tested on 3.8**) |

No third-party C++ or Python package is used. `analysis/` dependencies need team approval (D-19).

## Quickstart (development)

Outputs that are not build products go to an **artifacts root outside this checkout**
(errata C1). Set it once; configure refuses a path inside the checkout.

    export CPULP_ARTIFACTS_ROOT=$HOME/cpulp-artifacts
    cmake --preset dev-debug
    cmake --build --preset dev-debug -j
    ctest --preset dev-debug                      # one CTest test per E0 ID (+ 15 SUPPORT-* infra tests)
    python3 -B scripts/expand_matrix.py --check   # expects 164 main + 18 E2a
    python3 -B scripts/e0_gate.py --check-registry

At the skeleton stage only Starter cases pass; every other case is *Not Run* (exit 77), which is
never counted as a pass. Each test run writes `$CPULP_ARTIFACTS_ROOT/e0-cases/<preset>/<ID>.<preset>.json`.

## Correctness gate (E0)

    for p in dev-debug dev-asan dev-tsan trace release-portable; do
      cmake --preset $p && cmake --build --preset $p -j && ctest --preset $p
    done
    # On the reference platform, after capture_platform.py confirms AVX2:
    cmake --preset release-avx2 && cmake --build --preset release-avx2 -j && ctest --preset release-avx2
    python3 -B scripts/e0_gate.py --builds build/dev-debug build/dev-asan build/dev-tsan \
        build/trace build/release-portable build/release-avx2 \
        --candidate build/release-avx2/bin/cpulp_bench --artifacts-root "$CPULP_ARTIFACTS_ROOT" \
        --candidate-platform "$CPULP_ARTIFACTS_ROOT/platform/$(hostname).json"
    # report: $CPULP_ARTIFACTS_ROOT/e0/<e0_group_id>/e0_report.json (+ cases/ and their SHA-256)

Platform binding (M1-R1 F02): `platform_id` is an execution-environment identity computed by
`scripts/capture_platform.py` (CPU model, ISA subset, sockets, cores, threads per core, NUMA
nodes); it is not part of `build_info.json`. Run `e0_gate.py` on the machine where the candidate's
E0 cases ran and pass that machine's capture with `--candidate-platform`; the gate recomputes the
id from the file and from a fresh capture and fails if they differ. The gate also re-hashes every
executable listed in each `build_info.json` (M1-R1 F05).

`dev-tsan` tests run under `setarch <arch> -R` automatically (08 R-05: on WSL2 kernel 6.6 the
GCC 11 TSan runtime otherwise aborts with "unexpected memory mapping"; no system setting is changed).

If the reference platform has no AVX2, use `release-portable` as the candidate and drop
`release-avx2`. The gate needs a clean Git checkout; outside Git it always reports FAIL.

## Runner and campaigns

    python3 -B scripts/capture_platform.py --out "$CPULP_ARTIFACTS_ROOT/platform/$(hostname).json"
    python3 -B scripts/run_campaign.py --mode pilot --artifacts-root "$CPULP_ARTIFACTS_ROOT" \
        --campaign-id pilot-001 --build-dir build/release-portable --blocks q-m8 --cpu-map 0,1,2,3

Formal authorization (M1-R2 L1; proposed errata R2-E1..E4 in `docs/decisions/M1_CONTRACT_ERRATA.md`):
`scripts/run_campaign.py --mode formal` is the only formal entry. Per invocation it runs
`scripts/formal_preflight.py` once: clean Git tree, `source_tree_sha256` equal to the candidate,
the complete E0 evidence group (report at `<artifacts-root>/e0/<e0_group_id>/e0_report.json`, every
required (ID, variant) PASS with a copied case record whose SHA-256 the report lists), candidate
SHA-256 == the binary, stub_count 0, main / E2a plan hashes listed as `FROZEN-SHA256` lines in
`docs/decisions/CHANGELOG.md`, an order equal to `make_order.py` output for `--order-seed`, a frozen
platform manifest equal to this machine and to the E0 candidate platform, and ≥ 8 CPUs in the map.
A different `source_rev` with the same `source_tree_sha256` (e.g. a docs-only commit) is noted, not
rejected. On PASS it writes `<campaign>/authorizations/<id>.json`, copies the order to
`<campaign>/order.tsv`, and passes `--formal-authorization <id>` to each session; before each
session it only re-checks bench / plan / order hashes and `git status`. `cpulp_bench` starts no
subprocess and refuses `--mode formal` without that id. `scripts/import_results.py` imports formal
sessions only with a matching PASS authorization and only if every indexed session is complete
(raw CSV + manifest pair, exit 0, `validate_raw.py` clean); a formal import therefore shows only that
the artifacts are internally valid — the number of sessions per replicate / block and the coverage
across days are checked by the analysis pipeline, not by the importer. Pilot / diagnostic imports
keep partial and not_run sessions. A docs-only commit does not invalidate E0, but campaign identity
includes `source_rev`: if `build_info.json` is regenerated after such a commit, resuming an existing
campaign is refused and a new campaign id is needed. Pilot / diagnostic may omit `--order` (default
plan order, marked in the manifest). Check an order with `python3 -B scripts/make_order.py --check FILE`.

Execution order (M1-R1 F04): one order entry = one call. `make_order.py` lists each E2a cell 3
times, so one E2a replicate is 18 × 3 = 54 `run_sequence_cell` calls with `sequence_index` 0, 1, 2
per cell; the runner never repeats a cell itself. `cpulp_bench ... --dry-run-plan` prints the call
list without writing anything. A campaign directory keeps one identity (binary, source, both plan
hashes, order, platform, seed, E0 group, CPU map); `run_campaign.py` refuses to append sessions
with a different identity (M1-R1 F03).

All outputs stay under the artifacts root; `scripts/import_results.py` copies a finished campaign
into `results/` for the lead to commit. See `docs/contracts/BENCHMARK.md` and
`docs/process/BUILD_AND_WORKFLOW.md`.

Without presets (older CMake):
`cmake -S . -B build/x -DCMAKE_BUILD_TYPE=Release -DCPULP_ISA=avx2 -DCPULP_PRESET_NAME=release-avx2`.

## Other checks

    python3 -B scripts/check_stubs.py --build-dir build/release-portable --list   # candidate-scoped (errata C2)
    python3 -B scripts/check_source_clean.py                                    # clean tree + source_tree_sha256
    python3 -B scripts/check_ownership.py --wp WP-B1 --range origin/main..HEAD   # member deliveries
    python3 -B scripts/validate_raw.py <raw.csv>

## File ownership (compact; SSOT: `docs/OWNERSHIP.tsv`)

| Area | Owner | WP |
|---|---|---|
| Build (`CMakeLists.txt`, `CMakePresets.json`, `cmake/`), `include/cpulp/*` declarations, `src/core/status.cpp`, `src/bench/*` (except `sequence.*`), `tests/support/`, `tests/fixtures/`, `tests/e0_registry.tsv`, `configs/`, `scripts/`, `docs/` | A (lead, Starter) | WP-0 |
| `src/core/matrix.cpp`, `partition.cpp`, `src/kernels/fp32_region.cpp`, `tests/reference/{int64_gemm,quant_reference,fp32_tolerance}.*` | B | B1, B2, B3, B4 |
| `src/quant/`, `src/kernels/i8_region.cpp`, `src/operator/`, `tests/reference/fp64_gemm.*` | A | A1, A2, A3, A4 |
| `src/runtime/*`, `src/bench/sequence.*`, `tests/stress/` | C | C1, C2a, C2b, C3, C4, C5 |
| Tests per module: `tests/unit/<module>_test.cpp`, `tests/integration/<area>_test.cpp` | module owner | see TSV |

Members change only their own files; public headers change only through a CCR
(`docs/process/BUILD_AND_WORKFLOW.md` §9.4). Only the lead commits and pushes.
