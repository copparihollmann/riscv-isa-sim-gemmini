# Gemmini timing model used in the experiments

| File | Role | SHA-256 |
| --- | --- | --- |
| [`base.json`](base.json) | Original input to `make_model.py` | `2bb74bf7c82b35b391ed53195298578819946dc62a864a6a8bbb0d8c612831b5` |
| [`model.json`](model.json) | Calibrated model byte for byte from the experiment install | `8ee1d8d392f4a713022781c3494d33376da11205a03ae49d3c1574db9b198306` |

The model describes Rocket and Gemmini resources, memory and instruction timing,
and the counter-pair scope. It uses the `GemminiGsimFireSimAlignedConfig`
device profile, [`fire_aligned_30mhz.json`](../../fire_aligned_30mhz.json),
with gsim as the reference. The calibration sets the DRAM first-beat latency
to 10 cycles. The [build guide](../../../README.md#calibrated-model) documents
the other RTL-derived settings and how to regenerate the calibration.

The experiment install used Annotated Spike at
`c31c26f8320f74bde0a3298a68b3126e2c3fb3f6`, the fork's vendored Gemmini
extension based on `ea8f7ed7afd68e001fb06ddccad9a023c990961d`, and the
[source-service provider](../../source_service/README.md) built with
`packages/merlin-timing` at Merlin `a3fb7905d8610a094711f4b21e3a1b3a147e671e`.
The model records the original engine identity and both library hashes. The
builder updates those identities for a local install and retains the timing
parameters.

To replay with Merlin, use the install and a Gemmini OOT compiler that passes
the functional run. The explicit engine selection prevents fallback to a
different simulator. Add `--unpinned` for a local build whose hashes differ
from Merlin's experiment pin. The verdict will then identify it as unpinned.

```sh
MERLIN_EXT_SPIKE_TIMING="$INSTALL_DIR" merlin oot run "$GEMMINI_OOT" \
  --design examples/designs/gemmini --engine spike-timing \
  --families matmul,matmul_bias,matmul_chain --count 3 --seed 11 --max-dim 16 \
  --keep --out out/gemmini-timing-smoke --verdict
```

Annotated Spike combines the loaded model with dynamic CPU instructions and
Gemmini command events to construct the timing graph for each execution. The
kept run directory contains the per-program reports. These cycle estimates
are provisional. Check small speedups against the RTL simulator.
