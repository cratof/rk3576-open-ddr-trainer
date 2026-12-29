#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Read and repack the FIT image inside a falcon USB second stage (SPL followed by a FIT with external data).

  fit.py list STAGE2.bin                        show the images of the FIT
  fit.py extract STAGE2.bin NAME OUT            save one image's data
  fit.py replace STAGE2.bin NAME DATA OUT.bin   new second stage with that image's data replaced

The SPL in front of the FIT is kept as it is. Hashes (sha256, crc32) are recomputed; signed images are refused.
Needs no tools besides Python: the device tree blob is parsed and written here.
"""
import hashlib, struct, sys, zlib

MAGIC = 0xd00dfeed


def parse(b):
    """Device tree blob -> nested [name, props, children]; props is a list of [name, bytes]."""
    (magic, total, off_struct, off_str, off_rsv, ver, lastcomp, cpu, sz_str, sz_struct) = struct.unpack_from('>10I', b)
    assert magic == MAGIC
    strs = b[off_str:off_str + sz_str]; p = off_struct; stack = []; root = None
    while True:
        tok, = struct.unpack_from('>I', b, p); p += 4
        if tok == 1:
            e = b.index(b'\0', p); node = [b[p:e].decode(), [], []]; p = (e + 4) & ~3
            if stack: stack[-1][2].append(node)
            else: root = node
            stack.append(node)
        elif tok == 2: stack.pop()
        elif tok == 3:
            ln, no = struct.unpack_from('>II', b, p); p += 8
            stack[-1][1].append([strs[no:strs.index(b'\0', no)].decode(), b[p:p + ln]]); p = (p + ln + 3) & ~3
        elif tok == 9: break
        elif tok != 4: raise SystemExit('bad device tree token %#x' % tok)
    return root, cpu


def build(root, cpu):
    strs = b''; pos = {}; out = b''

    def name_off(n):
        nonlocal strs
        if n not in pos: pos[n] = len(strs); strs += n.encode() + b'\0'
        return pos[n]

    def node(n):
        nonlocal out
        nm = n[0].encode() + b'\0'; out += struct.pack('>I', 1) + nm + bytes(-len(nm) % 4)
        for k, v in n[1]: out += struct.pack('>III', 3, len(v), name_off(k)) + v + bytes(-len(v) % 4)
        for c in n[2]: node(c)
        out += struct.pack('>I', 2)
    node(root); out += struct.pack('>I', 9)
    rsv = bytes(16); off_struct = 40 + len(rsv); off_str = off_struct + len(out)
    total = off_str + len(strs)
    return struct.pack('>10I', MAGIC, total, off_struct, off_str, 40, 17, 16, cpu, len(strs), len(out)) + rsv + out + strs


def crc16(b):
    """CRC-16/CCITT-FALSE, as the Rockchip boot ROM checks USB uploads."""
    t = []
    for i in range(256):
        x = i << 8
        for _ in range(8): x = ((x << 1) ^ 0x1021 if x & 0x8000 else x << 1) & 0xffff
        t.append(x)
    c = 0xffff
    for v in b: c = ((c << 8) & 0xffff) ^ t[(c >> 8) ^ v]
    return c


def find_fit(d):
    """Offset of the FIT: a device tree with an /images node, after the SPL."""
    p = 0
    while True:
        p = d.find(struct.pack('>I', MAGIC), p)
        if p < 0: raise SystemExit('no FIT found')
        total, = struct.unpack_from('>I', d, p + 4)
        if 0x48 < total < len(d) - p + 1 and struct.unpack_from('>I', d, p + 20)[0] in (16, 17):
            try:
                root, cpu = parse(d[p:p + total])
                if any(c[0] == 'images' for c in root[2]): return p, total, root, cpu
            except Exception: pass
        p += 4


def child(n, name):
    c = next((c for c in n[2] if c[0] == name), None)
    if c is None: raise SystemExit('the FIT has no /%s node' % name)
    return c
def prop(n, name): return next((v for k, v in n[1] if k == name), None)
def u32(v): return struct.unpack('>I', v)[0]
def setprop(n, name, v):
    for kv in n[1]:
        if kv[0] == name: kv[1] = v; return
    n[1].append([name, v])


def load(path):
    """Read a second stage: (file contents, offset of the FIT, length of its header, device tree root,
    boot cpu, {image name: data}, end of the last image's data counted from the start of the FIT)."""
    try:
        with open(path, 'rb') as f: d = f.read()
    except OSError as e: raise SystemExit('fit.py: cannot read %s: %s' % (path, e))
    off, total, root, cpu = find_fit(d)
    base = (total + 3) & ~3          # external data starts after the (aligned) FIT header
    data = {}; end = 0
    for im in child(root, 'images')[2]:
        if prop(im, 'data') is not None: raise SystemExit('FIT with embedded data is not handled')
        if prop(im, 'data-size') is None or (prop(im, 'data-position') is None and prop(im, 'data-offset') is None):
            raise SystemExit('image %s has no data-size with data-offset or data-position' % im[0])
        # the data is found either by its position from the start of the FIT or by its offset from the end of
        # the header
        if prop(im, 'data-position') is not None: o = u32(prop(im, 'data-position'))
        else: o = base + u32(prop(im, 'data-offset'))
        size = u32(prop(im, 'data-size'))
        data[im[0]] = d[off + o:off + o + size]; end = max(end, o + size)
    return d, off, total, root, cpu, data, end


def main():
    a = sys.argv
    if len(a) != {'list': 3, 'extract': 5, 'replace': 6}.get(a[1] if len(a) > 1 else '', 0): raise SystemExit(__doc__)
    d, off, total, root, cpu, data, end = load(a[2])
    images = child(root, 'images')[2]
    if a[1] != 'list' and a[3] not in data:
        raise SystemExit('fit.py: no image %s; images: %s' % (a[3], ', '.join(data)))
    if a[1] == 'list':
        print('SPL %#x bytes, FIT header %#x bytes at %#x, file %#x bytes' % (off, total, off, len(d)))
        for im in images:
            g = lambda k: (prop(im, k) or b'-\0')[:-1].decode()
            ld = prop(im, 'load'); print('%-10s %9d bytes  type %-10s comp %-5s load %s  hashes %s' % (
                im[0], len(data[im[0]]), g('type'), g('compression'), ld.hex() if ld else '-',
                ','.join((prop(h, 'algo') or b'?\0')[:-1].decode() for h in im[2])))
        for c in child(root, 'configurations')[2]:
            print('config', c[0], {k: v[:-1].replace(b'\0', b' ').decode() for k, v in c[1]}, [x[0] for x in c[2]])
    elif a[1] == 'extract':
        with open(a[4], 'wb') as f: f.write(data[a[3]])
        print('%s: %d bytes' % (a[4], len(data[a[3]])))
    elif a[1] == 'replace':
        if any(x[0].startswith('signature') for c in child(root, 'configurations')[2] for x in c[2]):
            raise SystemExit('signed FIT: cannot repack')
        oldlen = (end + 63) & ~63               # length of the FIT with its data, as the SPL has it built in
        try:
            with open(a[4], 'rb') as f: new = f.read()
        except OSError as e: raise SystemExit('fit.py: cannot read %s: %s' % (a[4], e))
        if a[3] == 'ramdisk':
            # The device trees carry the end address of the initrd (/chosen/linux,initrd-end); the kernel
            # would ignore everything past the old end.
            rd_at = int.from_bytes(prop(child(child(root, 'images'), 'ramdisk'), 'load'), 'big')
            old_end, new_end = struct.pack('>Q', rd_at + len(data['ramdisk'])), struct.pack('>Q', rd_at + len(new))
            for k in data:
                if k.startswith('fdt'):
                    if data[k].count(old_end) != 1: raise SystemExit('initrd end address not found once in ' + k)
                    data[k] = data[k].replace(old_end, new_end)
        data[a[3]] = new
        def layout(base):
            blob = b''
            for im in images:
                blob += bytes(-len(blob) % 512)      # keep each image block-aligned like binman does
                n = [k for k, _ in im[1]]
                if 'data-position' in n: setprop(im, 'data-position', struct.pack('>I', base + len(blob)))
                else: setprop(im, 'data-offset', struct.pack('>I', len(blob)))
                setprop(im, 'data-size', struct.pack('>I', len(data[im[0]])))
                for h in im[2]:
                    algo = (prop(h, 'algo') or b'')[:-1]
                    if algo == b'sha256': setprop(h, 'value', hashlib.sha256(data[im[0]]).digest())
                    elif algo == b'crc32': setprop(h, 'value', struct.pack('>I', zlib.crc32(data[im[0]])))
                    elif algo: raise SystemExit('hash %s is not handled' % algo.decode())
                blob += data[im[0]]
            return blob
        layout(0); hdr = build(root, cpu); base = (len(hdr) + 511) & ~511
        blob = layout(base); hdr = build(root, cpu)
        assert (len(hdr) + 511) & ~511 == base
        # data-offset counts from the end of the header rounded up to 4 bytes; pad the header so both agree
        hdr = hdr[:4] + struct.pack('>I', base) + hdr[8:] + bytes(base - len(hdr))
        fitlen = (len(hdr) + len(blob) + 63) & ~63
        spl = bytearray(d[:off])
        # The SPL moves the FIT to its load address before using it and has the FIT's position and size built in
        # (binman symbols, size first). Without the new size it would move only the old length. The position is
        # stored as an address: the offset in this file plus the address the second stage is loaded to
        # (0x40000000). The mask drops bits 31:28, so the search does not depend on that load address.
        pos = [i for i in range(0, off - 15, 4) if struct.unpack_from('<Q', spl, i + 8)[0] & 0xffffffff0fffffff == off
               and oldlen <= struct.unpack_from('<Q', spl, i)[0] < oldlen + 4096]
        if len(pos) != 1: raise SystemExit('FIT size not found in the SPL (%d matches)' % len(pos))
        struct.pack_into('<Q', spl, pos[0], fitlen)
        out = bytes(spl) + hdr + blob
        out += bytes(-(len(out) + 2) % 4096)
        # End with the CRC-16 of everything before it: the boot ROM's own check then comes out as zero and it
        # skips its slow verification of the upload (as the original image does).
        out += struct.pack('>H', crc16(out)) if crc16(d) == 0 else b'\0\0'
        with open(a[5], 'wb') as f: f.write(out)
        print('%s: %d bytes, FIT %#x bytes (was %#x)' % (a[5], len(out), fitlen, oldlen))


if __name__ == '__main__': main()
