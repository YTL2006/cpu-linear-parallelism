import os
import json
import hashlib
from pathlib import Path

import torch
import numpy as np
import transformers
from huggingface_hub import snapshot_download
from transformers import AutoModel, AutoTokenizer

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "tensors"

MODEL_ID = "meta-llama/Llama-3.2-1B-Instruct"
LAYER_ID = 8
CONTEXT = 128
M_VALUES = (1, 8, 128)

torch.set_num_threads(8)
torch.set_num_interop_threads(1)
torch.manual_seed(42)

OUT.mkdir(parents=True, exist_ok=True)

def sha256(path):
    h = hashlib.sha256()

    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)

    return h.hexdigest()

def save_tensor(name, tensor):
    arr = (
        tensor.detach()
        .cpu()
        .to(torch.float32)
        .contiguous()
        .numpy()
        .astype("<f4", copy=False)
    )

    assert np.isfinite(arr).all(), name

    path = OUT / f"{name}.f32"
    arr.tofile(path)

    rms = float(np.sqrt(np.mean(arr.astype(np.float64)**2)))
    max_abs = float(np.max(np.abs(arr)))

    meta = {
        "file": path.name,
        "shape": list(arr.shape),
        "dtype": "float32",
        "byte_order": "little",
        "layout": "row_major",
        "bytes": path.stat().st_size,
        "sha256": sha256(path),
        "min": float(arr.min()),
        "max": float(arr.max()),
        "mean": float(arr.mean()),
        "std": float(arr.std()),
        "rms": rms,
        "max_abs": max_abs,
        "max_abs_over_rms": max_abs / rms if rms else None,
    }

    print(
        f"{name:12s} "
        f"shape={str(arr.shape):17s} "
        f"std={meta['std']:.6f} "
        f"max_abs={max_abs:.6f}"
    )

    return meta

print("Resolving local model snapshot...", flush=True)

snapshot = snapshot_download(
    MODEL_ID,
    local_files_only=True,
)

print("Snapshot:", snapshot, flush=True)

tokenizer = AutoTokenizer.from_pretrained(
    snapshot,
    local_files_only=True,
)

print("Loading model on CPU...", flush=True)

model = AutoModel.from_pretrained(
    snapshot,
    torch_dtype=torch.float32,
    local_files_only=True,
)

model.eval()

cfg = model.config

assert cfg.hidden_size == 2048
assert cfg.intermediate_size == 8192
assert cfg.num_hidden_layers == 16

# Fixed natural-language input.
# No repeated artificial token IDs.
text = """
Parallel computing allows a large computational problem
to be divided into smaller tasks that can execute
concurrently. Modern processors contain multiple cores
and sophisticated memory hierarchies. However, adding
more worker threads does not always improve performance.
The benefit of parallel execution depends on the amount
of computation, memory access patterns, synchronization
costs, and the distribution of work among processing
units. In machine learning inference, linear operators
often account for a substantial portion of the total
computation. Quantization can reduce memory usage and
change the arithmetic operations required to execute
these operators. Nevertheless, the additional cost of
preparing quantized weights and activations must also
be considered. A careful experiment should distinguish
one-time initialization costs from recurring execution
costs and should evaluate multiple workload shapes under
a consistent measurement environment. Repeated
measurements help identify whether an observed
performance improvement is robust or merely the result
of temporary changes in system behavior.
""".strip()

inputs = tokenizer(
    text,
    return_tensors="pt",
    truncation=True,
    max_length=CONTEXT,
)

assert inputs["input_ids"].shape == (1, CONTEXT)

layer = model.layers[LAYER_ID]

modules = {
    "q": layer.self_attn.q_proj,
    "up": layer.mlp.up_proj,
    "down": layer.mlp.down_proj,
}

expected_shapes = {
    "q": (2048, 2048),
    "up": (2048, 8192),
    "down": (8192, 2048),
}

captured = {}
handles = []

def make_hook(name):
    def hook(module, args):
        x = args[0].detach().cpu().float()

        x = x.reshape(-1, x.shape[-1])
        captured[name] = x.contiguous().clone()

    return hook

for name, module in modules.items():
    handles.append(
        module.register_forward_pre_hook(
            make_hook(name)
        )
    )

print("Running forward pass...", flush=True)

with torch.inference_mode():
    model(
        **inputs,
        use_cache=False,
        return_dict=True,
    )

for handle in handles:
    handle.remove()

assert set(captured) == set(modules)

manifest = {
    "model_id": MODEL_ID,
    "snapshot_revision": Path(snapshot).name,
    "layer_index": LAYER_ID,
    "forward_dtype": "float32",
    "device": "cpu",
    "context_length": CONTEXT,
    "m_values": list(M_VALUES),
    "activation_selection": "last_m_rows_of_same_prefill",
    "torch_version": torch.__version__,
    "transformers_version": transformers.__version__,
    "prompt": text,
    "input_ids": inputs["input_ids"][0].tolist(),
    "tensors": {},
}

for name, module in modules.items():
    k, n = expected_shapes[name]

    # PyTorch: [N, K]
    # cpulp:   [K, N]
    w = module.weight.detach().cpu().float().T.contiguous()

    x = captured[name]

    assert tuple(w.shape) == (k, n)
    assert tuple(x.shape) == (CONTEXT, k)

    key = f"{name}_W"

    manifest["tensors"][key] = save_tensor(key, w)

    for m in M_VALUES:
        key = f"{name}_X_m{m}"

        xm = x[-m:].contiguous()

        manifest["tensors"][key] = save_tensor(key, xm)

path = OUT / "manifest.json"

path.write_text(
    json.dumps(manifest, indent=2),
    encoding="utf-8",
)

print()
print("Tensor extraction complete")
print("Manifest:", path)
print("Tensor count:", len(manifest["tensors"]))

