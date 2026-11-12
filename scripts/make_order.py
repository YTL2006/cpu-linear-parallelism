#!/usr/bin/env python3
"""Block-balanced execution order (04 §3.5, D-30). Owner: A (WP-0 Starter). Stdlib only.

For every process block, a base permutation is drawn with a fixed seed (SplitMix64 +
Fisher-Yates, independent of Python's `random` implementation). Replicate r (r = 0..5) uses the
base permutation rotated left by floor(r*n/6 + 0.5) positions (n = items in the block).
Main-matrix replicates are r1..r6; the E2a block lists 18 cells x 3 sequences and uses b1..b6.
Output columns: replicate, block, position, config_id. This is a pre-generated, published
block-balanced order; it does not claim full balance (04 §3.5).

Single expansion layer (M1-R1 F04): this file is the only place where an E2a cell is repeated
(`timed` = 3 entries per cell per block). cpulp_bench makes exactly one run_sequence_cell() call
per entry, with sequence_index = k-th occurrence of the cell in position order.

  make_order.py --check ORDER.tsv [--main-tsv ..] [--e2a-tsv ..]
      validate_order(): header, 4 fields, integer positions, no duplicate (replicate, block,
      position); every expected (replicate, block) slice present with positions 0..n-1 and the
      complete multiset (1 entry per main-matrix row, `timed` entries per E2a cell); no unknown
      or cross-block config IDs and no extra slices. formal_preflight.py calls the same function.
"""
import sys

sys.dont_write_bytecode = True

import argparse  # noqa: E402
import collections  # noqa: E402
import csv  # noqa: E402
import os  # noqa: E402

MASK = (1 << 64) - 1


def splitmix64(state):
    state = (state + 0x9E3779B97F4A7C15) & MASK
    z = state
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & MASK
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & MASK
    return state, z ^ (z >> 31)


def fnv1a64(text):
    h = 0xCBF29CE484222325
    for b in text.encode():
        h = ((h ^ b) * 0x100000001B3) & MASK
    return h


def permutation(items, seed, block):
    state = (seed ^ fnv1a64(block)) & MASK
    out = list(items)
    for i in range(len(out) - 1, 0, -1):
        state, r = splitmix64(state)
        j = r % (i + 1)
        out[i], out[j] = out[j], out[i]
    return out


def read_blocks(path):
    blocks = collections.OrderedDict()
    with open(path, newline="") as f:
        for row in csv.DictReader(f, delimiter="\t"):
            blocks.setdefault(row["process_block"], []).append(row)
    return blocks


def build_order(main_tsv, e2a_tsv, seed, replicates=6):
    lines = []
    for block, rows in read_blocks(main_tsv).items():
        base = permutation(sorted(r["config_id"] for r in rows), seed, block)
        n = len(base)
        for r in range(replicates):
            shift = int(r * n / replicates + 0.5) % n
            rotated = base[shift:] + base[:shift]
            lines += [("r%d" % (r + 1), block, i, cid) for i, cid in enumerate(rotated)]
    if e2a_tsv:
        for block, rows in read_blocks(e2a_tsv).items():
            items = []
            for row in sorted(rows, key=lambda x: x["config_id"]):
                items += [row["config_id"]] * int(row["timed"])
            base = permutation(items, seed, block)
            n = len(base)
            for r in range(replicates):
                shift = int(r * n / replicates + 0.5) % n
                rotated = base[shift:] + base[:shift]
                lines += [("b%d" % (r + 1), block, i, cid) for i, cid in enumerate(rotated)]
    return lines


def render_order(main_tsv, e2a_tsv, seed):
    """The exact order-file text make_order.py writes for `seed` (used to verify a campaign order)."""
    out = ["replicate\tblock\tposition\tconfig_id\n"]
    for rep, block, pos, cid in build_order(main_tsv, e2a_tsv, seed):
        out.append("%s\t%s\t%d\t%s\n" % (rep, block, pos, cid))
    return "".join(out)


