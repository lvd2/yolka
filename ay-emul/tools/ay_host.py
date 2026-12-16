#!/usr/bin/env python3
"""
ay_host.py: PC tool for the ESP32 AY-3-8910 emulator (through a USB-UART adapter).

    ay_host.py -p /dev/ttyUSB0 ping
    ay_host.py -p /dev/ttyUSB0 tone A 440 [--volume 15] [--seconds 3]
    ay_host.py -p /dev/ttyUSB0 play song.ym [--loop] [--timed] [--chip ay|ym]
    ay_host.py -p /dev/ttyUSB0 demo             # built-in demo tune, no file needed
    ay_host.py -p /dev/ttyUSB0 regs             # interactive register poke
    ay_host.py export-c song.ym song.h          # register dump for the STM32 player
    ay_host.py export-c demo demo_song.h
    ay_host.py info song.ym                     # show YM header, no serial port needed

Needs Python 3.8+ and pyserial (pip install pyserial).
YM files: YM2!, YM3!, YM3b, YM4!, YM5!, YM6!, raw or LHA-compressed (-lh5-, as
they are usually distributed). LHA is decoded in pure Python. If a file uses
another LHA method, unpack it first: `lha x file.ym` or `7z x file.ym`.
"""

import argparse
import math
import struct
import sys
import time

PROTO_SYNC = 0xAA
MAX_PAYLOAD = 64

CMD_WRITE_REGS = 0x01
CMD_WRITE_REGS_AT = 0x02
CMD_FRAME = 0x03
CMD_RESET = 0x04
CMD_CONFIG = 0x05
CMD_PING = 0x06
CMD_STATUS = 0x86

CHIPS = {"ay": 0, "ym": 1}
STEREO = {"abc": 0, "acb": 1, "mono": 2}
CHANNELS = {"A": 0, "B": 1, "C": 2}
STATUS_LEN = 56

DEFAULT_CLOCK = 1773400
DEFAULT_RATE = 44100

# Valid register widths, as on the chip (the device masks them too).
REG_MASK = [0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F, 0xFF,
            0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F, 0xFF, 0xFF]


# --------------------------------------------------------------------------- protocol

def crc8(data, crc=0):
    """CRC-8, poly 0x07, init 0x00 (CRC-8/SMBUS). crc8(b'123456789') == 0xF4."""
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = ((crc << 1) ^ 0x07) & 0xFF if crc & 0x80 else (crc << 1) & 0xFF
    return crc


def encode(cmd, payload=b""):
    payload = bytes(payload)
    if len(payload) > MAX_PAYLOAD:
        raise ValueError("payload longer than 64 bytes")
    body = bytes([cmd, len(payload)]) + payload
    return bytes([PROTO_SYNC]) + body + bytes([crc8(body)])


class ReplyParser:
    """Byte-wise parser for device replies, with resync (only accepts STATUS frames)."""

    def __init__(self):
        self.buf = bytearray()
        self.bad_crc = 0

    def feed(self, data):
        """Returns a list of (cmd, payload) for every complete, valid frame."""
        self.buf += data
        out = []
        while True:
            i = self.buf.find(PROTO_SYNC)
            if i < 0:
                self.buf.clear()
                return out
            del self.buf[:i]
            if len(self.buf) < 3:
                return out
            cmd, ln = self.buf[1], self.buf[2]
            if cmd != CMD_STATUS or ln > MAX_PAYLOAD or ln < STATUS_LEN:
                del self.buf[:1]           # false sync: rescan from the next byte
                continue
            if len(self.buf) < ln + 4:
                return out
            frame = bytes(self.buf[:ln + 4])
            if crc8(frame[1:3 + ln]) == frame[3 + ln]:
                out.append((cmd, frame[3:3 + ln]))
                del self.buf[:ln + 4]
            else:
                self.bad_crc += 1
                del self.buf[:1]


