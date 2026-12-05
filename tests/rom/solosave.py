#!/usr/bin/env python3
"""Solo's save file: the online program plays alone, the game saves, the program quits and starts again.

Each run starts the online program in a window (under Xvfb), picks SINGLEPLAYER and NEW GAME on the start screen
and plays an input script at the file select. NEW GAME presses the file select's NEW GAME, and B takes the glove back
to the file select's bars. The script then copies a file with COPY SLOT, and the game writes its EEPROM. The test reads
the save file after each run.

Then Singleplayer's LEVEL SELECT plays a file at Atlantis 1 with a test exit, and the test checks that only that
file's progress and checksum changed, that the vanilla game takes the file, and that a session with no level done
leaves the file as it was. CHEATS writes back the same way. CONTINUE goes on with the file played last, and is gray
before any file was played.

Then the way in and out of solo: NEW GAME starts a new game in the first empty file, with the name the player types.
B on the file select's bars goes back to the start screen, and so does QUIT GAME in the game's pause menu. Solo
makes sound, recorded with SDL's disk audio driver, and the start screen's music plays again after it. The sound
table's recording changes nothing in the game: solo gives the same memory hash with and without --no-sound.

    tests/rom/solosave.py --rom ROM --exe weemitt/build/studio64/weemitt-studio
    tests/rom/solosave.py --rom ROM --exe weemitt/build/studio-windows64/weemitt-studio.exe --wine wine

On Linux the save is the program's own file, eeprom-solo.bin in its folder (XDG_DATA_HOME points at a scratch
folder). Under Wine the test names the file with --save. The runs make their save files in a scratch folder, which
the test deletes at the end. Save files are never committed.
"""
import argparse
import os
import random
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time

SLOT_BASE = 0x1F * 8   # EepromSaveSlots writes the six files at block 0x1F
SLOT_SIZE = 0x1C
CRC_BASE = 0x34 * 8    # EepromSaveCRC writes one checksum a file, then two more
ALL_LEVELS = 0x3FFFFFFF

# Stick moves and button presses, each held a few frames, with time between them for the menu's animation.
A = "8000:0:0"
B = "4000:0:0"
START = "1000:0:0"
DOWN = "0:0:-80"
RIGHT = "0:80:0"
NONE = "0:0:0"


def script(steps):
    lines = ["0:0:0:0"]
    frame = 100
    for s in steps:
        lines.append("%d:%s" % (frame, s))
        lines.append("%d:0:0:0" % (frame + 6))
        frame += 90
    return "\n".join(lines) + "\n", frame + 120


# NEW GAME pressed the file select's NEW GAME: the glove is on the first empty file. B takes it back to the bars, on
# NEW GAME. COPY SLOT is the next row. After it, the glove is on the last file that has a game: file 2 when only
# CHOSIS has one, file 3 when it also has one. A picks that file, and the next file to the right is the copy's.
COPY_NEXT = [NONE, B, DOWN, A, A, RIGHT, A]
# The first empty file, the name AAA (the glove starts on A, and goes to OK after three letters), OK, and the game.
NEW_GAME = [NONE, A, A, A, A, A, A, NONE, NONE]
# B on the first empty file goes back to the bars, and B on the bars goes back to the start screen.
BACK = [NONE, B, NONE, B]
# CONTINUE's file in the hub, then the pause menu's last row, QUIT GAME, and YES.
QUIT = [NONE] * 8 + [START, DOWN, DOWN, DOWN, A, A]


def slot(data, i):
    return data[SLOT_BASE + i * SLOT_SIZE:SLOT_BASE + (i + 1) * SLOT_SIZE]


def is_chosis(s):
    return s[0:3] == b"CHO" and int.from_bytes(s[4:8], "little") == ALL_LEVELS and \
        int.from_bytes(s[8:12], "little") == ALL_LEVELS


def is_empty(s):
    return s[0] == 13


def crc(data):
    """The game's checksum: CRC-32 with polynomial 0x04C11DB7, not reflected, starting at 0."""
    c = 0
    for b in data:
        c ^= b << 24
        for _ in range(8):
            c = ((c << 1) ^ 0x04C11DB7) & 0xFFFFFFFF if c & 0x80000000 else (c << 1) & 0xFFFFFFFF
    return c


def crc_ok(data, i):
    return int.from_bytes(data[CRC_BASE + 4 * i:CRC_BASE + 4 * i + 4], "little") == crc(slot(data, i))


