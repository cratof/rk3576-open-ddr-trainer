#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
# mk-memtest-initrd.sh BASE_RAMDISK OUT [AUTO_MINUTES]
#
# Builds the initrd of the memory-test RAM image (`make linux-memtest`) from the initrd of a Linux installer
# (BASE_RAMDISK, a zstd-compressed cpio archive taken from a falcon loader with tools/fit.py): its BusyBox
# system without the installer programs, plus:
#   - stress-ng and an SSH server with the libraries they need. They are copied once from a Linux running on
#     the board, over ssh to the host SSH_HOST of tools/bench.py, and kept as memtest-progs.tar next to OUT.
#   - /usr/bin/memtest [MINUTES]: stress-ng memory test with verification; prints "MEMTEST PASS" or "MEMTEST FAIL"
#   - a root shell on the serial console; SSH for root with the build machine's public key only. Wired network
#     interfaces use DHCP and the addresses are printed on the console.
#   - a USB network gadget (NCM, device 169.254.100.1 and fe80::1). macOS does not attach to it yet.
# With AUTO_MINUTES > 0 the test starts by itself at boot.
#
# Needs python3, tar, cpio and zstd. The archive itself is written by the Python part at the end, so GNU and
# BSD versions of tar and cpio both do.
set -e -o pipefail
here=$(cd "$(dirname "$0")" && pwd)
base=$1; out=$2; auto=${3:-0}
[ -f "$base" ] && [ -n "$out" ] || { echo "usage: $0 BASE_RAMDISK OUT [AUTO_MINUTES]"; exit 1; }
key=
for k in ~/.ssh/id_ed25519.pub ~/.ssh/id_rsa.pub; do
	if [ -f "$k" ]; then key=$k; break; fi
done
[ -n "$key" ] || { echo 'no SSH public key in ~/.ssh'; exit 1; }
work=$(mktemp -d); o=$work/o
trap 'rm -rf "$work"' EXIT
mkdir -p "$o/etc/ssh" "$o/etc/init.d" "$o/usr/bin" "$o/usr/lib" "$o/root" "$o/run" "$o/var/empty"

# Programs and their libraries from the running system. tar -h stores the files behind the library symlinks.
progs='/usr/bin/stress-ng /usr/sbin/sshd /usr/bin/ssh-keygen /usr/lib/openssh/sshd-auth /usr/lib/openssh/sshd-session /usr/lib/openssh/sftp-server'
cache=$(dirname "$out")/memtest-progs.tar      # kept, so that the running system is needed only once
if [ ! -s "$cache" ]; then
	host=$(python3 "$here/bench.py" setting SSH_HOST)
	ssh -o ConnectTimeout=5 "$host" "set -e; libs=\$(for p in $progs; do ldd \$p; done | awk '\$3 ~ /^\\// {print \$3}' | sort -u); tar -chf - $progs /lib/ld-linux-aarch64.so.1 \$libs 2>/dev/null" > "$cache.tmp" \
		|| { rm -f "$cache.tmp"; echo "could not copy the programs over ssh from $host (a Linux running on the board)"; exit 1; }
	mv "$cache.tmp" "$cache"
fi
tar -xf "$cache" -C "$o"
[ -f "$o/usr/bin/stress-ng" ] && [ -f "$o/lib/aarch64-linux-gnu/libc.so.6" ] || { echo "$cache does not hold the programs: delete it to copy them again"; exit 1; }
ln -s /lib/aarch64-linux-gnu "$o/usr/lib/aarch64-linux-gnu"

cp "$key" "$o/etc/ssh/authorized_keys"
cat > "$o/etc/ssh/sshd_config" <<'EOF'
PermitRootLogin prohibit-password
PasswordAuthentication no
UsePAM no
StrictModes no
AuthorizedKeysFile /etc/ssh/authorized_keys
HostKey /etc/ssh/ssh_host_ed25519_key
Subsystem sftp /usr/lib/openssh/sftp-server
EOF
cat > "$o/etc/passwd" <<'EOF'
root:x:0:0:root:/root:/bin/sh
daemon:x:1:1:daemon:/usr/sbin:/bin/false
sshd:x:74:74:sshd:/run/sshd:/bin/false
nobody:x:65534:65534:nobody:/home:/bin/false
EOF
cat > "$o/etc/shadow" <<'EOF'
root:*:::::::
daemon:*:::::::
sshd:*:::::::
nobody:*:::::::
EOF
echo memtest > "$o/etc/hostname"
echo "$auto" > "$o/etc/memtest.auto"

