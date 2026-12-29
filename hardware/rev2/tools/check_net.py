"""Compare KiCad's netlist of the schematic with design.py: check_net.py NETLIST"""
import sys, kisym
import design_path  # noqa: F401
import design
n = kisym.parse(open(sys.argv[1], encoding='utf-8').read())
nets = {}
for net in kisym.find(kisym.first(n, 'nets'), 'net'):
    name = kisym.first(net, 'name')[1]
    for node in kisym.find(net, 'node'):
        ref = kisym.first(node, 'ref')[1]; pin = kisym.first(node, 'pin')[1]
        if not ref.startswith('#'):
            nets[(ref, pin)] = name.lstrip('/')
bad = 0
for p in design.PARTS:
    for pin, net in p.pins.items():
        if nets.get((p.ref, pin)) != net:
            bad += 1; print('MISMATCH', p.ref, pin, net, nets.get((p.ref, pin)))
for (ref, pin), net in nets.items():
    part = next(q for q in design.PARTS if q.ref == ref)
    if pin not in part.pins and not net.startswith('unconnected'):
        bad += 1; print('EXTRA', ref, pin, net)
print('pins checked:', sum(len(p.pins) for p in design.PARTS), 'nets:', len(set(nets.values())), 'mismatches:', bad)
sys.exit(1 if bad else 0)