STATUS_FIELDS = [
    ("proto_version", "B"), ("fw_major", "B"), ("fw_minor", "B"), ("fw_patch", "B"),
    ("sample_rate_hz", "I"), ("measured_rate_centihz", "I"),
    ("err_crc", "I"), ("err_len", "I"), ("err_cmd", "I"), ("err_uart", "I"),
    ("err_ring_full", "I"), ("err_late", "I"), ("err_dac", "I"), ("frames_ok", "I"),
    ("ring_fill", "H"), ("ring_size", "H"), ("clock_hz", "I"),
    ("chip", "B"), ("stereo", "B"), ("master_volume", "B"), ("flags", "B"),
]
STATUS_STRUCT = struct.Struct("<" + "".join(f for _, f in STATUS_FIELDS))
assert STATUS_STRUCT.size == STATUS_LEN


def decode_status(payload):
    return dict(zip([n for n, _ in STATUS_FIELDS], STATUS_STRUCT.unpack_from(payload)))


def pairs_bytes(pairs):
    out = bytearray()
    for reg, val in pairs:
        if not 0 <= reg <= 15:
            raise ValueError("register %d out of range" % reg)
        out += bytes([reg, val & 0xFF])
    return bytes(out)


class Link:
    """Sender for the binary protocol over a serial port."""

    def __init__(self, port, baud, timeout=0.05):
        try:
            import serial  # pyserial
        except ImportError:
            sys.exit("pyserial is missing: pip install pyserial")
        self.ser = serial.Serial(port, baud, timeout=timeout, write_timeout=2)
        self.parser = ReplyParser()
        time.sleep(0.05)
        self.ser.reset_input_buffer()

    def close(self):
        self.ser.flush()
        self.ser.close()

    def send(self, cmd, payload=b""):
        self.ser.write(encode(cmd, payload))

    def reset(self):
        self.send(CMD_RESET)

    def config(self, clock_hz, chip=0, stereo=0, volume=255):
        self.send(CMD_CONFIG, struct.pack("<IBBB", int(clock_hz), chip, stereo, volume))

    def write_regs(self, pairs):
        pairs = list(pairs)
        for i in range(0, len(pairs), 32):
            self.send(CMD_WRITE_REGS, pairs_bytes(pairs[i:i + 32]))

    def write_regs_at(self, delay, pairs):
        """Delta timeline: delay (samples) after the previous timestamped write."""
        pairs = list(pairs)
        if not 0 <= delay <= 0xFFFF:
            raise ValueError("delay must be 0..65535 samples")
        first = True
        while first or pairs:
            chunk, pairs = pairs[:31], pairs[31:]
            self.send(CMD_WRITE_REGS_AT, struct.pack("<H", delay if first else 0) + pairs_bytes(chunk))
            first = False

    def frame(self, regs14, r13_written):
        regs = bytes(v & 0xFF for v in regs14[:14])
        self.send(CMD_FRAME, regs + bytes([1 if r13_written else 0]))

    def ping(self, timeout=0.5):
        self.ser.reset_input_buffer()
        self.send(CMD_PING)
        end = time.perf_counter() + timeout
        while time.perf_counter() < end:
            data = self.ser.read(256)
            if data:
                for cmd, payload in self.parser.feed(data):
                    if cmd == CMD_STATUS:
                        return decode_status(payload)
        return None