cat > "$o/etc/inittab" <<'EOF'
# Memory-test RAM image (BusyBox init)
::sysinit:/bin/mount -t proc  proc  /proc
::sysinit:/bin/mount -t sysfs sysfs /sys
::sysinit:/bin/mkdir -p /dev/pts /dev/shm /run
::sysinit:/bin/mount -t devpts devpts /dev/pts
::sysinit:/etc/init.d/rcS
::once:/usr/bin/memtest-auto
console::respawn:-/bin/sh
::ctrlaltdel:/sbin/reboot
::shutdown:/etc/init.d/rcK
EOF

cat > "$o/etc/init.d/S45usbnet" <<'EOF'
#!/bin/sh
# USB network gadget (NCM) on the first USB device controller
[ "$1" = start ] || exit 0
mount -t configfs none /sys/kernel/config 2>/dev/null
g=/sys/kernel/config/usb_gadget/memtest
udc=$(ls /sys/class/udc 2>/dev/null | head -1)
if [ -z "$udc" ] || ! mkdir -p $g 2>/dev/null; then echo "usbnet: no USB gadget support or controller"; exit 0; fi
echo 0x1d6b > $g/idVendor; echo 0x0104 > $g/idProduct
mkdir -p $g/strings/0x409 $g/configs/c.1/strings/0x409 $g/functions/ncm.usb0
echo "open-ddr-trainer" > $g/strings/0x409/manufacturer
echo "Memory test" > $g/strings/0x409/product
echo NCM > $g/configs/c.1/strings/0x409/configuration
echo 02:00:00:00:00:01 > $g/functions/ncm.usb0/dev_addr
echo 02:00:00:00:00:02 > $g/functions/ncm.usb0/host_addr
ln -s $g/functions/ncm.usb0 $g/configs/c.1/
echo "$udc" > $g/UDC
i=$(cat $g/functions/ncm.usb0/ifname)
ip link set "$i" up
ip addr add 169.254.100.1/16 dev "$i"
ip -6 addr add fe80::1/64 dev "$i" 2>/dev/null
echo "usbnet: $i on $udc, fe80::1 and 169.254.100.1"
EOF

cat > "$o/etc/init.d/S50sshd" <<'EOF'
#!/bin/sh
[ "$1" = start ] || exit 0
mkdir -p /run/sshd
[ -f /etc/ssh/ssh_host_ed25519_key ] || ssh-keygen -q -t ed25519 -N '' -f /etc/ssh/ssh_host_ed25519_key
/usr/sbin/sshd && echo "sshd: started"
EOF

cat > "$o/usr/bin/memtest" <<'EOF'
#!/bin/sh
# memtest [MINUTES]: memory stress test with verification over 80 % of the RAM
min=${1:-10}
mb=$(awk '/MemTotal/ {print int($2 / 1024)}' /proc/meminfo)
n=$(nproc)
say() { echo "$*"; [ -t 1 ] || echo "$*" > /dev/console; }
say "MEMTEST START: $mb MB, $n CPUs, $min min"
dmesg -c > /dev/null 2>&1
stress-ng --vm "$n" --vm-bytes 80% --vm-method all --verify --vm-keep -t "${min}m" --metrics-brief > /tmp/memtest.log 2>&1
rc=$?
bad=$(dmesg | grep -ciE 'oops|segfault|out of memory|bad page|hardware error|SError|Unable to handle')
tail -6 /tmp/memtest.log
if [ $rc = 0 ] && [ "$bad" = 0 ] && grep -q 'failed: 0' /tmp/memtest.log; then say "MEMTEST PASS: $mb MB, $min min"
else say "MEMTEST FAIL: stress-ng exit $rc, $bad kernel messages, log in /tmp/memtest.log"; exit 1; fi
EOF

cat > "$o/usr/bin/memtest-auto" <<'EOF'
#!/bin/sh
min=$(cat /etc/memtest.auto 2>/dev/null)
i=0; while [ $i -lt 8 ] && ! ip -4 addr show scope global | grep -v 169.254 | grep -q inet; do sleep 1; i=$((i + 1)); done
addr=$(ip -4 addr show scope global | awk '/inet / {sub("/.*", "", $2); printf "%s ", $2}')
echo "memtest image ready: $(awk '/MemTotal/ {print int($2 / 1024)}' /proc/meminfo) MB, ssh root@ one of: $addr" > /dev/console
[ "${min:-0}" -gt 0 ] && exec /usr/bin/memtest "$min" > /dev/console 2>&1
EOF

