#!/usr/bin/env python3
"""Platform manifest capture skeleton (04 §5.3, DF-01..03). Owner: A (WP-0 Starter); C extends
it for WP-C1/C5. Stdlib only. Fields that cannot be read are null and listed in "unknowns";
nothing is guessed (no frequency, temperature or core map inference). The output is NOT a
frozen reference-platform manifest: "frozen" is always false here; the team freezes it.

Platform binding (M1-R1 F02). platform_id is an EXECUTION-ENVIRONMENT identity, deliberately
kept out of build_info.json / build_variant_id (those describe how a file was compiled; the same
binary can run on different machines):
    platform_id = "plat-" + sha256(canonical JSON of IDENTITY_FIELDS)[:12]
    IDENTITY_FIELDS = cpu_model, isa_flags (sse4_2/avx/avx2/fma/avx512f subset), sockets, cores
                      (per socket), threads_per_core, numa_nodes
It is recomputed (never trusted) by e0_gate.py when it binds the candidate's E0 execution
environment (--candidate-platform) and by formal_preflight.py, which requires
  frozen manifest platform_id == E0 report candidate.platform_id == platform_id of a fresh
  capture() on the machine that is about to run, and every CPU-map CPU in allowed_cpus.
Kernel, OS, allowed_cpus and Slurm fields are recorded but are not part of platform_id.
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import hashlib  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import platform  # noqa: E402
import subprocess  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import check_source_clean  # noqa: E402


def read(path):
    try:
        with open(path) as f:
            return f.read()
    except OSError:
        return None


def run(cmd):
    try:
        return subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              universal_newlines=True, timeout=30).stdout
    except (OSError, subprocess.SubprocessError):
        return None


IDENTITY_FIELDS = ("cpu_model", "isa_flags", "sockets", "cores", "threads_per_core", "numa_nodes")


def identity_fields(manifest):
    return {k: manifest.get(k) for k in IDENTITY_FIELDS}


def platform_id_of(manifest):
    """platform_id recomputed from a manifest's identity fields (never read from the manifest)."""
    ident = json.dumps(identity_fields(manifest), sort_keys=True, separators=(",", ":"))
    return "plat-" + hashlib.sha256(ident.encode()).hexdigest()[:12]


def parse_cpu_list(text):
    """'0-3,8,10-11' -> {0,1,2,3,8,10,11}; None on malformed input."""
    if not text:
        return None
    out = set()
    try:
        for part in text.split(","):
            part = part.strip()
            if "-" in part:
                lo, hi = part.split("-", 1)
                out.update(range(int(lo), int(hi) + 1))
            elif part:
                out.add(int(part))
    except ValueError:
        return None
    return out


def capture():
    """Returns the platform manifest of the current machine (not frozen, not written)."""
    unknowns = []
    cpuinfo = read("/proc/cpuinfo") or ""
    model, flags = None, []
    for line in cpuinfo.splitlines():
        if line.startswith("model name") and model is None:
            model = line.split(":", 1)[1].strip()
        if line.startswith("flags") and not flags:
            flags = line.split(":", 1)[1].split()
    if model is None:
        unknowns.append({"field": "cpu_model", "reason": "/proc/cpuinfo has no model name"})
    status = read("/proc/self/status") or ""
    allowed = {k: v.strip() for k, v in (l.split(":", 1) for l in status.splitlines() if ":" in l)
               if k in ("Cpus_allowed_list", "Mems_allowed_list")}
    lscpu = run(["lscpu", "-J"])
    topo = {"sockets": None, "cores": None, "threads_per_core": None, "numa_nodes": None}
    if lscpu:
        try:
            for e in json.loads(lscpu).get("lscpu", []):
                key = e.get("field", "").rstrip(":")
                if key == "Socket(s)":
                    topo["sockets"] = e.get("data")
                elif key == "Core(s) per socket":
                    topo["cores"] = e.get("data")
                elif key == "Thread(s) per core":
                    topo["threads_per_core"] = e.get("data")
                elif key == "NUMA node(s)":
                    topo["numa_nodes"] = e.get("data")
        except ValueError:
            unknowns.append({"field": "topology", "reason": "lscpu -J output not parseable"})
    else:
        unknowns.append({"field": "topology", "reason": "lscpu not available"})
    proc_version = read("/proc/version") or ""
    wsl = "microsoft" in proc_version.lower()
    isa = sorted(f for f in flags if f in ("sse4_2", "avx", "avx2", "fma", "avx512f"))
    manifest = {
        "schema_version": "platform_v1",
        "frozen": False,
        "platform_id": None,
        "cpu_model": model, "isa_flags": isa, **topo,
        "kernel": platform.release(), "os": (read("/etc/os-release") or "").split("\n")[0] or None,
        "wsl": wsl, "wsl_distro": os.environ.get("WSL_DISTRO_NAME") if wsl else "not_applicable",
        "slurm": {"job_id": os.environ.get("SLURM_JOB_ID", "not_applicable"),
                  "node": os.environ.get("SLURMD_NODENAME", "not_applicable")},
        "allowed_cpus": allowed.get("Cpus_allowed_list"), "allowed_mems": allowed.get("Mems_allowed_list"),
        "compiler": (run(["g++", "--version"]) or "").split("\n")[0] or None,
        "cmake": (run(["cmake", "--version"]) or "").split("\n")[0] or None,
        "python": platform.python_version(),
        "unknowns": unknowns + [{"field": "frequency_and_thermal", "reason": "not measured by design"}],
    }
    if wsl:
        manifest["unknowns"].append({"field": "host_core_binding",
                                     "reason": "WSL2: guest pinning does not fix host cores (R-04)"})
    manifest["platform_id"] = platform_id_of(manifest)
    return manifest


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", required=True, help="absolute path outside the checkout")
    a = ap.parse_args()
    root = os.path.dirname(os.path.dirname(os.path.realpath(__file__)))
    if not os.path.isabs(a.out) or check_source_clean.path_inside(a.out, root):
        print("REJECT --out must be absolute and outside the checkout")
        return 2
    manifest = capture()
    isa = manifest["isa_flags"]
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    with open(a.out, "x") as f:
        json.dump(manifest, f, indent=2, sort_keys=True)
        f.write("\n")
    print("wrote %s platform_id=%s isa=%s" % (a.out, manifest["platform_id"], ",".join(isa)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
