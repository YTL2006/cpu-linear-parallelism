# Presentation figure library

Nine slide-first figures (PNG and SVG). The original statistical figures and data remain unchanged.

## Suggested 10-minute story

1. RQ1_01: best observed strategy and speedup, across workload shapes.
2. RQ1_03: prespecified partition contrast and shape dependence.
3. RQ2_01: sequence amortization versus both Spawn and Direct.
4. RQ3_01: absolute benefit transfer in the prespecified contrast.
5. E4_01: real versus synthetic tensor error, supplemental fixed-input case.

Other figures are alternatives or supporting material; do not present every figure. Keep the original 16 analysis figures for detailed questions.

## Regenerate

From repository root, with the existing plotting venv (Python 3.10, NumPy 2.2.6, Matplotlib 3.10.8):

```bash
.venv/bin/python -B analysis/figures/plot_presentation.py --repo . --out-dir "$HOME/cpulp-analysis/presentation-figures-v1"
```

Choose a new output directory on each generation. The script checks the reviewed input hashes before plotting; it writes a new provenance manifest with relative repository paths, exact plotted values and output hashes. It does not modify original measurements or change the original statistical definitions. The supplied figure files were generated independently from reviewed copies; exact PNG/SVG bytes may vary across Python/NumPy/Matplotlib environments.

The joint library contains distinct formal and e4 folders; E4 and runtime-empty are supplemental evidence, not extra formal replicates. See figure captions and the original final-results documentation for limitations.