def print_status(st):
    if st is None:
        print("no reply (check wiring: PC TX -> ESP32 GPIO16, PC RX <- GPIO17, GND; and the baud rate)")
        return False
    meas = st["measured_rate_centihz"] / 100.0
    flags = []
    if st["flags"] & 1:
        flags.append("DAC mono")
    if st["flags"] & 2:
        flags.append("AY-3-8912")
    if st["flags"] & 4:
        flags.append("noise shaping")
    if st["flags"] & 8:
        flags.append("TPDF dither")
    chip = {0: "AY", 1: "YM"}.get(st["chip"], "?")
    stereo = {0: "ABC", 1: "ACB", 2: "mono"}.get(st["stereo"], "?")
    print("firmware      %d.%d.%d (protocol %d)" % (st["fw_major"], st["fw_minor"], st["fw_patch"], st["proto_version"]))
    if meas:
        ppm = (meas - st["sample_rate_hz"]) / st["sample_rate_hz"] * 1e6
        print("sample rate   %d Hz target, %.2f Hz measured (%+.0f ppm)" % (st["sample_rate_hz"], meas, ppm))
    else:
        print("sample rate   %d Hz target, not measured yet" % st["sample_rate_hz"])
    print("chip          %s, %d Hz clock, stereo %s, volume %d" % (chip, st["clock_hz"], stereo, st["master_volume"]))
    print("options       %s" % (", ".join(flags) or "-"))
    print("frames ok     %d" % st["frames_ok"])
    print("errors        crc %d, len %d, cmd %d, uart %d, ring full %d, late %d, dac %d" % (
        st["err_crc"], st["err_len"], st["err_cmd"], st["err_uart"], st["err_ring_full"],
        st["err_late"], st["err_dac"]))
    print("ring          %d / %d events" % (st["ring_fill"], st["ring_size"]))
    return True


# --------------------------------------------------------------------------- LHA (-lh5-)

class _Bits:
    """MSB-first bit reader; returns zeros past the end (as LHA decoders do)."""

    __slots__ = ("data", "pos", "acc", "n")

    def __init__(self, data):
        self.data, self.pos, self.acc, self.n = data, 0, 0, 0

    def get(self, k):
        if k == 0:
            return 0
        while self.n < k:
            b = self.data[self.pos] if self.pos < len(self.data) else 0
            self.pos += 1
            self.acc = ((self.acc << 8) | b) & 0xFFFFFFFF
            self.n += 8
        self.n -= k
        return (self.acc >> self.n) & ((1 << k) - 1)


def _huff(lengths):
    """Canonical Huffman decoder (same code assignment as LHA's make_table)."""
    table = {}
    code = 0
    maxlen = max(lengths) if lengths else 0
    for length in range(1, maxlen + 1):
        for sym, l in enumerate(lengths):
            if l == length:
                table[(length << 16) | code] = sym
                code += 1
        code <<= 1
    return table


def _decode(bits, dec):
    if dec[0] == "const":
        return dec[1]
    table = dec[1]
    code = 0
    for length in range(1, 17):
        code = (code << 1) | bits.get(1)
        sym = table.get((length << 16) | code)
        if sym is not None:
            return sym
    raise ValueError("LH5: bad Huffman code")


def _read_pt_len(bits, nn, nbit, i_special):
    n = bits.get(nbit)
    if n == 0:
        return ("const", bits.get(nbit))
    if n > nn:
        raise ValueError("LH5: bad table size")
    lens = [0] * nn
    i = 0
    while i < n:
        c = bits.get(3)
        if c == 7:
            while bits.get(1):
                c += 1
        lens[i] = c
        i += 1
        if i == i_special:
            for _ in range(bits.get(2)):
                if i < nn:
                    lens[i] = 0
                    i += 1
    return ("table", _huff(lens))


def _read_c_len(bits, pt):
    NC, CBIT = 510, 9
    n = bits.get(CBIT)
    if n == 0:
        return ("const", bits.get(CBIT))
    if n > NC:
        raise ValueError("LH5: bad literal table size")
    lens = [0] * NC
    i = 0
    while i < n:
        c = _decode(bits, pt)
        if c <= 2:
            if c == 0:
                run = 1
            elif c == 1:
                run = bits.get(4) + 3
            else:
                run = bits.get(CBIT) + 20
            for _ in range(run):
                if i < NC:
                    lens[i] = 0
                    i += 1
        else:
            lens[i] = c - 2
            i += 1
    return ("table", _huff(lens))


