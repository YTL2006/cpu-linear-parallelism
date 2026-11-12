#!/usr/bin/env python3
"""Writes build/<preset>/build_info.json (build_info_v2, 07 §5; R1.1 N05; errata C2).
Owner: A (WP-0 Starter). Invoked by the CMake `build_info` target after cpulp_bench and every
test executable are linked; it never writes a file that is linked, so there is no build cycle.

Fields: source_rev / dirty / source_tree_sha256 (check_source_clean.py), build_variant_id
(bv- + first 16 hex of SHA-256 over canonical variant_inputs JSON), binaries (SHA-256 of every
file under <build>/bin, keyed by path relative to bin/), stub counts (check_stubs.py with the
candidate-scoped closure, errata C2), contracts (include/cpulp/version.hpp).
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import hashlib  # noqa: E402
import json  # noqa: E402
import os  # noqa: E402
import re  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import check_source_clean  # noqa: E402
import check_stubs  # noqa: E402


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def binaries(bin_dir):
    out = {}
    for dirpath, dirnames, filenames in os.walk(bin_dir):
        dirnames.sort()
        for n in sorted(filenames):
            p = os.path.join(dirpath, n)
            if os.path.isfile(p) and os.access(p, os.X_OK):
                out[os.path.relpath(p, bin_dir).replace(os.sep, "/")] = sha256_file(p)
    return out


def contracts(source_root):
    text = open(os.path.join(source_root, "include", "cpulp", "version.hpp")).read()
    vals = dict(re.findall(r'k(\w+)\[\]\s*=\s*"([^"]+)"', text))
    return {"api": vals.get("ApiContractVersion"), "fp32": vals.get("Fp32NumericalContract"),
            "w8a8": vals.get("W8A8NumericalContract"), "raw": vals.get("RawSchemaVersion"),
            "matrix": vals.get("MatrixVersion")}


# M1-R1 F06: what build_variant_id covers and what it does not. binary_sha256 stays the exact
# identity of a file; build_variant_id only groups builds made "the same way".
BUILD_VARIANT_ID_SCOPE = {
    "covers": ["compiler path, id, version and --version text", "CMake version, generator, preset, build type",
               "CPULP_* options", "CMAKE_CXX_FLAGS(_<TYPE>), project compile options and definitions",
               "project link options (sanitizers)", "CMAKE_EXE_LINKER_FLAGS(_<TYPE>), CMAKE_STATIC_LINKER_FLAGS(_<TYPE>)",
               "linker the driver invokes and its version line; CMAKE_LINKER, CMAKE_AR, CMAKE_RANLIB",
               "cpulp_bench target LINK_OPTIONS and LINK_LIBRARIES (whole-archive wrapping)"],
    "not_covered": ["contents/versions of system libraries linked or loaded at run time (libstdc++, libc, libpthread)",
                    "environment variables read by the compiler driver or linker (e.g. LIBRARY_PATH, COMPILER_PATH, GCC_EXEC_PREFIX)",
                    "per-source COMPILE_OPTIONS / target properties of libraries other than cpulp_bench",
                    "test executables' own target link properties"],
    "exact_identity": "binaries.<name> SHA-256 (binary_sha256)",
}


def build_variant_id(variant_inputs):
    canonical = json.dumps(variant_inputs, sort_keys=True, separators=(",", ":"))
    return "bv-" + hashlib.sha256(canonical.encode()).hexdigest()[:16]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--source-root", required=True)
    ap.add_argument("--build-dir", required=True)
    ap.add_argument("--variant-inputs", required=True)
    ap.add_argument("--candidate-sources", required=True)
    ap.add_argument("--variant-link-target", default=None,
                    help="generated LINK_OPTIONS / LINK_LIBRARIES of cpulp_bench (M1-R1 F06)")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()

    with open(a.variant_inputs) as f:
        vi = json.load(f)
    if a.variant_link_target:
        with open(a.variant_link_target) as f:
            target = dict(l.rstrip("\n").split("=", 1) for l in f if "=" in l)
        vi.setdefault("link", {})["cpulp_bench_target"] = target
    st = check_source_clean.source_state(a.source_root)
    stubs = check_stubs.scan(a.source_root, build_dir=a.build_dir)
    info = {
        "schema_version": "build_info_v2",
        "source_rev": st["source_rev"],
        "git": st["git"],
        "dirty": st["dirty"],
        "source_tree_sha256": st["source_tree_sha256"],
        "source_tree_files": st["files"],
        "ignored_in_source": st["ignored_in_source"],
        "build_variant_id": build_variant_id(vi),
        "preset": vi["cmake"]["preset"],
        "fault_injection": bool(vi["options"]["CPULP_FAULT_INJECTION"]),
        "trace": bool(vi["options"]["CPULP_ENABLE_TRACE"]),
        "variant_inputs": vi,
        "binaries": binaries(os.path.join(a.build_dir, "bin")),
        "stub_count": stubs["stub_count"],
        "source_stub_count": stubs["source_stub_count"],
        "binary_stub_markers": stubs["binary_stub_markers"],
        "stub_scope": "candidate link closure of cpulp_bench (errata C2): " + a.candidate_sources,
        "build_variant_id_scope": BUILD_VARIANT_ID_SCOPE,
        "contracts": contracts(a.source_root),
    }
    tmp = a.out + ".tmp"
    with open(tmp, "w") as f:
        json.dump(info, f, indent=2, sort_keys=True)
        f.write("\n")
    os.replace(tmp, a.out)
    print("build_info: %s %s source_tree_sha256=%s stub_count=%d (source %d, binary %d) binaries=%d" % (
        info["preset"], info["build_variant_id"], info["source_tree_sha256"][:16], info["stub_count"],
        info["source_stub_count"], info["binary_stub_markers"], len(info["binaries"])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
