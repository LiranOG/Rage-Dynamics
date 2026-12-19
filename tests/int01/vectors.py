# SPDX-License-Identifier: GPL-3.0-only
"""INT-01A-R1 AUD-03 independent vectors. Every frame is rebuilt here from schemas/RDB1.md alone
(little-endian, IEEE binary64, CRC-32/ISO-HDLC) and compared with the C++ encoder output of
`rd_bridge_tests emit`. Also checks the reported eligibility and lifecycle reasons and the round trip.
Usage: python -I tests/int01/vectors.py <path to rd_bridge_tests>
"""
import struct
import subprocess
import sys
import zlib

if not __debug__:
    raise RuntimeError("assertions required")
AT = 100_000_000
# core/ffb/contracts.hpp Fault, in declaration order.
NONE, FOCUS, PAUSE, OWNERSHIP, LAYOUT, DEPENDENCY = 0, 3, 4, 5, 15, 21
BENCH = {1: (1, 0.0), 2: (1, 0.0), 3: (1, 6.0), 42: (7, AT), 45: (4, 1)}
LIFECYCLE = {43: (8, (7, 1)), 44: (4, 0), 48: (9, 1)}


def lane(n, tag, value, quality=2):
    head = struct.pack('<BBB5xQQ', tag, quality, 1, AT, n)
    if tag == 1:
        words = struct.pack('<d', value) + bytes(16)
    elif tag == 8:
        words = struct.pack('<QQ', *value) + bytes(8)
    else:
        words = struct.pack('<Q', value) + bytes(16)
    return head + words


def frame(values, quality=None, drop_valid=(), drop=()):
    quality = quality or {}
    present = sum(1 << (n - 1) for n in values if n not in drop)
    valid = sum(1 << (n - 1) for n in values if n not in drop and n not in drop_valid)
    data = struct.pack('<4sHBBII8Q', b'RDB1', 1, 2, 1, 9628, 0, 1, 1, AT, AT, 1, 21, 12, AT + 70_000_000)
    data += struct.pack('<BB6x4Qd3Q64x', 2, 1, 5, 2, 3, 1, 1 / 120, 10**9 // 120, present, valid)
    for n in range(1, 50):
        if n in values and n not in drop:
            tag, value = values[n]
            data += lane(n, tag, value, quality.get(n, 2))
        else:
            data += bytes(48)
        data += bytes(144)  # lanes 1-3 of every row are absent for these scalar fields
    data += struct.pack('<I', zlib.crc32(data))
    assert len(data) == 9628
    return data


def with_(base, **changes):
    out = dict(base)
    out.update({int(k[1:]): v for k, v in changes.items()})
    return out


HEALTHY = {**BENCH, **LIFECYCLE}
EXPECTED = {
    'healthy': (frame(HEALTHY), NONE, NONE),
    'unfocused': (frame(with_(HEALTHY, n45=(4, 0))), FOCUS, FOCUS),
    'paused': (frame(with_(HEALTHY, n44=(4, 1))), PAUSE, PAUSE),
    'unowned': (frame(with_(HEALTHY, n43=(8, (7, 0)))), OWNERSHIP, OWNERSHIP),
    'unsupported': (frame(with_(HEALTHY, n48=(9, 2))), LAYOUT, LAYOUT),
    'combined': (frame(with_(HEALTHY, n45=(4, 0), n44=(4, 1), n43=(8, (7, 0)), n48=(9, 2))), FOCUS, FOCUS),
    'benchUnfocused': (frame(with_(BENCH, n45=(4, 0))), FOCUS, FOCUS),
    'unverified': (frame(BENCH, quality={1: 1}), DEPENDENCY, NONE),
    'invalid': (frame(BENCH, drop_valid=(2,)), DEPENDENCY, NONE),
    'absent': (frame(BENCH, drop=(2,)), DEPENDENCY, NONE),
    'signedZero': (frame(with_(BENCH, n1=(1, -0.0))), NONE, NONE),
}


def main():
    if len(sys.argv) != 2:
        raise SystemExit('usage: vectors.py <rd_bridge_tests>')
    # Self-check: the healthy bench frame equals the historical golden vector.
    with open('schemas/rdb1-telemetry.hex', encoding='ascii') as f:
        assert bytes.fromhex(f.read().strip()) == frame(BENCH)
    assert frame(with_(BENCH, n1=(1, -0.0)))[216 + 24:216 + 32] == bytes(7) + b'\x80'
    out = subprocess.run([sys.argv[1], 'emit'], capture_output=True, text=True, timeout=60, check=True).stdout
    seen = set()
    for line in out.splitlines():
        name, eligibility, lifecycle, roundtrip, hexdata = line.split()
        data, want_e, want_l = EXPECTED[name]
        assert bytes.fromhex(hexdata) == data, name
        assert (int(eligibility), int(lifecycle), roundtrip) == (want_e, want_l, '1'), (name, line[:60])
        seen.add(name)
        print(name, 'crc', data[-4:].hex(), 'eligibility', eligibility, 'lifecycle', lifecycle)
    assert seen == set(EXPECTED), sorted(set(EXPECTED) ^ seen)
    print(f'vectors PASS {len(seen)} frames independently rebuilt')


main()
