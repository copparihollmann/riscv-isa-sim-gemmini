#!/usr/bin/env python3
"""Derive the calibrated Gemmini timing model from the phase1-public profile.

usage: make_model.py BASE OUT [request=N] [dram=0|1] [mul=0|1] [load=0|1]

Each selection names the RTL or harness source it follows; the only fitted number is
``request`` (default 12; the calibrated install uses ``request=10``):

``memory.initial_state``  ``merlin.loadmem_cold_caches``: gsim loads the program with
                          ``+loadmem`` (testchipip ``testchip_tsi.cc``), so every cache
                          starts empty
``memory.dram_service``   ``merlin.outer_memory_port_service``: 8-byte beats on separate read
                          and write channels, ``request`` cycles to the first beat
                          (testchipip ``mm.cc``, ``mm_magic_t``); adds the
                          ``memory.dram.read``/``memory.dram.write`` resources
``cpu.integer_multiplier_service``  Rocket MulDiv with ``mulUnroll=8`` and ``mulEarlyOut``
                          (rocket ``Multiplier.scala``)
``cpu.load.subword_bypass_cycles``  Rocket's slow bypass for byte and halfword loads
                          (``fastLoadWord`` without ``fastLoadByte``, ``RocketCore.scala``)

``dram=0``, ``mul=0`` or ``load=0`` leaves that part of BASE unchanged. Then run
``examples/gemmini/build.py --base-model OUT`` to bind the model to a build.
"""

import json
import sys

TSI = "9c05fef8c201a6ec55c37c0b8cfbf45204d3ee90a0ea091d1792cd4556083559"  # testchipip csrc/testchip_tsi.cc
MM = "e331060a6ac5ffc629591972b11c45c77019a59a22767b0f7071c5b7392ea208"  # testchipip csrc/mm.cc (mm_magic_t)
MUL = "6a12af5508adc292c77b58cb31697c93c49e65c937590441c83b8e4cb825851a"  # rocket/Multiplier.scala


def main() -> None:
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    m = json.load(open(sys.argv[1]))
    opts = dict(a.partition("=")[::2] for a in sys.argv[3:])
    unknown = set(opts) - {"request", "dram", "mul", "load"}
    if unknown:
        sys.exit(f"unknown selections: {', '.join(sorted(unknown))}")
    p = m["parameters"]
    m["memory"]["initial_state"] = {"schema": "merlin.loadmem_cold_caches", "source_receipt_sha256": TSI}
    if opts.get("dram", "1") == "1":
        p.pop("memory.dram_latency_cycles", None)
        p.pop("memory.dram_per_byte_cycles", None)
        m["memory"]["dram_service"] = {"schema": "merlin.outer_memory_port_service", "beat_bytes": 8,
                                       "request_cycles": int(opts.get("request", "12")),
                                       "source_receipt_sha256": MM}
        ids = {r["id"] for r in m["resources"]}
        for name in ("memory.dram.read", "memory.dram.write"):
            if not any(r["name"] == name for r in m["resources"]):
                nid = max(ids) + 1
                ids.add(nid)
                m["resources"].append({"capacity": 1, "id": nid, "name": name, "queue_capacity": 0})
    if opts.get("mul", "1") == "1":
        p.pop("cpu.multiply.latency_cycles", None)
        p.pop("cpu.multiply.occupancy_cycles", None)
        m["cpu"]["integer_multiplier_service"] = {
            "schema": "merlin.rocket_integer_multiplier_operand_service", "xlen": 64, "mul_unroll": 8,
            "early_out": True, "response_cycles": 2, "response_ready": "assumed_immediate",
            "rtl_sha256": m["cpu"]["integer_divider_service"]["rtl_sha256"], "source_sha256": MUL}
    if opts.get("load", "1") == "1":
        p["memory.l1d.hit_cycles"] = 0
        p["cpu.load.subword_bypass_cycles"] = 1
    json.dump(m, open(sys.argv[2], "w"), indent=1, sort_keys=True)


if __name__ == "__main__":
    main()