def put_slot(data, i, name, levels, garibs, target, level):
    """File i with a game of its own: a name, some levels, the hub's target and level, and a right checksum."""
    s = bytearray(slot(data, i))
    s[0:3] = name
    s[4:8] = levels.to_bytes(4, "little")
    s[8:12] = garibs.to_bytes(4, "little")
    s[0x12] = target
    s[0x13] = level
    data[SLOT_BASE + i * SLOT_SIZE:SLOT_BASE + (i + 1) * SLOT_SIZE] = s
    data[CRC_BASE + 4 * i:CRC_BASE + 4 * i + 4] = crc(s).to_bytes(4, "little")


def sound_levels(raw):
    """The sound that SDL's disk audio driver wrote (stereo, 16 bits), as the mean absolute value of each second."""
    data = open(raw, "rb").read() if os.path.exists(raw) else b""
    samples = struct.unpack("<%dh" % (len(data) // 2), data[:len(data) // 2 * 2])
    second = 22047 * 2
    return [sum(abs(v) for v in samples[i:i + second]) // second for i in range(0, len(samples) - second + 1, second)]


class Runner:
    def __init__(self, args, work):
        self.args = args
        self.work = work
        self.n = 0
        self.folder = os.path.join(work, "g64coopdx", "Glover")
        self.save = os.path.join(self.folder, "eeprom-solo.bin")

    def script_env(self, steps):
        """An input script with the steps, in the environment's WEEMITT_INPUT_SCRIPT. Returns it and its last frame."""
        text, quit_frames = script(steps)
        path = os.path.join(self.work, "input%d.txt" % self.n)
        with open(path, "w") as f:
            f.write(text)
        return {"WEEMITT_INPUT_SCRIPT": "Z:" + path.replace("/", "\\") if self.args.wine else path}, quit_frames

    def run(self, steps):
        self.n += 1
        extra, quit_frames = self.script_env(steps)
        env, cmd = self.command(dict(extra, G64_LAUNCHER_KEYS="a,a", WEEMITT_QUIT_FRAMES=str(quit_frames)))
        out = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=600)
        log = out.stdout.decode("utf-8", "replace")
        if out.returncode != 0:
            sys.exit("run %d: the program ended with %d\n%s" % (self.n, out.returncode, log[-2000:]))
        if os.path.exists(self.save + ".tmp"):
            sys.exit("run %d: the temporary file is left" % self.n)
        return log

    def command(self, extra, options=()):
        env = dict(os.environ)
        env.update({"XDG_DATA_HOME": self.work, "WEEMITT_WINDOW_SIZE": "640x480", "SDL_AUDIODRIVER": "dummy",
                    "WINEDEBUG": "-all", "G64_LAUNCHER_LOG": "1"})
        env.update(extra)
        cmd = [self.args.exe, "--rom", self.args.rom] + list(options)
        if self.args.wine:
            # Wine's folder for the program is in its prefix: the test names the save file.
            self.save = os.path.join(self.work, "eeprom-solo.bin")
            cmd = [self.args.wine, self.args.exe, "--rom", "Z:" + os.path.abspath(self.args.rom).replace("/", "\\"),
                   "--save", "Z:" + self.save.replace("/", "\\"), "--launcher"] + list(options)
        return env, ["xvfb-run", "-a", "-s", "-screen 0 1024x768x24"] + cmd

    def single(self, keys, extra, steps=None, options=(), linger=0):
        """A game picked with keys on the start screen: Singleplayer's LEVEL SELECT, or solo with an input script of
        steps. The game leaves; once the start screen is back, the program runs linger seconds more and is stopped.
        Returns the program's output."""
        self.n += 1
        if steps is not None:
            extra = dict(extra, **self.script_env(steps)[0])
        env, cmd = self.command(dict(extra, G64_LAUNCHER_KEYS=",".join(["w"] * 40 + keys)), options)
        out_path = os.path.join(self.work, "single%d.out" % self.n)
        with open(out_path, "w") as out:
            proc = subprocess.Popen(cmd, env=env, stdout=out, stderr=subprocess.STDOUT, start_new_session=True)
            end = time.time() + 300
            text = ""
            while time.time() < end and proc.poll() is None:
                time.sleep(0.5)
                with open(out_path, errors="replace") as f:
                    text = f.read()
                if "back to the start screen" in text:
                    time.sleep(linger)
                    break
            try:
                os.killpg(proc.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
            proc.wait(30)
        with open(out_path, errors="replace") as f:
            text = f.read()
        if "back to the start screen" not in text:
            sys.exit("run %d: the single game didn't go back to the start screen\n%s" % (self.n, text[-2000:]))
        return text

    def read(self):
        with open(self.save, "rb") as f:
            data = f.read()
        if len(data) != 512:
            sys.exit("run %d: the save file has %d bytes, not 512" % (self.n, len(data)))
        return bytearray(data)

    def write(self, data):
        with open(self.save, "wb") as f:
            f.write(data)


def check(ok, what):
    print("%s: %s" % ("ok" if ok else "FAILED", what))
    if not ok:
        sys.exit(1)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--rom", default=os.environ.get("GLOVER_ROM"))
    p.add_argument("--exe", required=True)
    p.add_argument("--wine")
    p.add_argument("--keep", action="store_true", help="keep the scratch folder")
    args = p.parse_args()
    if not args.rom or not os.path.exists(args.rom):
        print("solosave: skipped, no ROM (set GLOVER_ROM)")
        return
    work = tempfile.mkdtemp(prefix="solosave-")
    try:
        r = Runner(args, work)

        # 1. No save file yet. File 2 is CHOSIS; its copy in file 3 is the player's progress.
        r.run(COPY_NEXT)
        d = r.read()
        check(is_chosis(slot(d, 1)), "first run: file 2 is CHOSIS on disk")
        check(slot(d, 2) == slot(d, 1), "first run: the copy in file 3 is saved")
        check(is_empty(slot(d, 0)) and all(is_empty(slot(d, i)) for i in (3, 4, 5)), "first run: the others are empty")

        # 2. File 2 on disk becomes an empty file with a right checksum. SOLO fills CHOSIS in its place again, and
        #    file 3 from the first run is still there to copy.
        d[SLOT_BASE + SLOT_SIZE:SLOT_BASE + 2 * SLOT_SIZE] = slot(d, 0)
        d[CRC_BASE + 4:CRC_BASE + 8] = d[CRC_BASE:CRC_BASE + 4]
        r.write(d)
        r.run(COPY_NEXT)
        d2 = r.read()
        check(slot(d2, 2) == slot(d, 2), "second run: file 3 from the first run is kept")
        check(slot(d2, 3) == slot(d, 2), "second run: its copy in file 4 is saved")
        check(is_chosis(slot(d2, 1)), "second run: file 2 is CHOSIS again")

        # 3. A short file that ends before the checksums: they read as zeros and don't match, so every file but
        #    CHOSIS is empty.
        r.write(bytes(d2[:CRC_BASE]))
        log = r.run(COPY_NEXT)
        d3 = r.read()
        check("is short" in log or args.wine, "short file: the log says so")
        check(is_chosis(slot(d3, 1)) and slot(d3, 2) == slot(d3, 1), "short file: CHOSIS and its copy are saved")
        check(all(is_empty(slot(d3, i)) for i in (0, 3, 4, 5)), "short file: the other files are empty")

        # 4. A byte changed in file 3: its checksum is wrong, so it reads as empty and the copy goes into it.
        d3[SLOT_BASE + 2 * SLOT_SIZE + 12] ^= 0x55
        d3[SLOT_BASE + 3 * SLOT_SIZE:SLOT_BASE + 4 * SLOT_SIZE] = slot(d3, 1)
        crc2 = bytes(d3[CRC_BASE + 8:CRC_BASE + 12])
        r.write(d3)
        r.run(COPY_NEXT)
        d4 = r.read()
        check(is_chosis(slot(d4, 2)), "damaged file 3: it read as empty and holds the copy")
        check(is_empty(slot(d4, 3)), "damaged file 4 (no checksum): it read as empty")
        check(bytes(d4[CRC_BASE + 8:CRC_BASE + 12]) == crc2, "damaged file 3: the new checksum is the copy's")

        # 5. Garbage: the cartridge id is wrong, so the game makes a new save at once. The first write of the run
        #    keeps the file as it was, as eeprom-solo.bin.bak.
        rnd = random.Random(64)
        garbage = bytes(rnd.randrange(256) for _ in range(512))
        r.write(garbage)
        r.run([])
        d5 = r.read()
        check(d5[0:4] == d4[0:4], "garbage: the game wrote a new save with its id")
        check(all(is_empty(slot(d5, i)) for i in range(6)), "garbage: every file is empty on disk")
        with open(r.save + ".bak", "rb") as f:
            check(f.read() == garbage, "garbage: the file as it was is kept as eeprom-solo.bin.bak")
        others = [os.path.join(dp, f) for dp, _, fs in os.walk(work) for f in fs
                  if f.startswith("eeprom") and os.path.join(dp, f) not in (r.save, r.save + ".bak")]
        check(not others, "no other save file was written")

        # 6. Singleplayer's LEVEL SELECT writes a file's progress back. File 3 has a game of its own: no levels,
        #    the hub's first part. File 4 is empty. File 3 was played last, so CONTINUE is picked first; two rows down
        #    is LEVEL SELECT, SAVE FILE opens on file 3, and the eleventh level is Atlantis 1 (level 10). The test exit
        #    at frame 200 finishes the level.
        d6 = bytearray(d2)
        put_slot(d6, 2, b"ABC", 0, 0, 1, 1)
        d6[SLOT_BASE + 3 * SLOT_SIZE:SLOT_BASE + 4 * SLOT_SIZE] = slot(d6, 0)
        d6[CRC_BASE + 12:CRC_BASE + 16] = d6[CRC_BASE:CRC_BASE + 4]
        r.write(d6)
        if os.path.exists(r.save + ".bak"):
            os.remove(r.save + ".bak")
        last = os.path.join(os.path.dirname(r.save), "solo-last.txt")
        with open(last, "w") as f:
            f.write("3\n")
        pick = ["a", "w", "w", "w", "down", "down", "a", "w", "w", "w", "a", "w", "w", "w"] + ["down"] * 10 + ["a"]
        log = r.single(pick, {"G64_TEST_EXITS": "10:200:0:3", "G64_TEST_LEAVE": "500"})
        check("level 10, deadline" in log and "singleplayer: level select, save file 3" in log,
              "LEVEL SELECT plays file 3 at Atlantis 1")
        check("save file 3: progress written" in log, "the log says the progress was written")
        d7 = r.read()
        changed = [i for i in range(512) if d7[i] != d6[i]]
        allowed = set(range(SLOT_BASE + 2 * SLOT_SIZE + 4, SLOT_BASE + 2 * SLOT_SIZE + 12)) | \
            {SLOT_BASE + 2 * SLOT_SIZE + 0x12, SLOT_BASE + 2 * SLOT_SIZE + 0x13} | \
            set(range(CRC_BASE + 8, CRC_BASE + 12))
        check(changed and set(changed) <= allowed,
              "only file 3's levels, garibs, hub and checksum changed (%s)" % ", ".join("%03x" % i for i in changed))
        levels = int.from_bytes(slot(d7, 2)[4:8], "little")
        check(levels & (1 << 0) != 0, "file 3 has Atlantis 1 done (levels %08x)" % levels)
        check(crc_ok(d7, 2), "file 3's checksum is the game's")
        with open(r.save + ".bak", "rb") as f:
            check(f.read() == bytes(d6), "the file as it was is kept as eeprom-solo.bin.bak")

        # 7. The game takes the written file: COPY SLOT picks the last file with a game, file 3, and copies it into
        #    file 4. A file the game read as damaged would be empty, and nothing would be copied.
        #    With no file played last, CONTINUE is gray: the same keys pick NEW GAME, B goes back to the bars, and no
        #    game starts.
        os.remove(last)
        log = r.run(COPY_NEXT)
        check("solo: file" not in log, "with no file played last, the keys reach the file select and start no game")
        d8 = r.read()
        check(slot(d8, 2) == slot(d7, 2), "the vanilla game keeps file 3 as LEVEL SELECT wrote it")
        check(slot(d8, 3) == slot(d7, 2), "the vanilla game copies it into file 4")

        # 8. A session with no level done leaves the file as it was, byte for byte.
        with open(last, "w") as f:
            f.write("3\n")
        log = r.single(pick, {"G64_TEST_LEAVE": "300"})
        check("singleplayer: level select, save file 3" in log, "LEVEL SELECT plays file 3 again")
        check(r.read() == d8 and "progress written" not in log, "with nothing done, the file is unchanged")

        # 9. CHEATS writes back as LEVEL SELECT does: three rows below CONTINUE, then file 3 and the sixteenth level,
        #    Carnival 1 (level 15).
        with open(last, "w") as f:
            f.write("3\n")
        pick = ["a", "w", "w", "w", "down", "down", "down", "a", "w", "w", "w", "a", "w", "w", "w"] + \
            ["down"] * 15 + ["a"]
        log = r.single(pick, {"G64_TEST_EXITS": "15:200:0:3", "G64_TEST_LEAVE": "500"})
        check("level 15, deadline" in log and "singleplayer: cheats, save file 3" in log,
              "CHEATS plays file 3 at Carnival 1")
        d9 = r.read()
        changed = [i for i in range(512) if d9[i] != d8[i]]
        levels = int.from_bytes(slot(d9, 2)[4:8], "little")
        check(changed and set(changed) <= allowed and crc_ok(d9, 2),
              "CHEATS changed only file 3's progress and checksum (%s)" % ", ".join("%03x" % i for i in changed))
        check(levels & (1 << 5) and levels & (1 << 0), "file 3 has Carnival 1 done, and keeps Atlantis 1 (levels %08x)"
              % levels)

        # 10. CONTINUE goes on with file 3 at once: the keys that picked NEW GAME above now pick CONTINUE.
        log = r.run([NONE] * 6)
        check("solo: file 3 is played" in log, "CONTINUE starts the game in file 3, the file played last")

        # 11. NEW GAME starts a new game: the glove is on file 1, the first empty file. The player picks it and types
        #     the name AAA, and the game starts in file 1. A press of CONTINUE in its place would play another file.
        d10 = r.read()
        if os.path.exists(last):
            os.remove(last)
        log = r.run(NEW_GAME)
        check("solo: file 1 is played" in log, "NEW GAME starts a new game in file 1, the first empty file")
        d11 = r.read()
        check(slot(d11, 0)[0:3] == b"AAA" and crc_ok(d11, 0), "file 1 is saved with the name AAA (%r)" %
              bytes(slot(d11, 0)[0:3]))
        check(all(slot(d11, i) == slot(d10, i) for i in range(1, 6)), "the other files are as they were")

        # 12. B goes back to the start screen from the file select, and solo makes sound. The start screen's music is
        #     off: what the disk audio driver records comes from solo. No test option leaves the game.
        r.write(d10)
        if os.path.exists(last):
            os.remove(last)
        with open(os.path.join(r.folder, "settings.ini"), "w") as f:
            f.write("[audio]\nmaster_volume=100\n[play]\nmenu_music=2\n")
        raw = os.path.join(r.work, "back.raw")
        log = r.single(["a", "w", "w", "w", "a"], {"SDL_AUDIODRIVER": "disk", "SDL_DISKAUDIOFILE": raw}, BACK)
        check("solo: the game's title menu" in log and "solo: file" not in log,
              "B on the file select's bars goes back to the start screen")
        heard = sound_levels(raw)
        loud = [v for v in heard if v > 100]
        check(len(loud) >= 3, "solo makes sound (levels each second: %s)" % " ".join(str(v) for v in heard))

        # 13. QUIT GAME in the game's pause menu goes back to the start screen, and the start screen's music plays
        #     again at its volume: the last seconds, before the replayed keys pick SINGLEPLAYER again.
        with open(os.path.join(r.folder, "settings.ini"), "w") as f:
            f.write("[audio]\nmaster_volume=100\n[play]\nmenu_music=1\n")
        with open(last, "w") as f:
            f.write("3\n")
        raw = os.path.join(r.work, "quit.raw")
        log = r.single(["a", "w", "w", "w", "a"], {"SDL_AUDIODRIVER": "disk", "SDL_DISKAUDIOFILE": raw}, QUIT,
                       linger=7)
        check("solo: file 3 is played" in log and "solo: the game's title menu" in log,
              "QUIT GAME in the pause menu goes back to the start screen")
        heard = sound_levels(raw)
        check(len(heard) > 4 and min(heard[-4:-1]) > 300,
              "the start screen's music plays after solo (levels each second: %s)" % " ".join(str(v) for v in heard))
        os.remove(os.path.join(r.folder, "settings.ini"))

        # 14. The sound table's recording changes nothing in the game: CONTINUE's game in file 3 has the same hash in
        #     the hub with sound and with --no-sound. The save is the same at both starts.
        hashes = []
        for options in ((), ("--no-sound", "--launcher")):
            r.write(d10)
            with open(last, "w") as f:
                f.write("3\n")
            log = r.single(["a", "w", "w", "w", "a"], {"G64_TEST_HASH": "800", "G64_TEST_LEAVE": "860"}, None,
                           options)
            m = re.search(r"test hash: solo frame 800: ([0-9a-f]+)", log)
            hashes.append(m.group(1) if m else None)
            check(("sound from" in log) == (not options), "the run %s sound" % ("without" if options else "with"))
        check(hashes[0] is not None and hashes[0] == hashes[1],
              "solo's game is the same with and without its sound (%s)" % ", ".join(str(h) for h in hashes))
        print("solosave: all checks passed")
    finally:
        if args.keep:
            print("solosave: kept", work)
        else:
            shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()
