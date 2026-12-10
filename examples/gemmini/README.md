# Gemmini simulator components

One source branch carries both execution routes:

| Route | Entry point | Contents |
| --- | --- | --- |
| Phase 1 functional execution | `functional_baseline/export.py` | Packages pinned pristine Spike and the unchanged public functional extension. No timing observer or provider is included in its runtime. |
| Optional annotated execution | `build.py` (runs `../../timing/build.py`, builds `libgemmini/` and `timing/export_source_service.py`'s provider) | Builds the generic observer-enabled Spike core, the vendored functional model and a separate primitive-command observer. Models, prices and per-execution counter bindings are selected explicitly. |

The annotated install Merlin loads (`spike`, `libgemmini.so`,
`libtiming_provider.so`, `model.json`) comes from one command:

```sh
python3 examples/gemmini/build.py --build-dir /path/outside/checkout \
  --install-dir /path/to/install --base-model /path/to/model.json \
  [--boost /path/to/boost/usr] [--merlin-timing /path/to/merlin-timing/src]
```

It configures the build directory on first use, builds Spike with
`timing/build.py`, compiles `libgemmini/` against this fork's headers and builds
the source-service provider (`timing/export_source_service.py`, exported with
Merlin's `merlin-timing` package at Merlin `a3fb7905`, `packages/merlin-timing`).
`--base-model` rebinds that model to the build (feature-engine and library
digests only). `build-info.json` in the install records every file's sha256.
To build exactly one commit, export it (`git archive`) and pass
`--source-commit`. `compare_estimates.py --before A --after B ROOT...` reruns
kept Merlin jobs on two installs and reports whether each timing report is
identical. The Spike core alone still builds with `python3 timing/build.py`.

See [the baseline instructions](functional_baseline/README.md),
[the observer instructions](timing/README.md), and
[the generic timing API](../../timing/README.md).

The functional receiver follows the selected board: public `libgemmini`
`ea8f7ed7afd68e001fb06ddccad9a023c990961d` for the stock U250 archive, or
`5b1254a7dc72f757442280e7f28ef30542c78533` for the 30 MHz archive. Source
packaging verifies the selected revision and parameter/header bytes. The
annotated install instead loads `libgemmini/`, a vendored copy of
`ea8f7ed7` with RTL local-address decoding (see `libgemmini/README.md`);
plain Spike accepts the same library.
The Spike base `9c190a07c6838f6392bafa4ad83acea462c7f759` is Chipyard's pinned
Spike revision. The newer Chipyard checkout also selects this public extension;
the older 30 MHz checkout selects `5b1254a7dc72f757442280e7f28ef30542c78533`
instead. Their receiver sources differ, so the declared extension revision must
remain part of every deployment identity.
The observer adds accounting without changing the functional extension or guest
numerics. Generic provider bundling lives in Merlin's standalone `merlin-timing`
package; the Gemmini calibration is `make_model.py` below.

These are trusted simulator components, independent of the compiler under test.
They do not import `gemmini-mlir`, Merlin's compiler, xDSL, a handwritten backend
or held-out workloads. Phase 1 produces the OOT compiler from scratch. Candidate
grants expose runtime endpoints through the broker; these sources, vendor
headers and selfcheck fixtures stay outside candidate inputs.

The functional baseline packages pristine pinned source objects from this
branch's history. Keeping its packaging next to the annotated route avoids a
second maintained simulator branch. Existing build/execute receipts retain their
original source and binary identities when this packaging moves.

`stock_u250.json` names the stock build whose bitstream archive starts with
`a9a190b9`. `fire_aligned_30mhz.json` separately pins the selected 30 MHz
archive starting with `0af6f26e` and its different `libgemmini` receiver at
`5b1254a7`. Profile names and compatible software headers do not establish
timing equivalence. Neither profile has qualified timing prices.

## Calibrated model

The Gemmini cycle-approximate experiments used the
[`phase1-public` timing model](timing/models/phase1-public/model.json).
Build the annotated simulator with that model from the root of this checkout.
Set `MERLIN_TIMING_SRC` to `packages/merlin-timing/src` in Merlin at
`a3fb7905d8610a094711f4b21e3a1b3a147e671e`. Set the build and install directories
outside this source tree.

```sh
python3 examples/gemmini/build.py \
  --build-dir "$BUILD_DIR" --install-dir "$INSTALL_DIR" \
  --merlin-timing "$MERLIN_TIMING_SRC" \
  --base-model examples/gemmini/timing/models/phase1-public/model.json
```

The builder binds `model.json` to the local timing engine and libraries. Set
`MERLIN_EXT_SPIKE_TIMING` to the install directory and select
`merlin oot run --fidelity cycle-approx` in Merlin. The runtime constructs
timing dependencies from the instructions and Gemmini commands executed by
each ELF, then estimates cycles between the harness's two counter reads.
See the [model provenance and replay instructions](timing/models/phase1-public/README.md).

To rebuild the calibration from its [original input](timing/models/phase1-public/base.json),
run this command after creating `BUILD_DIR`. Pass the resulting JSON to
`build.py --base-model` in place of the checked-in `model.json`.

```sh
python3 examples/gemmini/make_model.py \
  examples/gemmini/timing/models/phase1-public/base.json \
  "$BUILD_DIR/model-calibrated.json" request=10
```

Each selection follows a named RTL or harness source:

- `memory.initial_state` `merlin.loadmem_cold_caches`: gsim writes the program
  straight into memory under `+loadmem`, so every cache starts cold;
- `memory.dram_service` `merlin.outer_memory_port_service`: 8-byte beats on
  separate read and write channels, `request` cycles to the first beat;
- `cpu.integer_multiplier_service`: Rocket's MulDiv with `mulUnroll=8` and the
  early-out;
- `cpu.load.subword_bypass_cycles`: Rocket's slow bypass for byte and halfword
  loads.

`request=10` is the one fitted number: the lowest median error against gsim on
the prim, resident and cpu program lineages (refbackend held out) over five
graded sets. Estimates are approximate and unqualified; confirm small gains at
cycle-accurate fidelity.
