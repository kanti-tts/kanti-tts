#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Send a sentence to Kanti on an ESP32-C3 and hear it on this computer.

  python3 listen.py "Your coffee is ready."     writes kanti.wav and plays it
  python3 listen.py --test 3                    the first 3 sentences of test/sentences.txt, every sample checked against the desktop build
  python3 listen.py --test 50                   all of them, about 13 minutes on a board

Needs Python 3.9 or newer and pyserial, which comes with esptool."""
import argparse, json, pathlib, shutil, struct, subprocess, sys, time, wave, zlib

try:
    import serial, serial.tools.list_ports
except ImportError:
    sys.exit("pyserial is missing. Install it with: python3 -m pip install esptool")

REPO = pathlib.Path(__file__).resolve().parents[2]
RATE = 24000
USB_CHIPS = {0x303A: "the USB port of the ESP32-C3", 0x10C4: "CP210x", 0x1A86: "CH340", 0x0403: "FTDI"}


class Damaged(Exception): pass


def find_port():
    found = [p for p in serial.tools.list_ports.comports() if p.vid in USB_CHIPS]
    if len(found) == 1: return found[0].device
    for p in found: print(f"  {p.device}  {USB_CHIPS[p.vid]}", file=sys.stderr)
    sys.exit("More than one board found. Choose one with --port" if found else "No board found. Use a USB cable that carries data, or name the port with --port")


class Board:
    def __init__(self, port):
        self.buf = b""
        self.s = serial.serial_for_url(port, baudrate=115200, timeout=0.05, do_not_open=True)
        self.s.dtr, self.s.rts = True, False        # RTS goes down first and DTR second. The other order can restart the board
        self.s.open()
        try: self.s.dtr = False
        except OSError: pass                        # some ports have no such line
        end = time.time() + 30
        while time.time() < end:                    # opening the port can restart the board, so ask until it answers
            self.s.write(b"\n")
            for kind, data in self.frames(0.5):
                if kind == "R":
                    self.about = json.loads(data)
                    while any(True for _ in self.frames(0.3)): pass     # answers to the earlier questions
                    return
        sys.exit("The board does not answer. Is this program on it?")

    def frames(self, quiet):
        """Whole frames with a right checksum, until nothing comes for so many seconds."""
        end = time.time() + quiet
        while time.time() < end:
            new = self.s.read(4096)
            if new: self.buf += new; end = time.time() + quiet
            while True:
                at = self.buf.find(b"\xa5KT\x5a")
                if at < 0: self.buf = self.buf[-3:]; break
                self.buf = self.buf[at:]
                if len(self.buf) < 7: break
                n = struct.unpack_from("<H", self.buf, 5)[0]
                if n > 1600: self.buf = self.buf[4:]; continue
                if len(self.buf) < n + 11: break
                body, crc = self.buf[4:7 + n], struct.unpack_from("<I", self.buf, 7 + n)[0]
                if zlib.crc32(body) != crc: self.buf = self.buf[4:]; continue
                self.buf = self.buf[n + 11:]
                yield chr(body[0]), body[3:]

    def say(self, text):
        """The samples as bytes and what the board says about them. Raises Damaged if anything was lost on the way."""
        raw = text.encode()
        if len(raw) > 512 or b"\n" in raw or not raw.strip(): sys.exit("The text must be one line of 1 to 512 characters")
        self.s.write(raw + b"\n")
        pcm, heard = bytearray(), None
        for kind, data in self.frames(20):
            if kind == "S": heard = data
            elif kind == "A":
                if struct.unpack_from("<I", data)[0] * 2 != len(pcm): raise Damaged("a piece of the sound is missing")
                pcm += data[4:]
            elif kind == "P":
                p = json.loads(data)
                if sys.stdout.isatty(): print(f"  {p['ms'] / 1000:.0f} s, {100 * p['done'] // max(p['of'], 1)}%", end="\r", flush=True)
            elif kind == "E" and heard is not None: sys.exit("The board says: " + data.decode())
            elif kind == "E": print("  board: " + data.decode(), file=sys.stderr)       # about the sentence before this one
            elif kind == "L": print("  board: " + data.decode(errors="replace").strip(), file=sys.stderr)
            elif kind == "D":
                d = json.loads(data)
                if heard != raw: raise Damaged("the board got another text")
                if d["samples"] * 2 != len(pcm) or d["checksum"] != checksum(pcm): raise Damaged("the sound is not what the board sent")
                return bytes(pcm), d
        raise Damaged("the board stopped answering")


def checksum(pcm):
    h = 2166136261
    for b in pcm: h = (h ^ b) * 16777619 & 0xFFFFFFFF
    return h


def twice(board, text):
    try: return board.say(text)
    except Damaged as e:
        print(f"  {e}. Once more", file=sys.stderr)
        while any(True for _ in board.frames(3)): pass
        return board.say(text)


def play(path):
    if sys.platform == "win32":
        import winsound
        return winsound.PlaySound(str(path), winsound.SND_FILENAME)
    for player in (["afplay"], ["aplay", "-q"], ["paplay"]):
        if shutil.which(player[0]): return subprocess.run([*player, str(path)])
    print(f"Open {path} to hear it")


def test(board, count):
    lines = (REPO / "test/sentences.txt").read_text().splitlines()[:count]
    want = (REPO / "test/expected.txt").read_text().splitlines()
    good = work = sound = most = 0
    for i, line in enumerate(lines):
        pcm, d = twice(board, line)
        same = f"{i + 1} {len(pcm) // 2} {checksum(pcm)}" == want[i]
        good += same; work += d["ms"] / 1000; sound += len(pcm) / 2 / RATE; most = max(most, d["ram_most_used"])
        print(f"{i + 1:2} {'same' if same else 'DIFFERENT'}  {len(pcm) / 2 / RATE:5.2f} s of sound, {d['ms'] / 1000:6.2f} s of work", flush=True)
    print(f"{good} of {len(lines)} sentences match the desktop build, sample for sample")
    print(f"{work / sound:.1f} s of work for each second of sound. RAM: {most:,} bytes at most")
    return good != len(lines)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("text", nargs="?", default="Hello, I am Kanti.")
    a.add_argument("--port", help="the serial port, if it is not found by itself")
    a.add_argument("--out", default="kanti.wav", help="where the WAV goes (default: kanti.wav)")
    a.add_argument("--no-play", action="store_true", help="only write the WAV")
    a.add_argument("--test", type=int, metavar="N", help="check the first N of the 50 test sentences")
    a = a.parse_args()
    board = Board(a.port or find_port())
    if a.test: return test(board, a.test)
    print("The chip needs about 6 seconds for each second of speech.")
    try: pcm, d = twice(board, a.text)
    except Damaged as e: sys.exit(f"No sound: {e}. Try another cable or port")
    with wave.open(a.out, "wb") as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE); w.writeframes(pcm)
    print(f"{a.out}: {len(pcm) / 2 / RATE:.2f} s of speech, made in {d['ms'] / 1000:.2f} s")
    if board.about["speaker"]:
        for kind, data in board.frames(len(pcm) / 2 / RATE + 2):
            if kind == "E": sys.exit("The board says: " + data.decode())
    elif not a.no_play: play(a.out)


if __name__ == "__main__":
    try: sys.exit(main())
    except Damaged as e: sys.exit(f"Stopped: {e}. Try another cable or port")
    except serial.SerialException as e: sys.exit(f"The port does not work: {e}")
