#!/usr/bin/env python3
"""
Cross-check tools/ay_host.py against the firmware C code: capture the bytes
ay_host.py would send for `demo` / `play` (frame mode and --timed mode, no real
time pacing), pipe them through device_sim (the firmware's parser, command
handler, ring and engine on the PC), and check there are no protocol errors.

    python3 py_compat_test.py [song.ym ...]
"""
import importlib.util
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("ay_host", os.path.join(HERE, "..", "tools", "ay_host.py"))
ay = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ay)


class CaptureLink(ay.Link):
    """Link that records bytes instead of using a serial port."""
    def __init__(self, *a, **k):
        self.out = bytearray()
        self.parser = ay.ReplyParser()

    def send(self, cmd, payload=b""):
        self.out += ay.encode(cmd, payload)

    def ping(self, timeout=0.5):
        self.send(ay.CMD_PING)
        return None

    def close(self):
        CaptureLink.last = bytes(self.out)


class Args:
    pass


def run(song_name, timed, sim, tmp):
    ay.Link = CaptureLink
    ay.Pacer.wait_next = lambda self: None          # no real-time pacing
    a = Args()
    a.port, a.baud, a.loop, a.timed, a.verbose = "capture", 921600, False, timed, False
    a.chip, a.clock, a.stereo, a.master = None, 0, "abc", 255
    if song_name == "demo":
        a.chip = "ay"
        ay.cmd_play(a, ay.demo_song())
        song = ay.demo_song()
    else:
        a.file = song_name
        ay.cmd_play(a)
        song = ay.load_ym(song_name)
    stream = CaptureLink.last
    wav = os.path.join(tmp, os.path.basename(song_name) + (".timed" if timed else "") + ".wav")
    r = subprocess.run([sim, wav, str(44100 // song.rate)], input=stream, capture_output=True, check=True)
    kv = dict(x.split("=") for x in r.stdout.decode().split())
    errs = sum(int(kv[k]) for k in ("err_crc", "err_len", "err_cmd", "err_ring_full"))
    # frames: reset + config + N frames (or N timed commands) + pings + final reset
    ok = errs == 0 and int(kv["frames_ok"]) >= len(song.frames)
    if not timed:
        ok = ok and int(kv["err_late"]) == 0
    print("%-28s %-6s bytes=%7d %s -> %s" % (os.path.basename(song_name), "timed" if timed else "frame",
                                              len(stream), r.stdout.decode().strip(), "OK" if ok else "FAIL"))
    return ok


def main():
    sim = os.path.join(HERE, "device_sim")
    songs = ["demo"] + sys.argv[1:]
    ok = True
    with tempfile.TemporaryDirectory() as tmp:
        for s in songs:
            for timed in (False, True):
                ok &= run(s, timed, sim, tmp)
    print("python <-> C protocol compatibility:", "OK" if ok else "FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
