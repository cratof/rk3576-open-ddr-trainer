# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Hands-free control of the test bench, for the tools that need hardware.

run.py, lab.py, wtrace.py and the other bench tools import this module. It provides:
  maskrom()   a fresh Maskrom session: CPU power is cut and restored with the Maskrom strap
  Uart        records the CPU console (UART0) in the background
  Ocd         OpenOCD on core 0 over SWD, driven through its Tcl port
  upload()    rkdeveloptool sending a loader into RAM
Only RAM is written. Nothing here writes storage, OTP or the flash of a power controller.

How power is switched depends on the board. The setting BOARD selects one of two back ends:
  '8gb'     the 8 GB board: its power controller takes commands on a serial console (the CTRL_ settings).
            A Linux that answers over SSH is shut down cleanly before power is cut.
  'rock4d'  Radxa ROCK 4D, or any board with relays on its power input and across its Maskrom button: one
            command of the bench does the whole sequence (the RELAY_ settings). It is refused while the board
            answers ping.

Settings. Every name in the block below can be set in tools/bench_local.py, which git ignores, or in another
file named by the environment variable BENCH_LOCAL (for a second bench on the same host).
tools/bench_local.example.py explains each one. Device names, addresses and paths of a bench belong there
and not in this file.

  python3 tools/bench.py                 list the settings in effect
  python3 tools/bench.py setting NAME    print one setting (the shell scripts use this)
