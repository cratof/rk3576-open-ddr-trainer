#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Pack raw payloads into a Rockchip "LDR " loader file for `rkdeveloptool db`, or look into one.

  mkldr.py OUT.bin PAYLOAD_471.bin [PAYLOAD_472.bin]   write a loader file
  mkldr.py --check LOADER.bin                          verify the checksum at the end of a loader file
  mkldr.py --extract472 LOADER.bin OUT.bin             save the second stage (0x472 payload) of a loader file

The 0x471 payload runs from SRAM at 0x3ff81000. The optional 0x472 payload is loaded to DRAM
at 0x40000000 after the 0x471 payload returns. The container layout follows rkdeveloptool
(RKBoot.h, GPL-2.0), checked against a loader built by Rockchip's boot_merger.

Layout, little-endian, no padding: a 102-byte header (HEADER below), then one 57-byte entry (ENTRY) per payload,
then the payloads, then a CRC-32 of everything before it.
"""
import struct, sys

HDR_LEN = 102
# tag "LDR ", header length, version, merger version, build time (year, month, day, hour, minute, second), chip,
# then count, file offset of the first entry and entry length for the 0x471 entries, for the 0x472 entries and
# for the flash loader entries, then the two flags "signed" and "RC4 off"
HEADER = '<4sHII' + 'HBBBBB' + 'I' + 'BIB' + 'BIB' + 'BIB' + 'BB'
OFF_472 = 31                    # offset of the 0x472 "count, offset, entry length" group in the header
OFF_RC4 = 44                    # offset of the "RC4 off" flag: with 0 the payloads are stored RC4-scrambled
# entry length, kind (1 = 0x471, 2 = 0x472), name in UTF-16, file offset and length of the payload, delay in ms
ENTRY = '<BI40sIII'
ENTRY_LEN = 57
ENTRY_DATA = 45                 # offset of "file offset, length" in an entry


def crc32_rk(data):
    """CRC-32, polynomial 0x04c10db7, MSB first, initial value 0, no final XOR."""
    table = []
    for i in range(256):
        c = i << 24
        for _ in range(8):
            c = (c << 1 ^ 0x04c10db7 if c & 0x80000000 else c << 1) & 0xffffffff
        table.append(c)
    crc = 0
    for b in data:
        crc = (crc << 8 & 0xffffffff) ^ table[crc >> 24 ^ b]
    return crc


def entry(kind, name, offset, size):
    return struct.pack(ENTRY, ENTRY_LEN, kind, name.encode('utf-16le'), offset, size, 0)


def pack(p471, p472=None):
    """Loader file with the 0x471 payload and, if given, the 0x472 payload."""
    import time
    pad = lambda b: b + bytes(-len(b) % 4096)   # payloads are sent in whole 4096-byte blocks
    parts = [(1, 'open-ddr', pad(p471))] + ([(2, 'stage2', pad(p472))] if p472 else [])
    n471, n472 = 1, len(parts) - 1
    t = time.gmtime()
    data_off = HDR_LEN + ENTRY_LEN * len(parts)                  # the payloads follow the entries
    head = struct.pack(HEADER, b'LDR ', HDR_LEN, 0x0100, 0,
                       t.tm_year, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec,
                       0x33353736,                               # chip "3576"
                       n471, HDR_LEN, ENTRY_LEN,
                       n472, HDR_LEN + ENTRY_LEN * n471, ENTRY_LEN,
                       0, data_off, ENTRY_LEN,                   # no flash loader entries
                       0, 1)                                     # not signed, RC4 off
    head = head.ljust(HDR_LEN, b'\0')
    ents, blob, off = b'', b'', data_off
    for kind, name, data in parts:
        ents += entry(kind, name, off, len(data))
        blob += data
        off += len(data)
    out = head + ents + blob
    return out + struct.pack('<I', crc32_rk(out))


def extract472(d):
    """The first 0x472 payload of the loader file d."""
    if len(d) < HDR_LEN or d[:4] != b'LDR ':
        raise SystemExit('mkldr.py: not a loader file (no "LDR " tag)')
    n, off, entry_len = struct.unpack_from('<BIB', d, OFF_472)
    if n == 0:
        raise SystemExit('mkldr.py: the loader has no 0x472 entry (no second stage)')
    if not d[OFF_RC4]:
        raise SystemExit('mkldr.py: the payloads of this loader are RC4-scrambled: not handled')
    if entry_len < ENTRY_LEN or off + entry_len > len(d):
        raise SystemExit('mkldr.py: the 0x472 entry lies outside the file')
    data_off, data_len = struct.unpack_from('<II', d, off + ENTRY_DATA)
    if data_len == 0 or data_off + data_len > len(d):
        raise SystemExit('mkldr.py: the 0x472 payload lies outside the file')
    if n > 1:
        print('note: the loader has %d 0x472 entries, only the first is extracted' % n)
    return d[data_off:data_off + data_len]


def read(path):
    try:
        with open(path, 'rb') as f:
            return f.read()
    except OSError as e:
        raise SystemExit('mkldr.py: cannot read %s: %s' % (path, e))


def main():
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == '--check':
        d = read(a[1])
        ok = len(d) > 4 and crc32_rk(d[:-4]) == struct.unpack('<I', d[-4:])[0]
        print('crc ok' if ok else 'crc MISMATCH')
        sys.exit(not ok)
    elif len(a) == 3 and a[0] == '--extract472':
        out = extract472(read(a[1]))
        dest = a[2]
    elif len(a) in (2, 3) and not a[0].startswith('--'):
        out = pack(*[read(p) for p in a[1:]])
        dest = a[0]
    else:
        raise SystemExit(__doc__)
    with open(dest, 'wb') as f:
        f.write(out)
    print('%s: %d bytes' % (dest, len(out)))


if __name__ == '__main__':
    main()
