#!/usr/bin/env python3
"""Outer memory port (memory.dram_service) and loadmem cold-cache start: selection and timing checks.

No simulator or measured labels. See timing/README.md.
"""
import argparse
import copy
import importlib.util
import json
import subprocess
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--build-dir', type=Path, required=True)
p.add_argument('--boost-include', type=Path)
a = p.parse_args()
a.build_dir.mkdir(parents=True, exist_ok=True)
spec = importlib.util.spec_from_file_location('fixtures', ROOT/'timing/tests/run_native.py')
f = importlib.util.module_from_spec(spec); spec.loader.exec_module(f)
legacy = f.fixture_model('0'*64)
legacy['limits'] = {'scoreboard_values': 256, 'memory_entries': 32}
legacy['memory'] = {'coherence_granule': 64, 'coherence_policy': 'writeback_invalidate',
                    'caches': {'l1': {'sets': 16, 'ways': 1, 'line_bytes': 64, 'policy': 'write_back_write_allocate'}},
                    'paths': {'cpu_data': ['l1'], 'cpu_fetch': ['l1'], 'device': []}}
legacy['parameters'].update({'memory.l1.hit_cycles': 1, 'memory.l1.miss_cycles': 2})
selected = copy.deepcopy(legacy)
for key in ('memory.dram_latency_cycles', 'memory.dram_per_byte_cycles'):
    selected['parameters'].pop(key)
selected['resources'] += [dict(id=3, name='memory.dram.read', capacity=1, queue_capacity=0),
                          dict(id=4, name='memory.dram.write', capacity=1, queue_capacity=0)]
service = dict(schema='merlin.outer_memory_port_service', beat_bytes=8, request_cycles=5, source_receipt_sha256='c'*64)
selected['memory']['dram_service'] = service
cases = [('legacy', legacy, 'legacy'), ('selected', selected, 'selected')]
for name, key, value in [('schema', 'schema', 'unknown'), ('beat', 'beat_bytes', 12), ('wide', 'beat_bytes', 128),
                         ('request', 'request_cycles', 4097), ('receipt', 'source_receipt_sha256', 'bad'),
                         ('extra', 'extra', 1)]:
    d = copy.deepcopy(selected); d['memory']['dram_service'][key] = value; cases.append((name, d, 'reject'))
d = copy.deepcopy(selected); d['parameters']['memory.dram_latency_cycles'] = 10; cases.append(('aggregate', d, 'reject'))
d = copy.deepcopy(selected); d['resources'] = d['resources'][:-1]; cases.append(('channel', d, 'reject'))
d = copy.deepcopy(selected); d['resources'][-1]['capacity'] = 2; cases.append(('capacity', d, 'reject'))
cold = copy.deepcopy(legacy)
cold['memory']['initial_state'] = dict(schema='merlin.loadmem_cold_caches', source_receipt_sha256='d'*64)
cases.append(('cold', cold, 'cold'))
d = copy.deepcopy(cold); d['memory']['initial_state']['extra'] = 1; cases.append(('cold-extra', d, 'cold_reject'))
d = copy.deepcopy(cold); d['memory']['initial_state']['source_receipt_sha256'] = 'x'; cases.append(('cold-receipt', d, 'cold_reject'))
exe = a.build_dir/'test-dram-service'
flags = ['g++', '-std=c++20', '-O1', '-g0', '-I'+str(ROOT/'timing'), '-I'+str(ROOT/'timing/core/include')]
if a.boost_include: flags.append('-I'+str(a.boost_include))
subprocess.run([*flags, str(ROOT/'timing/tests/test_dram_service.cpp'), str(ROOT/'riscv/annotated_timing_memory.cc'),
                str(ROOT/'riscv/annotated_timing_model.cc'), '-lcrypto', '-o', str(exe)], check=True, timeout=180)
for name, doc, mode in cases:
    path = a.build_dir/(name+'.json'); path.write_text(json.dumps(doc))
    subprocess.run([str(exe), str(path), mode], check=True, timeout=10)
print(f'{len(cases)} outer memory port and initial-state cases passed')