def expected_slices(main_tsv, e2a_tsv, replicates=6):
    """{(replicate, block): Counter(config_id -> entries)} and {config_id: block}."""
    want, owner = {}, {}
    for tsv, prefix, seq in ((main_tsv, "r", False), (e2a_tsv, "b", True)):
        if not tsv:
            continue
        for block, rows in read_blocks(tsv).items():
            items = collections.Counter()
            for row in rows:
                owner[row["config_id"]] = block
                items[row["config_id"]] += int(row["timed"]) if seq else 1
            for r in range(replicates):
                want[("%s%d" % (prefix, r + 1), block)] = items
    return want, owner


def validate_order(order_text, main_tsv, e2a_tsv, replicates=6):
    """Returns a list of problems (empty = valid)."""
    errors = []
    lines = order_text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    if not lines or lines[0] != "replicate\tblock\tposition\tconfig_id":
        return ["order: unexpected header"]
    want, owner = expected_slices(main_tsv, e2a_tsv, replicates)
    got, seen = {}, set()
    for n, line in enumerate(lines[1:], 2):
        f = line.split("\t")
        if len(f) != 4:
            errors.append("order line %d: expected 4 fields" % n)
            continue
        rep, block, pos, cid = f
        if not pos.isdigit():
            errors.append("order line %d: bad position %r" % (n, pos))
            continue
        key = (rep, block, int(pos))
        if key in seen:
            errors.append("order line %d: duplicate position %s for (%s, %s)" % (n, pos, rep, block))
            continue
        seen.add(key)
        if cid not in owner:
            errors.append("order line %d: config_id %s is not in the plan" % (n, cid))
            continue
        if owner[cid] != block:
            errors.append("order line %d: config_id %s belongs to block %s, not %s" % (n, cid, owner[cid], block))
            continue
        got.setdefault((rep, block), []).append((int(pos), cid))
    for key in sorted(set(got) - set(want)):
        errors.append("order slice %s is not expected (unknown replicate or block)" % (key,))
    for key in sorted(want):
        entries = sorted(got.get(key, []))
        if not entries:
            errors.append("order slice %s is missing" % (key,))
            continue
        if [p for p, _ in entries] != list(range(len(entries))):
            errors.append("order slice %s: positions are not exactly 0..%d" % (key, len(entries) - 1))
        counts = collections.Counter(c for _, c in entries)
        if counts != want[key]:
            diff = sorted(set(counts) | set(want[key]))
            bad = ["%s %d/%d" % (c, counts.get(c, 0), want[key].get(c, 0)) for c in diff
                   if counts.get(c, 0) != want[key].get(c, 0)]
            errors.append("order slice %s: multiset differs (got/expected): %s" % (key, ", ".join(bad[:5])))
    return errors


def main():
    root = os.path.dirname(os.path.dirname(os.path.realpath(__file__)))
    if len(sys.argv) > 1 and sys.argv[1] == "--check":
        cp = argparse.ArgumentParser(description="validate an order file")
        cp.add_argument("--check", required=True, metavar="ORDER_TSV")
        cp.add_argument("--main-tsv", default=os.path.join(root, "configs", "generated", "main_matrix_v1.tsv"))
        cp.add_argument("--e2a-tsv", default=os.path.join(root, "configs", "generated", "e2a_cells_v1.tsv"))
        c = cp.parse_args()
        with open(c.check, newline="") as f:
            errs = validate_order(f.read(), c.main_tsv, c.e2a_tsv)
        for e in errs:
            print("ERROR %s" % e)
        print("RESULT: %s" % ("OK" if not errs else "FAIL"))
        return 0 if not errs else 1
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--campaign", required=True)
    ap.add_argument("--seed", required=True, type=int)

    ap.add_argument("--main-tsv", default=os.path.join(root, "configs", "generated", "main_matrix_v1.tsv"))
    ap.add_argument("--e2a-tsv", default=os.path.join(root, "configs", "generated", "e2a_cells_v1.tsv"))
    ap.add_argument("--out", default=None, help="default: configs/generated/order_<campaign>.tsv")
    a = ap.parse_args()
    out = a.out or os.path.join(root, "configs", "generated", "order_%s.tsv" % a.campaign)
    text = render_order(a.main_tsv, a.e2a_tsv, a.seed)
    with open(out, "w", newline="") as f:
        f.write(text)
    print("wrote %s (%d rows)" % (out, text.count("\n") - 1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