def lh5_decode(src, orig_size):
    """Decompress LHA -lh5- data (8 KB window, static Huffman blocks)."""
    NT, TBIT, NP, PBIT = 19, 5, 14, 4
    bits = _Bits(src)
    out = bytearray()
    while len(out) < orig_size:
        blocksize = bits.get(16)
        if blocksize == 0:
            raise ValueError("LH5: empty block (corrupt data?)")
        pt = _read_pt_len(bits, NT, TBIT, 3)
        c_dec = _read_c_len(bits, pt)
        p_dec = _read_pt_len(bits, NP, PBIT, -1)
        for _ in range(blocksize):
            c = _decode(bits, c_dec)
            if c < 256:
                out.append(c)
            else:
                length = c - 256 + 3
                j = _decode(bits, p_dec)
                if j:
                    j = (1 << (j - 1)) + bits.get(j - 1)
                start = len(out) - j - 1
                if start < 0:
                    raise ValueError("LH5: match before start of data")
                for k in range(length):
                    out.append(out[start + k])
            if len(out) >= orig_size:
                break
    return bytes(out[:orig_size])


def lha_unpack_first(data):
    """Return the first member of an LHA archive (levels 0, 1, 2; methods lh0, lh5)."""
    if len(data) < 24 or data[2:4] != b"-l" or data[6:7] != b"-":
        raise ValueError("not an LHA archive")
    method = data[2:7]
    level = data[20]
    comp, orig = struct.unpack_from("<II", data, 7)
    if level == 0:
        start = data[0] + 2
    elif level == 1:
        start = data[0] + 2
        nxt = struct.unpack_from("<H", data, start - 2)[0]
        while nxt:                                  # extended headers count in comp
            start += nxt
            comp -= nxt
            nxt = struct.unpack_from("<H", data, start - 2)[0]
    elif level == 2:
        start = struct.unpack_from("<H", data, 0)[0]
    else:
        raise ValueError("LHA header level %d not supported" % level)
    body = data[start:start + comp]
    if method in (b"-lh0-", b"-lz4-"):
        return body[:orig]
    if method == b"-lh5-":
        return lh5_decode(body, orig)
    raise ValueError("LHA method %s not supported here: unpack it with `lha x` or `7z x` first"
                     % method.decode("ascii", "replace"))


# --------------------------------------------------------------------------- YM files

class Song:
    def __init__(self, frames, clock, rate, loop=0, title="", author="", comment="", fmt=""):
        self.frames = frames          # list of 14-byte bytes; R13 = 0xFF means "not written"
        self.clock = clock
        self.rate = rate
        self.loop = loop
        self.title, self.author, self.comment, self.fmt = title, author, comment, fmt


def _cstr(data, pos):
    end = data.index(b"\0", pos)
    return data[pos:end].decode("latin-1"), end + 1


def load_ym(path):
    data = open(path, "rb").read()
    if len(data) > 7 and data[2:4] == b"-l" and data[6:7] == b"-":
        data = lha_unpack_first(data)
    magic = data[:4]

    if magic in (b"YM2!", b"YM3!", b"YM3b"):
        body = data[4:]
        loop = 0
        if magic == b"YM3b":
            loop = struct.unpack_from("<I", body, len(body) - 4)[0]
            body = body[:-4]
        n = len(body) // 14
        frames = [bytes(body[r * n + f] for r in range(14)) for f in range(n)]
        return Song(frames, 2000000, 50, loop if loop < n else 0, fmt=magic.decode())

    if magic in (b"YM4!", b"YM5!", b"YM6!"):
        if data[4:12] != b"LeOnArD!":
            raise ValueError("bad YM header")
        nframes, attrs, ndrums = struct.unpack_from(">IIH", data, 12)
        pos = 22
        if magic == b"YM4!":
            clock, rate = 2000000, 50
            loop = struct.unpack_from(">I", data, pos)[0]
            pos += 4
        else:
            clock, rate, loop, extra = struct.unpack_from(">IHIH", data, pos)
            pos += 12 + extra
        for _ in range(ndrums):
            size = struct.unpack_from(">I", data, pos)[0]
            pos += 4 + size
        title, pos = _cstr(data, pos)
        author, pos = _cstr(data, pos)
        comment, pos = _cstr(data, pos)
        regs = data[pos:pos + 16 * nframes]
        if len(regs) < 16 * nframes:
            raise ValueError("YM file truncated")
        if attrs & 1:   # interleaved: all frames of R0, then all of R1, ...
            frames = [bytes(regs[r * nframes + f] for r in range(14)) for f in range(nframes)]
        else:
            frames = [bytes(regs[f * 16:f * 16 + 14]) for f in range(nframes)]
        return Song(frames, clock, rate or 50, loop if loop < nframes else 0,
                    title, author, comment, magic.decode())

    raise ValueError("unknown file format %r (YM2/3/3b/4/5/6 supported)" % magic)