"""
import glob, os, re, runpy, select, signal, socket, subprocess, sys, tempfile, termios, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))

# ---- Settings and their defaults ----
BOARD = None                        # '8gb' or 'rock4d': the power back end, see above
UART_DEV = None                     # serial device of the CPU console; may be a pattern that matches one device
UART_BAUD = 1500000                 # rate of the boot ROM, the trainer and Linux on that console
RKDEVELOPTOOL = 'rkdeveloptool'     # program name or path
OPENOCD = 'openocd'                 # program name or path; 0.12.0 is too old for the RK3576 (docs/bench.md)
OCD_CFG = os.path.join(HERE, 'maskrom-core0.cfg')   # OpenOCD configuration: one file or a list of files
OCD_TCL_PORT = 6666                 # Tcl port the tools give that OpenOCD; another value for a second bench on the host
SSH_HOST = 'dut'                    # ssh destination of the Linux installed on the board
RUNS_DIR = os.path.join(os.path.dirname(HERE), 'runs')   # the record of every run goes into a new folder here
# BOARD = '8gb': the console of the board's power controller
CTRL_DEV = None                     # its serial device; may be a pattern that matches one device
CTRL_STATUS_CMD = None              # command that asks what the CPU is doing
CTRL_STATUS_RE = None               # its reply while the CPU has power; group 1 is the name of the mode
CTRL_OFF_RE = None                  # its reply while the CPU has no power
CTRL_OFF_CMD = None                 # command that cuts CPU power
CTRL_MASKROM_CMD = None             # command that powers the CPU with the Maskrom strap
CTRL_MASKROM_MODE = None            # the mode CTRL_STATUS_CMD reports after it
CTRL_BOOT_CMD = None                # command for a normal power-on (boot from storage)
CTRL_BOOT_MODE = None               # the mode CTRL_STATUS_CMD reports after it
# BOARD = 'rock4d': relays
RELAY_MASKROM_CMD = None            # command that cuts power and restores it with the Maskrom button held:
                                    # a list of arguments, or one string for the shell
RELAY_DIR = None                    # folder to run it in; None: the current one
PING_HOST = None                    # address of the board's Linux: no power cut while it answers ping.
                                    # '' switches the check off; None (not set) refuses
SETTINGS = [name for name in list(globals()) if name.isupper() and name != 'HERE']


def _load_settings():
    """Run the settings file and take over its upper-case names. Returns its path, or None without a file."""
    path = os.environ.get('BENCH_LOCAL') or os.path.join(HERE, 'bench_local.py')
    if not os.path.exists(path):
        if os.environ.get('BENCH_LOCAL'):
            raise SystemExit('BENCH_LOCAL names %s, which does not exist' % path)
        return None
    for name, value in runpy.run_path(path).items():
        if name.startswith('_') or not name.isupper():
            continue                # the file's own helpers and imports
        if name not in SETTINGS:
            raise SystemExit('%s: %s is not a setting (tools/bench_local.example.py lists them)' % (path, name))
        globals()[name] = value
    return path


SETTINGS_FILE = _load_settings()

# Where a 0x471 payload returns to: the address the boot ROM's call leaves in x30. The tools stop core 0 there
# with a breakpoint. It is the pc and the x30 that run.py records at the return, on the ROCK 4D and on the
# 8 GB board alike (the boot ROM is part of the SoC).
ROM_RETURN = 0x1dc8


def log(*words):
    print(time.strftime('%T'), *words, flush=True)


def _need(*names):
    """Stop with a clear message when one of these settings has no value."""
    missing = [n for n in names if globals()[n] is None]
    if missing:
        raise SystemExit('not set: %s (needed with BOARD = %r; see tools/bench_local.example.py)'
                         % (', '.join(missing), BOARD))


def run_dir(label):
    """Create and return a new folder RUNS_DIR/<date>-<time>-<label> for the files of one run."""
    d = os.path.join(RUNS_DIR, time.strftime('%Y%m%d-%H%M%S-') + label)
    os.makedirs(d)
    return d


# ---- Serial ports ----

def _device(setting):
    """Path of the serial device a setting names. A pattern (*, ?, [) must match exactly one device."""
    value = globals()[setting]
    if not value:
        raise SystemExit('%s is not set (see tools/bench_local.example.py)' % setting)
    if not any(c in value for c in '*?['):
        return value
    found = glob.glob(value)
    if len(found) != 1:
        raise SystemExit('%s = %r should match one device, found %s' % (setting, value, found))
    return found[0]


def open_serial(path, baud=None):
    """Open a serial device for raw 8-bit data, without flow control, non-blocking. Returns the descriptor."""
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attr = termios.tcgetattr(fd)                # [iflag, oflag, cflag, lflag, ispeed, ospeed, cc]
    attr[0] = attr[1] = attr[3] = 0             # no translation of input or output, no echo, no line editing
    attr[2] = attr[2] & termios.HUPCL | termios.CS8 | termios.CREAD | termios.CLOCAL
    attr[6][termios.VMIN], attr[6][termios.VTIME] = 1, 0
    # macOS has no constant for 1500000 baud. The serial ports of a USB debug probe work without the rate;
    # a plain USB serial adapter needs it.
    if baud and hasattr(termios, 'B%d' % baud):
        attr[4] = attr[5] = getattr(termios, 'B%d' % baud)
    termios.tcsetattr(fd, termios.TCSANOW, attr)
    return fd


def uart_dev():
    """Path of the CPU console device."""
    return _device('UART_DEV')


class Uart(threading.Thread):
    """Records the CPU console in the background, from its creation until close().

    buf holds every byte received so far. close() also writes it to `path` if one was given.
    """

    def __init__(self, path=None):
        super().__init__(daemon=True)
        self.fd = open_serial(uart_dev(), UART_BAUD)
        self.buf = bytearray()
        self.path = path
        self.stop = False
        self.start()

    def run(self):
        while not self.stop:
            if select.select([self.fd], [], [], .05)[0]:
                try:
                    self.buf += os.read(self.fd, 65536)
                except BlockingIOError:
                    pass

    def text(self):
        return bytes(self.buf).decode('latin1')

    def wait_for(self, pattern, timeout):
        """Wait until the console text contains the regular expression. False on a timeout."""
        deadline = time.time() + timeout
        while time.time() < deadline:
            if re.search(pattern, self.text()):
                return True
            time.sleep(.05)
        return False

    def close(self):
        self.stop = True
        self.join()
        os.close(self.fd)
        if self.path:
            with open(self.path, 'wb') as f:
                f.write(self.buf)


# ---- rkdeveloptool ----

def in_maskrom():
    """True when rkdeveloptool lists a device in Maskrom mode."""
    # rkdeveloptool writes a log/ folder into its working directory: run it in the temp folder
    r = subprocess.run([RKDEVELOPTOOL, 'ld'], capture_output=True, text=True, cwd=tempfile.gettempdir())
    return 'Maskrom' in r.stdout


def upload(loader, cwd, **popen_args):
    """Start `rkdeveloptool db LOADER`, which hands the loader to the boot ROM, and return the process.

    The boot ROM runs the loader's first stage as soon as it has it, so the upload goes on while the tools
    watch that stage. cwd is where rkdeveloptool leaves its log/ folder. Its output is dropped unless
    popen_args say otherwise.
    """
    popen_args.setdefault('stdout', subprocess.DEVNULL)
    popen_args.setdefault('stderr', subprocess.DEVNULL)
    return subprocess.Popen([RKDEVELOPTOOL, 'db', os.path.abspath(loader)], cwd=cwd, **popen_args)


# ---- The Linux installed on the board ----

def ssh(cmd, timeout=6):
    """Run a command on the board's Linux. Returns the finished process, or None when ssh hangs."""
    try:
        return subprocess.run(['ssh', '-o', 'ConnectTimeout=3', '-o', 'BatchMode=yes', SSH_HOST, cmd],
                              capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        return None


def linux_answers():
    r = ssh('true')
    return r is not None and r.returncode == 0


# ---- Power back end '8gb': a power controller with a command console ----

def ctrl(*commands, wait=1.0):
    """Send commands to the power controller's console and return everything it printed, as plain text."""
    fd = open_serial(_device('CTRL_DEV'))
    try:
        def read_for(seconds):
            data = b''
            deadline = time.time() + seconds
            while time.time() < deadline:
                if select.select([fd], [], [], .05)[0]:
                    try:
                        data += os.read(fd, 65536)
                    except BlockingIOError:
                        pass
            return data
        out = read_for(.4)                      # what the console prints when the port is opened
        for c in commands:
            os.write(fd, c.encode() + b'\r')
            out += read_for(wait)
    finally:
        os.close(fd)
    return re.sub(r'\x1b\[[0-9;?]*[A-Za-z]', '', out.decode('utf8', 'replace')).replace('\r', '')


def ctrl_mode():
    """What the power controller says about the CPU: None when it has no power, else the name of the mode.

    A reply that matches neither CTRL_STATUS_RE nor CTRL_OFF_RE (controller busy, wrong port, late answer)
    is asked for once more and then ends the run: "cannot tell" must never be taken for "off".
    """
    _need('CTRL_STATUS_CMD', 'CTRL_STATUS_RE', 'CTRL_OFF_RE')
    for _ in range(2):
        reply = ctrl(CTRL_STATUS_CMD)
        on = list(re.finditer(CTRL_STATUS_RE, reply))
        off = list(re.finditer(CTRL_OFF_RE, reply))
        if on and (not off or on[-1].start() > off[-1].start()):    # the later statement counts
            return on[-1].group(1)
        if off:
            return None
    raise SystemExit('the power controller gave no readable answer to %r: %r' % (CTRL_STATUS_CMD, reply[-200:]))


def cpu_off(uart=None):
    """Cut CPU power through the power controller. A Linux that answers over SSH is shut down cleanly first.

    uart is the caller's running Uart, if it has one (only one reader can have the console).
    """
    _need('CTRL_OFF_CMD', 'CTRL_BOOT_MODE')
    mode = ctrl_mode()
    if mode is None:
        return
    if linux_answers():
        log('Linux is running: clean shutdown')
        console = uart or Uart()
        try:
            ssh('sync; sudo systemctl poweroff', 15)
            # Normally the kernel reports the power-down on the console. If that line is missed, accept SSH
            # staying silent for 15 s after the poweroff command.
            down = console.wait_for(r'reboot: Power down', 45)
            if not down:
                deadline = time.time() + 15
                while time.time() < deadline:
                    if linux_answers():
                        break
                    time.sleep(1)
                else:
                    down = True
        finally:
            if uart is None:
                console.close()
        if not down:
            raise SystemExit('Linux did not power down in 60 s; CPU left on')
        time.sleep(1)
    elif mode == CTRL_BOOT_MODE:
        # Linux may be booting or hung, with its root filesystem mounted: cutting power is the user's call
        raise SystemExit('the board was powered on normally (%s) but SSH does not answer; not cutting power' % mode)
    ctrl(CTRL_OFF_CMD)
    if ctrl_mode() is not None:
        raise SystemExit('the power controller did not switch the CPU off')


def _maskrom_ctrl(uart):
    _need('CTRL_MASKROM_CMD', 'CTRL_MASKROM_MODE')
    cpu_off(uart)
    ctrl(CTRL_MASKROM_CMD)
    # A refused command would leave an older Maskrom session in place, which must not pass for a fresh one
    mode = ctrl_mode()
    if mode != CTRL_MASKROM_MODE:
        raise SystemExit('the power controller did not start Maskrom mode (it reports %s)' % (mode or 'CPU off'))


def normal_boot(wait_ssh=90):
    """Power the CPU on normally and wait for the installed Linux. Returns its uptime in seconds."""
    if BOARD != '8gb':
        raise SystemExit("a normal power-on is only implemented for BOARD = '8gb'")
    _need('CTRL_BOOT_CMD')
    cpu_off()
    ctrl(CTRL_BOOT_CMD)
    deadline = time.time() + wait_ssh
    while time.time() < deadline:
        r = ssh('cat /proc/uptime')
        if r is not None and r.returncode == 0:
            return float(r.stdout.split()[0])
        time.sleep(2)
    raise SystemExit('SSH did not answer %d s after the power-on' % wait_ssh)


# ---- Power back end 'rock4d': relays switched by a command of the bench ----

def _maskrom_relay():
    _need('RELAY_MASKROM_CMD')
    # The relays cut power without asking. A board that is already in Maskrom mode runs no Linux; otherwise
    # a Linux that answers on the network has to be shut down by its user first.
    if not in_maskrom():
        if PING_HOST is None:
            raise SystemExit("PING_HOST is not set: give the address of the board's Linux, so that power is "
                             "not cut under it, or '' to go without this check")
        if PING_HOST and subprocess.run(['ping', '-c1', '-W1', PING_HOST], capture_output=True).returncode == 0:
            raise SystemExit('the board answers ping: shut Linux down first')
    r = subprocess.run(RELAY_MASKROM_CMD, shell=isinstance(RELAY_MASKROM_CMD, str), cwd=RELAY_DIR,
                       capture_output=True, text=True, timeout=60)
    if r.returncode:
        raise SystemExit('the relay command failed (%d): %s' % (r.returncode, (r.stdout + r.stderr).strip()[-300:]))


# ---- Maskrom entry, for both back ends ----

def maskrom(uart=None):
    """Fresh Maskrom session: CPU power is cut and restored with the Maskrom strap.

    uart is the caller's running Uart, if it has one: the '8gb' back end watches it while Linux shuts down.
    """
    if BOARD == '8gb':
        _maskrom_ctrl(uart)
    elif BOARD == 'rock4d':
        _maskrom_relay()
    else:
        raise SystemExit("BOARD is %r: set it to '8gb' or 'rock4d' (see tools/bench_local.example.py)" % (BOARD,))
    deadline = time.time() + 15
    while time.time() < deadline:
        if in_maskrom():
            return
        time.sleep(.2)
    raise SystemExit('no Maskrom device 15 s after the power-on with the Maskrom strap')


# ---- OpenOCD ----

class Ocd:
    """OpenOCD on core 0 over SWD, driven through its Tcl port.

    Ocd(logpath) starts an OpenOCD and stops it again in close(). Ocd(attach=True) connects to one that
    `run.py --keep` left running; close() then only drops the connection and shutdown() ends that OpenOCD.
    A call ocd('command') runs one OpenOCD command and returns its output. timeout is the longest wait for
    one answer, in seconds.
    """

    def __init__(self, logpath=None, attach=False, timeout=30):
        self.proc = self.logf = self.sock = None
        if attach:
            try:
                self.sock = socket.create_connection(('localhost', OCD_TCL_PORT), 5)
            except OSError:
                raise SystemExit('no OpenOCD on port %d: start one with run.py --keep' % OCD_TCL_PORT)
            self.sock.settimeout(timeout)
            return
        # A second OpenOCD could not open the port, and connecting to a foreign one would drive another board
        try:
            socket.create_connection(('localhost', OCD_TCL_PORT), 1).close()
        except OSError:
            pass
        else:
            raise SystemExit('port %d is in use, by an OpenOCD of `run.py --keep` (end it with lab.stop()) or '
                             'by one for another board (then set OCD_TCL_PORT): not starting a second one'
                             % OCD_TCL_PORT)
        try:
            self._start(logpath)
            self.sock.settimeout(timeout)
        except BaseException:
            self.close()            # nothing may stay behind: a leftover OpenOCD blocks the next run
            raise

    def _start(self, logpath):
        configs = [OCD_CFG] if isinstance(OCD_CFG, str) else list(OCD_CFG)
        # The tools talk to OpenOCD over its Tcl port only. Its telnet and gdb ports stay closed, so that a
        # second OpenOCD on the host (another bench, with another OCD_TCL_PORT) does not fail on them.
        ports = ['tcl port %d' % OCD_TCL_PORT, 'telnet port disabled', 'gdb port disabled']
        command = [OPENOCD] + [word for c in ports for word in ('-c', c)] + [word for c in configs for word in ('-f', c)]
        self.logf = open(logpath or os.devnull, 'w')
        # For a moment after Maskrom entry SWD does not answer and OpenOCD exits at once: start it again
        deadline = time.time() + 30
        while True:
            # Its own session, so that Ctrl-C in the terminal does not reach an OpenOCD that is to stay
            self.proc = subprocess.Popen(command, stdout=self.logf, stderr=self.logf, start_new_session=True)
            time.sleep(1.0)
            if self.proc.poll() is None:
                break
            if time.time() > deadline:
                raise SystemExit('OpenOCD cannot connect, see %s' % logpath)
        # It may need a little longer to open its Tcl port
        deadline = time.time() + 5
        while True:
            try:
                self.sock = socket.create_connection(('localhost', OCD_TCL_PORT), 5)
                return
            except OSError as e:
                if self.proc.poll() is not None or time.time() > deadline:
                    raise SystemExit('no connection to OpenOCD on port %d (%s), see %s' % (OCD_TCL_PORT, e, logpath))
                time.sleep(.2)

    def __call__(self, command):
        # Tcl RPC of OpenOCD: command and answer both end with the byte 0x1a
        self.sock.sendall(command.encode() + b'\x1a')
        answer = b''
        while not answer.endswith(b'\x1a'):
            data = self.sock.recv(65536)
            if not data:
                raise RuntimeError('OpenOCD closed the connection')
            answer += data
        return answer[:-1].decode('latin1').strip()

    def rd(self, addr, count=1, width=32):
        """Read memory through the halted core: a list of `count` values of `width` bits."""
        return [int(x, 0) for x in self('read_memory %#x %d %d' % (addr, width, count)).split()]

    def wr(self, addr, value, width=32):
        return self('write_memory %#x %d {%#x}' % (addr, width, value))

    def regs(self, names):
        """Read core registers: {name: value}."""
        words = self('get_reg {' + ' '.join(names) + '}').split()
        return {words[i]: int(words[i + 1], 0) for i in range(0, len(words), 2)}

    def set_regs(self, values):
        """Write core registers from {name: value}."""
        self('set_reg {' + ' '.join('%s %#x' % kv for kv in values.items()) + '}')

    def state(self):
        return self('core0 curstate')

    def halt(self, timeout=3):
        self('halt')
        return self.wait_halt(timeout)

    def wait_halt(self, timeout):
        """Wait until core 0 is halted (breakpoint, watchpoint or halt request). False on a timeout."""
        deadline = time.time() + timeout
        while time.time() < deadline:
            if self.state() == 'halted':
                return True
            time.sleep(.02)
        return False

    def detach(self):
        """Drop the connection and leave the OpenOCD that was started running. Returns its process id."""
        pid = self.proc.pid
        self.sock.close()
        self.logf.close()
        self.proc = self.logf = self.sock = None
        return pid

    def shutdown(self):
        """Tell the OpenOCD at the other end to exit: the way to end one that `run.py --keep` left."""
        try:
            self.sock.settimeout(5)
            self.sock.sendall(b'shutdown\x1a')
            while self.sock.recv(65536):        # until it closes the connection
                pass
        except OSError:
            pass
        self.close()

    def close(self):
        """Drop the connection and stop the OpenOCD this object started, if any."""
        if self.sock:
            try:
                self.sock.close()
            except OSError:
                pass
        if self.proc and self.proc.poll() is None:
            # OPENOCD may be a wrapper script: signal the session it was started in, not only its first process
            self._signal(signal.SIGTERM)
            try:
                self.proc.wait(5)
            except subprocess.TimeoutExpired:
                self._signal(signal.SIGKILL)
                self.proc.wait()
        if self.logf:
            self.logf.close()

    def _signal(self, sig):
        try:
            os.killpg(self.proc.pid, sig)
        except OSError:
            self.proc.send_signal(sig)


def main():
    if len(sys.argv) == 1:
        print('settings file:', SETTINGS_FILE or 'none, defaults only')
        for name in SETTINGS:
            print('%-18s %r' % (name, globals()[name]))
    elif len(sys.argv) == 3 and sys.argv[1] == 'setting' and sys.argv[2] in SETTINGS:
        value = globals()[sys.argv[2]]
        print('' if value is None else value)
    else:
        raise SystemExit(__doc__)


if __name__ == '__main__':
    main()