chmod 755 "$o"/etc/init.d/S45usbnet "$o"/etc/init.d/S50sshd "$o"/usr/bin/memtest "$o"/usr/bin/memtest-auto
chmod 700 "$o/root"; chmod 600 "$o/etc/shadow"

# One archive: the entries of the base, then our files. The kernel unpacks an initrd in order, so where both
# have a file ours replaces the base's. Base entries are copied as they are, with their owners and the device
# node; our files are owned by root.
#
# Every base entry with "installer" in its name is left out: the base is the initrd of an installer, and
# this image must never be able to start an installation, even if something here goes wrong. The check
# after the archive is written lists it with cpio and stops if such a name is still there.
zstd -q -dc "$base" > "$work/base.cpio"
python3 - "$work/base.cpio" "$o" "$work/all.cpio" installer <<'EOF'
# Writes a cpio archive in the "newc" format, which the kernel expects: per entry a header of the magic
# 070701 and 13 fields of 8 hex digits, the name with a NUL, and the data, each padded to a multiple of 4.
import os, stat, sys
base, tree, out, leave_out = sys.argv[1:5]
FIELDS = ('ino', 'mode', 'uid', 'gid', 'nlink', 'mtime', 'size', 'major', 'minor', 'rmajor', 'rminor', 'namesize', 'check')


def pad(b):
    return b + b'\0' * (-len(b) % 4)


def entry(name, mode, ino=0, nlink=1, mtime=0, data=b''):
    """One archive entry, owned by root (uid and gid stay 0)."""
    h = dict.fromkeys(FIELDS, 0)
    h.update(ino=ino, mode=mode, nlink=nlink, mtime=mtime, size=len(data), namesize=len(name) + 1)
    return pad(b'070701' + b''.join(b'%08X' % h[k] for k in FIELDS) + name.encode() + b'\0') + pad(data)


with open(base, 'rb') as f:
    old = f.read()
# The entries of the base, byte for byte, up to its end mark
archive, pos, last_ino = [], 0, 0
while True:
    if old[pos:pos + 6] not in (b'070701', b'070702'):
        sys.exit('%s: no newc cpio header at offset %d' % (base, pos))
    h = dict(zip(FIELDS, (int(old[pos + 6 + 8 * i:pos + 14 + 8 * i], 16) for i in range(13))))
    name = old[pos + 110:pos + 110 + h['namesize'] - 1].decode()
    data_at = pos + len(pad(old[pos:pos + 110 + h['namesize']]))
    end = data_at + len(pad(old[data_at:data_at + h['size']]))
    if name == 'TRAILER!!!':
        break
    if leave_out not in name:
        archive.append(old[pos:end])
    elif h['nlink'] > 1 and stat.S_ISREG(h['mode']):
        sys.exit('%s: %s has hard links, which this script cannot remove' % (base, name))
    last_ino = max(last_ino, h['ino'])
    pos = end
if old[end:].strip(b'\0'):
    sys.exit('%s: data after the end of the archive' % base)

# Our files, every folder before what is in it
for folder, dirs, files in os.walk(tree):
    dirs.sort()
    for n in sorted(dirs + files):
        path = os.path.join(folder, n)
        st = os.lstat(path)
        last_ino += 1
        more = dict(ino=last_ino, mtime=int(st.st_mtime))
        if stat.S_ISLNK(st.st_mode):
            more.update(data=os.readlink(path).encode())
        elif stat.S_ISREG(st.st_mode):
            with open(path, 'rb') as f:
                more.update(data=f.read())
        elif stat.S_ISDIR(st.st_mode):
            more.update(nlink=2)
        else:
            sys.exit('%s: not a file, folder or link' % path)
        archive.append(entry(os.path.relpath(path, tree), st.st_mode, **more))
archive.append(entry('TRAILER!!!', 0))
with open(out, 'wb') as f:
    f.write(b''.join(archive))
    f.write(b'\0' * (-f.tell() % 512))
EOF
cpio -it < "$work/all.cpio" > "$work/names" 2> /dev/null || { echo 'cpio cannot read the new archive'; exit 1; }
if grep -q installer "$work/names"; then echo 'installer still in the image'; exit 1; fi
zstd -q -19 -T0 "$work/all.cpio" -o "$out" -f
echo "$out: $(wc -c < "$out") bytes, auto test $auto min"
