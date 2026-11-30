# libgemmini (vendored)

Gemmini's Spike functional model, loaded into Spike as `libgemmini.so`
(`--extlib=libgemmini.so --extension=gemmini`). Both the plain Chipyard Spike and
this fork's annotated Spike load it; the annotated timing provider observes the
same commands but never changes what this library computes.

## Upstream

- Repository: `https://github.com/ucb-bar/libgemmini`
- Commit: `ea8f7ed7afd68e001fb06ddccad9a023c990961d` ("Fix gemmini_t->processor_t assignment", 2025-04-10)
- Imported from Chipyard 1.14.0's submodule `generators/gemmini/software/libgemmini`,
  which is checked out at that commit. `gemmini.cc`, `gemmini.h`, `gemmini_params.h`,
  `Makefile` and `.gitignore` are byte-identical to that commit in the import commit.
- `gemmini_params.h` is the parameter header Chipyard generates for its default
  Gemmini configuration (DIM 16, 4 banks x 4096 scratchpad rows, 1024 accumulator rows).
- License: BSD-3-Clause, as Gemmini (`ucb-bar/gemmini/LICENSE`).

## Local changes

Every change on top of the upstream commit is a separate commit in this fork's
history touching only this directory. None yet.

## Building

`examples/gemmini/build.py` builds this library next to `spike` and the timing
provider, against this fork's own Spike headers (`riscv/`, `fesvr/`,
`softfloat/` and the configured build's `config.h`):

```
c++ -std=c++17 -O3 -fPIC -shared -I<fork> -I<build> gemmini.cc -o libgemmini.so
```

The upstream `Makefile` (which builds against an installed `$RISCV`) is kept
unchanged for reference.

## Upstream README

> This repository builds libgemmini.so, which can be dynamically linked into
> Spike to support executing custom Gemmini instructions.
>
> To use this, first install a recent version of
> [spike](https://github.com/riscv-software-src/riscv-isa-sim), and set the
> `$RISCV` environment variable to the install location.
>
> Usage: `make`, `make install`, `spike --extension=gemmini <custom_gemmini_program>`.
> To see Gemmini commit logs, use the `--log-commits` flag in `spike`.
