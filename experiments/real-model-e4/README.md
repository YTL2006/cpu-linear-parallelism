# E4: Real-model linear-operator case study

Supplementary diagnostic, separate from the primary formal campaign. Model: `meta-llama/Llama-3.2-1B-Instruct`, snapshot `9213176726f574b556790deb65791e0c5aa438b6`, layer index 8, CPU FP32 forward, one fixed 128-token prompt. Q/up/down projection weights and last M rows of the same prefill (M=1,8,128) are extracted. The archived tensor manifest records exact prompt/token IDs, tensor hashes/statistics, and Torch 2.11.0+cu128 / Transformers 5.9.0. Model files and extracted tensors are deliberately not tracked.

Real and synthetic tensors are fixed over three timing repeats. Same candidate set: Direct 1T, Pool 4T/8T (N partition at M=1, M partition otherwise), FP32 and W8A8 operator scope. Six configurations per block, 54 blocks (27 real + 27 synthetic), 3,240 timed calls, 648 pre/post validation checks. `run_order.csv` reconstructs block order from the recorded full-run log; the C++ driver uses the same deterministic shuffled/rotated config order for real/synthetic counterparts.

Original benchmark code is unchanged under `scripts/`; the result snapshot also retains the executed C++ source. `build-sha256.txt` records original binary/library hashes. The exact historical shell command is not fully retained; the recipe below reconstructs the build with the observed compiler flags and recorded libraries. It must not be presented as a proof of byte-identical rebuilds. Reproduction of timing requires the original hardware/settings or a clearly labeled new platform. E4 is not authorized as formal data and does not have formal placement sidecars.

## Reproduce (optional; not needed for plot regeneration)

Use the original clean measured checkout with the existing release-avx2 libraries, or a separate verified rebuild. Use an external experiment directory; do not overwrite the archived data. The model is gated; access and the specified cached revision are prerequisites. Use an environment with the recorded torch/transformers versions and compatible NumPy and huggingface_hub. The original extraction script resolves a local cached snapshot without a revision argument: ensure it resolves to the specified revision before running; afterward verify all 12 tensor hashes against the archived tensor manifest. If any mismatch occurs, stop and label new evidence separately.

```bash
# Run from data-release repo root. Example using the original frozen checkout.
set -euo pipefail
ROOT="$PWD"
REPO="$HOME/pp-final/github/cpu-linear-parallelism"
B="$REPO/build/release-avx2"
W=$(mktemp -d "$HOME/cpulp-e4-repro.XXXXXX")
mkdir -p "$W/scripts" "$W/results"
cp "$ROOT/experiments/real-model-e4/scripts/"* "$W/scripts/"
# In the model environment (not plotting-only .venv):
python3 -B - <<'PY'
from pathlib import Path
from huggingface_hub import snapshot_download
p = Path(snapshot_download("meta-llama/Llama-3.2-1B-Instruct", local_files_only=True))
assert p.name == "9213176726f574b556790deb65791e0c5aa438b6", p
PY
python3 -B "$W/scripts/extract_tensors.py"
python3 -B - "$ROOT/results/real-model-e4/full-20261205-124310/tensor-manifest.json" "$W/tensors/manifest.json" <<'PY'
import hashlib, json, pathlib, sys
old, new = [json.loads(pathlib.Path(p).read_text()) for p in sys.argv[1:]]
assert old['snapshot_revision'] == new['snapshot_revision']
assert old['input_ids'] == new['input_ids']
for name, meta in old['tensors'].items():
    p = pathlib.Path(sys.argv[2]).parent / meta['file']
    assert hashlib.sha256(p.read_bytes()).hexdigest() == meta['sha256'], name
print('TENSOR HASHES PASS')
PY
# Verify the frozen source and recorded library hashes before linking.
test "$(git -C "$REPO" rev-parse HEAD)" = c68792bcd8c6c37caddea50e208d8078f4a7b6cd
test -z "$(git -C "$REPO" status --porcelain)"
python3 -B - "$B" "$ROOT/results/real-model-e4/full-20261205-124310/build-sha256.txt" <<'PY'
import hashlib, pathlib, sys
b, hashes = map(pathlib.Path, sys.argv[1:])
for line in hashes.read_text().splitlines():
    h, p = line.split(maxsplit=1)
    if '/build/release-avx2/' not in p:
        continue
    path = b / p.split('/build/release-avx2/', 1)[1]
    assert hashlib.sha256(path.read_bytes()).hexdigest() == h, path
print('FROZEN BUILD HASHES PASS')
PY
# Reconstructed compile recipe, not an assertion of original binary identity.
g++ -std=c++17 -O3 -DNDEBUG -D_GNU_SOURCE -mavx2 \
    -ffp-contract=off -fno-fast-math -fno-associative-math \
    -fno-reciprocal-math -fno-unsafe-math-optimizations \
    -I"$REPO/include" -I"$REPO/src" "$W/scripts/e4_bench.cpp" \
    -Wl,--start-group \
    "$B/src/core/libcpulp_core.a" "$B/src/kernels/libcpulp_kernels.a" \
    "$B/src/quant/libcpulp_quant.a" "$B/src/runtime/libcpulp_runtime.a" \
    "$B/src/operator/libcpulp_operator.a" "$B/src/bench/libcpulp_bench_lib.a" \
    "$B/tests/reference/libcpulp_test_reference.a" -Wl,--end-group -pthread -o "$W/e4_bench"
export E4_SOURCE_REV=$(git -C "$REPO" rev-parse HEAD)
export E4_BINARY_SHA256=$(sha256sum "$W/e4_bench" | cut -d' ' -f1)
# Re-run archived block order. Each process validates its six configurations.
set -o pipefail
tail -n +2 "$ROOT/experiments/real-model-e4/run_order.csv" | tr -d '\r' | \
while IFS=, read -r order round dataset family m; do
    echo "[$order/54] r$round $dataset $family M=$m"
    prefix="$W/results/r$round-$dataset-$family-m$m"
    "$W/e4_bench" "$dataset" "$family" "$m" "$round" "$W/tensors" \
      "$REPO/configs/generated/main_matrix_v1.tsv" "$prefix" > "$prefix.log" 2>&1 || exit 1
done
```

## Interpretation limits

The three repeats are not three independent tensor samples; do not compute a numerical-error confidence interval from them. E4 errors compare the W8A8 reference to original-input FP64 reference, with actual W8A8 validation checksums matching the quantized reference. This is layer-level approximation error, not end-to-end LLM accuracy, decode latency, or model-level quality. E4 results are descriptive and do not enter formal intervals. The fixed prompt, model, layer, shapes and limited strategy set constrain generalization.
