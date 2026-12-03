"""Synthetic raw_v1 rows for analysis tests (B_SPEC §4.5: label `synthetic_fixture`).

Every row is marked with campaign_id = "synthetic_fixture" so it can never be mistaken for a
measurement. RQ1 / RQ2 / RQ3 tests can reuse make_row / timed_rows / write_csv.
"""

from __future__ import annotations

import csv
from typing import Iterable, Mapping, Sequence

from analysis.common.raw import _load_validator

SYNTHETIC_LABEL = "synthetic_fixture"


def columns() -> list[str]:
    """The raw_v1 header, taken from scripts/validate_raw.py (single source)."""
    return list(_load_validator().COLUMNS)


_BASE = {
    "schema_version": "raw_v1",
    "mode": "pilot",
    "campaign_id": SYNTHETIC_LABEL,
    "replicate_id": "r1",
    "process_block_id": "q-m8",
    "session_id": f"{SYNTHETIC_LABEL}-r1-q-m8",
    "day_id": "d1",
    "time_window_id": "",
    "source_rev": "0" * 40,
    "build_variant_id": "bv-synthetic",
    "binary_sha256": "f" * 64,
    "e0_group_id": "",
    "manifest_id": f"{SYNTHETIC_LABEL}-r1-q-m8",
    "matrix_version": "matrix_v1",
    "config_id": "q-m8-fp32-pool-n-p4-op",
    "experiments": "E1",
    "family": "q",
    "m": "8",
    "k": "2048",
    "n": "2048",
    "ldx": "2048",
    "ldw": "2048",
    "ldy": "2048",
    "dtype": "fp32",
    "numerical_contract": "fp32_ikj_v1",
    "kernel_id": "fp32_ikj_unpacked_v1",
    "executor": "pool",
    "wait_policy": "blocking_condvar_v1",
    "sync_impl_id": "synthetic",
    "partition": "n",
    "requested_p": "4",
    "active_p": "4",
    "capacity": "4",
    "cpu_map_id": "cpumap-synthetic",
    "scope": "operator_preallocated_v1",
    "execution_order": "0",
    "sample_kind": "timed",
    "component": "",
    "sample_index": "0",
    "sequence_id": "",
    "sequence_r": "0",
    "elapsed_ns": "1000",
    "threads_created": "0",
    "threads_joined": "0",
    "generation": "0",
    "input_seed": "1",
    "x_hash": "",
    "w_hash": "",
    "wq_hash": "",
    "scale_x": "",
    "scale_w": "",
    "checksum": "",
    "correctness": "not_checked",
    "status": "valid",
    "error_code": "ok",
    "error_site": "",
    "sys_errno": "0",
}


def config_fields(config_id: str) -> dict[str, str]:
    """Treatment columns parsed from a main-matrix config_id such as q-m8-fp32-pool-n-p4-op."""
    family, m, dtype, executor, partition, p, scope = config_id.split("-")
    k, n = {"q": ("2048", "2048"), "up": ("2048", "8192"), "down": ("8192", "2048")}[family]
    return {
        "config_id": config_id,
        "family": family,
        "m": m[1:],
        "k": k,
        "n": n,
        "ldx": k,
        "ldw": n,
        "ldy": n,
        "dtype": dtype,
        "executor": executor,
        "partition": partition,
        "requested_p": p[1:],
        "active_p": p[1:],
        "capacity": p[1:],
        "wait_policy": {"direct": "none", "spawn": "spawn_start_barrier_v1+join",
                        "pool": "blocking_condvar_v1"}[executor],
        "scope": {"op": "operator_preallocated_v1", "cp": "compute_prequantized_v1"}[scope],
        "process_block_id": f"{family}-{m}",
    }


def make_row(**overrides: str) -> dict[str, str]:
    """One valid synthetic row; any column can be overridden (values are strings)."""
    row = dict(_BASE)
    for key, value in overrides.items():
        if key not in row:
            raise KeyError(f"unknown raw_v1 column {key!r}")
        row[key] = str(value)
    return row


def timed_rows(
    config_id: str,
    elapsed_ns: Sequence[int],
    replicate_id: str = "r1",
    day_id: str = "d1",
    **overrides: str,
) -> list[dict[str, str]]:
    """Timed rows of one config in one session; session_id follows §5.2's naming."""
    fields = config_fields(config_id)
    block = fields["process_block_id"]
    session_id = f"{SYNTHETIC_LABEL}-{replicate_id}-{block}"
    rows = []
    for i, ns in enumerate(elapsed_ns):
        values = dict(fields, replicate_id=replicate_id, day_id=day_id, session_id=session_id,
                      manifest_id=session_id, sample_index=str(i), elapsed_ns=str(ns))
        values.update(overrides)
        rows.append(make_row(**values))
    return rows


def write_csv(path: str, rows: Iterable[Mapping[str, str]]) -> None:
    cols = columns()
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        for r in rows:
            w.writerow(r)