def frame_regs(raw):
    """Mask a stored frame for sending. YM5/6 special-effect bits (digidrum, SID,
    sync-buzzer) live in high bits of R1/R3/R5/R6/R8-R10 and are dropped:
    those effects are not emulated. Returns (regs14, r13_written)."""
    regs = [raw[i] & REG_MASK[i] for i in range(14)]
    r13_written = raw[13] != 0xFF
    if not r13_written:
        regs[13] = 0
    return regs, r13_written


# --------------------------------------------------------------------------- demo tune

def demo_song(clock=DEFAULT_CLOCK, rate=50):
    """A short tune: lead on A, envelope bass on B, noise drums on C (about 15 s)."""
    def period(midi):
        f = 440.0 * 2 ** ((midi - 69) / 12.0)
        return max(1, min(4095, int(round(clock / (16.0 * f)))))

    lead = [72, 76, 79, 76, 74, 77, 81, 77, 72, 76, 79, 84, 83, 79, 74, 71]
    bass = [36, 36, 41, 41, 43, 43, 36, 43]
    frames = []
    step = 6                                    # frames per 16th note (125 BPM-ish)
    for bar in range(4):
        for s in range(32):
            note = lead[(s // 2) % 16] + (12 if bar == 3 and s >= 16 else 0)
            for k in range(step):
                t = len(frames)
                r = [0] * 14
                a = period(note + (0, 4, 7)[(t // 2) % 3] * (1 if bar >= 2 else 0))
                r[0], r[1] = a & 0xFF, a >> 8
                b = period(bass[(s // 4) % 8])
                r[2], r[3] = b & 0xFF, b >> 8
                c = period(96)
                r[4], r[5] = c & 0xFF, c >> 8
                drum = (s % 4 == 0 and k < 3) or (s % 8 == 4 and k < 2)
                r[6] = 6 if s % 8 == 4 else 20
                r[7] = 0x38 & ~(0x20 if drum else 0)      # tones A,B,C on; noise on C for drums
                r[8] = max(0, 13 - k)                     # plucked lead
                r[9] = 0x10                               # bass uses the envelope
                r[10] = (12 - 3 * k) if drum else 0
                ep = int(round(clock / (256.0 * 440.0 * 2 ** ((bass[(s // 4) % 8] - 69) / 12.0))))
                ep = max(1, min(0xFFFF, ep))
                r[11], r[12] = ep & 0xFF, ep >> 8
                r[13] = 0x0E if (k == 0 and s % 4 == 0) else 0xFF   # restart envelope per beat
                frames.append(bytes(r))
    # end with silence
    frames.append(bytes([0] * 7 + [0x3F] + [0] * 5 + [0xFF]))
    return Song(frames, clock, rate, 0, "ay_host demo", "ay_host.py", "", "demo")


def load_song(name):
    return demo_song() if name == "demo" else load_ym(name)


# --------------------------------------------------------------------------- timing

class Pacer:
    """Paces events with perf_counter: sleeps until 1.5 ms before, then spins."""

    def __init__(self, interval):
        self.interval = interval
        self.t0 = time.perf_counter()
        self.n = 0

    def wait_next(self):
        target = self.t0 + self.n * self.interval
        self.n += 1
        while True:
            now = time.perf_counter()
            left = target - now
            if left <= 0:
                if left < -0.25:            # far behind (e.g. machine stalled): resync, don't burst
                    self.t0 = now - (self.n - 1) * self.interval
                return
            if left > 0.002:
                time.sleep(left - 0.0015)


# --------------------------------------------------------------------------- commands

def cmd_ping(args):
    link = Link(args.port, args.baud)
    ok = print_status(link.ping())
    link.close()
    return 0 if ok else 1


def cmd_tone(args):
    ch = CHANNELS[args.channel.upper()]
    per = int(round(args.clock / (16.0 * args.freq)))
    per = max(1, min(4095, per))
    actual = args.clock / (16.0 * per)
    print("channel %s: period %d -> %.3f Hz (asked %.3f Hz, %+.1f cents)" % (
        args.channel.upper(), per, actual, args.freq, 1200 * math.log2(actual / args.freq)))
    link = Link(args.port, args.baud)
    link.reset()
    link.config(args.clock, CHIPS[args.chip], STEREO[args.stereo], args.master)
    mixer = 0x3F & ~(1 << ch)                          # only this channel's tone on
    link.write_regs([(2 * ch, per & 0xFF), (2 * ch + 1, per >> 8), (7, mixer), (8 + ch, args.volume & 0x0F)])
    try:
        if args.seconds > 0:
            time.sleep(args.seconds)
        else:
            print("playing, Ctrl-C to stop")
            while True:
                time.sleep(1)
    except KeyboardInterrupt:
        pass
    link.write_regs([(8 + ch, 0)])
    link.close()
    return 0


def cmd_play(args, song=None):
    song = song or load_song(args.file)
    chip = CHIPS[args.chip] if args.chip else (0 if song.fmt == "demo" else 1)
    clock = args.clock or song.clock
    print("%s: %s%s%s, %d frames @ %d Hz (%.1f s), clock %d Hz, loop at %d" % (
        song.fmt, song.title or "-", " / " if song.author else "", song.author,
        len(song.frames), song.rate, len(song.frames) / song.rate, clock, song.loop))
    link = Link(args.port, args.baud)
    st = link.ping()
    rate = st["sample_rate_hz"] if st else DEFAULT_RATE
    if st is None:
        print("warning: no PING reply; continuing anyway")
    link.reset()
    link.config(clock, chip, STEREO[args.stereo], args.master)
    time.sleep(0.02)

    pacer = Pacer(1.0 / song.rate)
    samples_per_frame = rate / float(song.rate)
    frac = 0.0
    i = 0
    first = True
    try:
        while True:
            regs, r13 = frame_regs(song.frames[i])
            pacer.wait_next()
            if args.timed:
                # Exact device-side timing: each frame is due samples_per_frame after
                # the previous one, whatever the USB/OS jitter.
                frac += 0.0 if first else samples_per_frame
                delay = int(frac)
                frac -= delay
                pairs = [(r, regs[r]) for r in range(13)] + ([(13, regs[13])] if r13 else [])
                link.write_regs_at(delay, pairs)
                first = False
            else:
                link.frame(regs, r13)
            i += 1
            if i >= len(song.frames):
                if not args.loop:
                    break
                i = song.loop
            if args.verbose and i % (song.rate * 5) == 0:
                st = link.ping(0.1)
                if st:
                    print("  frame %d: ring %d/%d, late %d, ring_full %d, dac %d" % (
                        i, st["ring_fill"], st["ring_size"], st["err_late"], st["err_ring_full"], st["err_dac"]))
    except KeyboardInterrupt:
        print("stopped")
    if args.timed:
        time.sleep(0.1)                                 # let the queued lead play out
    link.reset()                                        # device fades out
    st = link.ping()
    if st:
        print("errors: crc %d, len %d, cmd %d, uart %d, ring full %d, late %d, dac %d" % (
            st["err_crc"], st["err_len"], st["err_cmd"], st["err_uart"], st["err_ring_full"],
            st["err_late"], st["err_dac"]))
    link.close()
    return 0


def cmd_demo(args):
    args.chip = args.chip or "ay"
    return cmd_play(args, demo_song(args.clock or DEFAULT_CLOCK))


REGS_HELP = """commands:
  <reg> <value>     write a register, e.g. "7 0x3e", "r8 15", "R0=0xFC"
  tone <A|B|C> <Hz> set a channel's period for that frequency
  reset | ping | show | help | quit
values may be decimal, 0x.. hex or 0b.. binary"""


def cmd_regs(args):
    link = Link(args.port, args.baud)
    link.config(args.clock, CHIPS[args.chip or "ay"], STEREO[args.stereo], args.master)
    shadow = [0] * 16
    shadow[7] = 0xFF
    print(REGS_HELP)
    while True:
        try:
            line = input("ay> ").strip()
        except (EOFError, KeyboardInterrupt):
            print()
            break
        if not line:
            continue
        words = line.replace("=", " ").replace(",", " ").split()
        w0 = words[0].lower()
        try:
            if w0 in ("q", "quit", "exit"):
                break
            if w0 in ("h", "help", "?"):
                print(REGS_HELP)
            elif w0 == "reset":
                link.reset()
                shadow = [0] * 16
                shadow[7] = 0xFF
            elif w0 == "ping":
                print_status(link.ping())
            elif w0 == "show":
                print(" ".join("R%d=%02X" % (i, v) for i, v in enumerate(shadow)))
            elif w0 == "tone" and len(words) == 3:
                ch = CHANNELS[words[1].upper()]
                per = max(1, min(4095, int(round(args.clock / (16.0 * float(words[2]))))))
                link.write_regs([(2 * ch, per & 0xFF), (2 * ch + 1, per >> 8)])
                shadow[2 * ch], shadow[2 * ch + 1] = per & 0xFF, per >> 8
                print("period %d" % per)
            elif len(words) == 2:
                reg = int(w0.lstrip("r"), 0)
                val = int(words[1], 0)
                if not (0 <= reg <= 15 and 0 <= val <= 255):
                    raise ValueError("register 0..15, value 0..255")
                link.write_regs([(reg, val)])
                shadow[reg] = val & REG_MASK[reg]
                if val & ~REG_MASK[reg]:
                    print("note: R%d keeps only bits 0x%02X -> %d" % (reg, REG_MASK[reg], shadow[reg]))
            else:
                print("? (help for commands)")
        except (ValueError, KeyError) as e:
            print("error:", e)
    link.close()
    return 0


def cmd_export_c(args):
    song = load_song(args.file)
    frames = song.frames
    if args.max_frames and len(frames) > args.max_frames:
        frames = frames[:args.max_frames]
    loop = song.loop if song.loop < len(frames) else 0
    lines = [
        "/* Generated by ay_host.py export-c from %s */" % args.file,
        "/* %s - %s */" % (song.title.replace("*/", ""), song.author.replace("*/", "")),
        "/* 14 bytes per frame: R0..R13. R13 = 0xFF means R13 not written in this frame. */",
        "#pragma once",
        "#include <stdint.h>",
        "",
        "#define AY_DEMO_SONG_CLOCK      %du" % song.clock,
        "#define AY_DEMO_SONG_RATE_HZ    %du" % song.rate,
        "#define AY_DEMO_SONG_FRAMES     %du" % len(frames),
        "#define AY_DEMO_SONG_LOOP_FRAME %du" % loop,
        "",
        "static const uint8_t ay_demo_song[AY_DEMO_SONG_FRAMES][14] = {",
    ]
    for f in frames:
        regs = [f[i] & REG_MASK[i] for i in range(13)] + [f[13] if f[13] == 0xFF else f[13] & 0x0F]
        lines.append("    {" + ", ".join("0x%02X" % v for v in regs) + "},")
    lines.append("};")
    with open(args.out, "w") as fh:
        fh.write("\n".join(lines) + "\n")
    print("wrote %s: %d frames (%d bytes of flash), clock %d Hz, %d Hz, loop %d" % (
        args.out, len(frames), 14 * len(frames), song.clock, song.rate, loop))
    return 0


def cmd_info(args):
    song = load_song(args.file)
    print("format  %s" % song.fmt)
    print("title   %s" % song.title)
    print("author  %s" % song.author)
    print("comment %s" % song.comment)
    print("frames  %d @ %d Hz = %.1f s, loop at %d" % (len(song.frames), song.rate, len(song.frames) / song.rate, song.loop))
    print("clock   %d Hz" % song.clock)
    r13 = sum(1 for f in song.frames if f[13] != 0xFF)
    print("R13 written in %d frames" % r13)
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description="PC host tool for the ESP32 AY-3-8910 emulator")
    ap.add_argument("-p", "--port", help="serial port, e.g. /dev/ttyUSB0 or COM5")
    ap.add_argument("-b", "--baud", type=int, default=921600, help="baud rate (default 921600)")
    sub = ap.add_subparsers(dest="cmd", required=True)

    def chip_opts(p, clock_default):
        p.add_argument("--clock", type=int, default=clock_default, help="chip clock in Hz")
        p.add_argument("--chip", choices=list(CHIPS), help="ay or ym (play: default ym for .ym files)")
        p.add_argument("--stereo", choices=list(STEREO), default="abc")
        p.add_argument("--master", type=int, default=255, help="master volume 0..255")

    sub.add_parser("ping", help="show device status")

    p = sub.add_parser("tone", help="play a tone on one channel")
    p.add_argument("channel", choices=["A", "B", "C", "a", "b", "c"])
    p.add_argument("freq", type=float)
    p.add_argument("--volume", type=int, default=15)
    p.add_argument("--seconds", type=float, default=0, help="0 = until Ctrl-C")
    chip_opts(p, DEFAULT_CLOCK)

    for name, hlp in (("play", "play a YM file"), ("demo", "play the built-in demo tune")):
        p = sub.add_parser(name, help=hlp)
        if name == "play":
            p.add_argument("file")
        p.add_argument("--loop", action="store_true")
        p.add_argument("--timed", action="store_true",
                       help="use WRITE_REGS_AT (sample-exact on the device, ~50 ms extra latency)")
        p.add_argument("-v", "--verbose", action="store_true", help="ping every 5 s and show the counters")
        chip_opts(p, 0)

    p = sub.add_parser("regs", help="interactive register poke")
    chip_opts(p, DEFAULT_CLOCK)

    p = sub.add_parser("export-c", help="write a C header with a register dump (for the STM32 player)")
    p.add_argument("file", help="YM file, or 'demo'")
    p.add_argument("out")
    p.add_argument("--max-frames", type=int, default=0)

    p = sub.add_parser("info", help="show a YM file's header")
    p.add_argument("file")

    args = ap.parse_args(argv)
    if args.cmd in ("ping", "tone", "play", "demo", "regs") and not args.port:
        ap.error("--port is required for '%s'" % args.cmd)
    handler = {
        "ping": cmd_ping, "tone": cmd_tone, "play": cmd_play, "demo": cmd_demo,
        "regs": cmd_regs, "export-c": cmd_export_c, "info": cmd_info,
    }[args.cmd]
    try:
        return handler(args)
    except (OSError, ValueError) as e:
        print("error:", e, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
