#!/usr/bin/env python3
"""Build the annotated Gemmini install: spike, libgemmini.so, the timing provider and a bound model.

One command produces every file Merlin's ``cycle-approx`` (annotated-spike) option loads:

``spike``                  this fork's annotated Spike (``timing/build.py``)
``libgemmini.so``          the vendored functional model (``examples/gemmini/libgemmini``),
                           compiled against this fork's own Spike headers
``libtiming_provider.so``  the source-service provider (``timing/export_source_service.py``
                           exported with Merlin's ``merlin_timing`` package, then its
                           ``build_provider.py``)
``model.json``             with ``--base-model``: that model rebound to this build (its
                           ``domain.feature_engine_sha256`` and ``libraries`` digests only;
                           prices, resources and scope are kept)
``build-info.json``        the sha256 of each file above and where it came from

The build directory must be outside the source tree (``timing/build.py`` enforces it) and is
configured on first use. Hosts without system Boost headers pass ``--boost <prefix>`` (a
directory with ``include/`` and ``lib/x86_64-linux-gnu``), which is also added as the binary's
rpath. ``merlin_timing`` must be importable, or named with ``--merlin-timing <src dir>``.

To build exactly one commit while the checkout has other edits, export it
(``git archive <commit> | tar -x -C <dir>``) and run that tree's ``examples/gemmini/build.py`` with
``--source-commit <commit>``.

usage: build.py --build-dir DIR [--install-dir DIR] [--base-model JSON] [--boost PREFIX]
                [--merlin-timing SRC] [--jobs 1|2] [--source-commit SHA]
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GEMMINI = ROOT / "examples/gemmini"
LIBGEMMINI = GEMMINI / "libgemmini"
LIBGEMMINI_UPSTREAM = "ea8f7ed7afd68e001fb06ddccad9a023c990961d"


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def configure(build: Path, boost: Path | None, env: dict) -> None:
    if (build / "Makefile").exists():
        return
    argv = [str(ROOT / "configure"), f"--prefix={build / 'install'}", "CXXFLAGS=-O2 -g0"]
    if boost is not None:
        libdir = boost / "lib/x86_64-linux-gnu"
        argv += [f"--with-boost={boost}", f"--with-boost-libdir={libdir}", f"LDFLAGS=-Wl,-rpath,{libdir}"]
    subprocess.run(argv, cwd=build, env=env, check=True)


def build_libgemmini(build: Path, cxx: str, env: dict) -> Path:
    """The functional model, against this fork's headers and the configured build's config.h."""
    output = build / "libgemmini.so"
    staged = build / ".libgemmini.so.tmp"
    # The prefix map keeps assert() paths, and so the library's bytes, independent of the checkout path.
    subprocess.run([cxx, "-std=c++17", "-O3", "-fPIC", "-shared", f"-ffile-prefix-map={ROOT}=.", f"-I{ROOT}",
                    f"-I{build}", str(LIBGEMMINI / "gemmini.cc"), "-o", str(staged)], env=env, check=True, timeout=600)
    os.replace(staged, output)
    return output


def build_provider(build: Path, merlin_timing: Path | None, cxx: str, env: dict) -> tuple[Path, dict]:
    bundle = build / "provider-source"
    if bundle.exists():
        shutil.rmtree(bundle)
    if merlin_timing is not None:
        sys.path.insert(0, str(merlin_timing))
    sys.path.insert(0, str(GEMMINI / "timing"))
    import export_source_service  # noqa: E402  (needs merlin_timing on sys.path)

    exported = export_source_service.export(bundle)
    output = build / "libtiming_provider.so"
    proc = subprocess.run([sys.executable, "-B", str(bundle / "build_provider.py"), "--bundle-dir", str(bundle),
                           "--spike-root", str(ROOT), "--output-library", str(output), "--cxx", cxx],
                          env=env, check=True, capture_output=True, text=True, timeout=900)
    built = json.loads(proc.stdout)
    if built["manifest_sha256"] != exported["manifest_sha256"]:
        raise RuntimeError("provider bundle changed between export and build")
    return output, built


def rebind(base: Path, build: Path, out: Path, libraries: list[Path]) -> dict:
    model = json.loads(base.read_text())
    identity = json.loads((build / "timing-source-manifest.json").read_text())["sha256"]
    model["domain"]["feature_engine_sha256"] = identity
    model["libraries"] = [sha256(p) for p in libraries]
    out.write_text(json.dumps(model, sort_keys=True, indent=2) + "\n")
    return {"base": str(base), "base_sha256": sha256(base), "feature_engine_sha256": identity}


def git_head() -> str | None:
    """HEAD of this checkout; None for an exported tree (pass --source-commit then)."""
    try:
        def git(*a):
            return subprocess.run(["git", "-C", str(ROOT), *a], capture_output=True, text=True,
                                  check=True).stdout.strip()
        return git("rev-parse", "HEAD") if Path(git("rev-parse", "--show-toplevel")).resolve() == ROOT else None
    except (OSError, subprocess.CalledProcessError):
        return None


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build-dir", type=Path, required=True)
    ap.add_argument("--install-dir", type=Path, help="where the five files go (default: the build directory)")
    ap.add_argument("--base-model", type=Path, help="model.json to rebind to this build")
    ap.add_argument("--boost", type=Path, help="Boost prefix for configure, when the host has none")
    ap.add_argument("--merlin-timing", type=Path, help="merlin-timing's src directory, if not importable")
    ap.add_argument("--jobs", type=int, default=2, choices=(1, 2))
    ap.add_argument("--cxx", default=os.environ.get("CXX", "c++"))
    ap.add_argument("--source-commit", help="commit an exported (git archive) tree was taken from")
    args = ap.parse_args()
    build = args.build_dir.absolute()
    build.mkdir(parents=True, exist_ok=True)
    install = (args.install_dir or build).absolute()
    install.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env.setdefault("TMPDIR", str(build / ".tmp"))
    Path(env["TMPDIR"]).mkdir(parents=True, exist_ok=True)

    configure(build, args.boost and args.boost.absolute(), env)
    subprocess.run([sys.executable, "-B", str(ROOT / "timing/build.py"), "--build-dir", str(build),
                    "--jobs", str(args.jobs)], env=env, check=True)
    libgemmini = build_libgemmini(build, args.cxx, env)
    provider, built = build_provider(build, args.merlin_timing, args.cxx, env)

    files = {"spike": build / "spike", "libgemmini.so": libgemmini, "libtiming_provider.so": provider}
    if install != build:
        for name, source in files.items():
            shutil.copy2(source, install / name)
            files[name] = install / name
    info = {
        "schema": "merlin.annotated_gemmini_install",
        "source_commit": args.source_commit or git_head(),
        "feature_engine_sha256": json.loads((build / "timing-source-manifest.json").read_text())["sha256"],
        "libgemmini_upstream": {"repo": "https://github.com/ucb-bar/libgemmini", "commit": LIBGEMMINI_UPSTREAM,
                                "vendored": str(LIBGEMMINI.relative_to(ROOT))},
        "provider_manifest_sha256": built["manifest_sha256"],
        "sha256": {name: sha256(path) for name, path in files.items()},
    }
    if args.base_model:
        model = install / "model.json"
        info["model"] = rebind(args.base_model.absolute(), build, model,
                               [files["libgemmini.so"], files["libtiming_provider.so"]])
        info["sha256"]["model.json"] = sha256(model)
    (install / "build-info.json").write_text(json.dumps(info, indent=1, sort_keys=True) + "\n")
    print(json.dumps(info, indent=1, sort_keys=True))


if __name__ == "__main__":
    main()
