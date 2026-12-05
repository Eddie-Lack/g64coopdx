#!/usr/bin/env python3
"""The start screen's menu, and the way back to it from each mode.

1. Every page: the program walks the menu with the start screen's keys (G64_LAUNCHER_KEYS) and the test takes a
   picture of each page. The pictures go to --shots (default: a scratch folder that is deleted). Each page must show,
   and each page has its level behind it (the log names each background once, with its time and size). The first
   page shows the friends kept in friends.txt. SETTINGS opens the Esc menu's CONTROLS, PICTURE and SOUND windows,
   and Esc gives the keys back to the bars. A host waits with a listed game of 3 players: its page shows the room
   code and the players, and another program's JOIN GAME shows the game.
2. Each mode and back: SINGLEPLAYER's CONTINUE, then MULTIPLAYER's HOST GAME alone. Each game leaves at a frame
   (G64_TEST_LEAVE) and the start screen comes back. Then EXIT ends the program.
3. Many rounds: a player hosts alone, plays solo and joins a listed game, then leaves each, --rounds times. A second
   player hosts the listed game each round. Each kind of game must give the same hash at frame 300 (G64_TEST_HASH)
   every round. Solo's first round differs: the first game writes the save file. The program's memory (VmRSS) must
   not keep growing. The host of the listed game is kept as a friend in friends.txt.
4. The level editor: its pages (EDIT LEVEL, EDIT PACK, MY LEVELS) with a saved level in the program's folder, then
   CANVAS, a level from EDIT LEVEL and the save from MY LEVELS. Each starts alone with no input delay and edit mode
   on, and leaves at a frame. The canvas is level 38, and the pictures show it in edit mode and in play. After the
   canvas, a game hosted alone in the same program is as before: it is no level editor, it starts in the LEVEL bar's
   level with the player's pack, and it gives the same hash at frame 300 as in a program that never edited.
5. SINGLEPLAYER's tools: LEVEL SELECT and CHEATS with CHOSIS, and LOAD PACK with the sample pack. Each plays alone
   with no input delay and leaves at a frame. LEVEL SELECT offers no cheats; CHEATS opens the Cheats window and lets
   the player use it. After LEVEL SELECT, a game hosted alone gives the same hash at frame 300 as in a program that
   played none.
6. A start that fails (G64_TEST_NO_START) goes back to the menu with the reason, and the next start plays.
7. MODS: a pack's page with its facts. CHECK passes on the sample pack and fails on a pack whose level file is
   broken, and the result shows on the pack's row. DELETE is gray on the sample pack. DELETE asks, then removes a
   download and a save of the Forge from the disk; the chosen pack's deletion sets the choice to NONE. A pack saved
   while the menu is open shows when MODS opens again. PLAY and EDIT start the pack alone.
8. The mouse, as xdotool moves and clicks it: a move over a bar chooses it and the game's pointer stands at the
   mouse; a key takes the pointer back to the chosen bar. A left click presses a bar, a right click goes back. Clicks
   on the minus and the plus of INPUT DELAY change it (options.txt keeps it). The first page has six rows and shows
   five: the keys and the wheel scroll it, and a click on a bar of the scrolled page presses that bar. The wheel scrolls
   EDIT LEVEL, and a click on a bar of the scrolled list starts that level. A click on the panel at the right does
   nothing.

    tests/rom/menu.py --rom ROM --exe weemitt/build/studio64/weemitt-studio --lobby build/lobby

It needs the ROM, Xvfb and xdotool, and skips without them. The pictures need ImageMagick's import.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from startscreen import Program, check, window_of, screenshot, LOBBY_PORT, RELAY_PORT  # noqa: E402

# Each key waits 15 of the start screen's frames. "w" is a key that does nothing.
WAIT = ["w"] * 12

# The walk: the keys that reach each page, from the page before, and the page's heading in the log.
WALK = [
    ([], "MAIN"),
    (["a"], "SINGLEPLAYER"),
    (["b", "down", "a"], "MULTIPLAYER"),
    (["a"], "HOST GAME"),
    (["b", "down", "a"], "JOIN GAME"),
    (["b", "b", "down", "a"], "LEVEL EDITOR"),
    (["b", "down", "a"], "SETTINGS"),
    (["a"], "PLAYER"),
    (["b", "down", "a"], "CAMERA"),
    (["b", "down", "a"], "ONLINE"),
    (["b", "b", "down", "a"], "MODS"),
]


def shoot(pid, display, path):
    wid = window_of(pid, display)
    if not wid or not shutil.which("import"):
        return False
    r = subprocess.run(["import", "-window", wid, path], env=dict(os.environ, DISPLAY=display),
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return r.returncode == 0 and os.path.exists(path)


def pref_dir(home):
    return os.path.join(home, "g64coopdx", "Glover")


def walk(args, work, display, shots):
    """Every page, with a picture of each."""
    ok = True
    # The first page waits longer: the title's opening comes first.
    keys = ["w"] * 40
    for k, _ in WALK:
        keys += k + WAIT
    os.makedirs(pref_dir(os.path.join(work, "walk")), exist_ok=True)
    with open(os.path.join(pref_dir(os.path.join(work, "walk")), "friends.txt"), "w") as f:
        f.write("BEE\nBUDDY\n")
    one = Program(args, work, "walk", display, {"G64_LAUNCHER_KEYS": ",".join(keys), "WEEMITT_WINDOW_SIZE": "960x720"},
                  ["--pack", "packs/garib-island", "--name", "WALKER"])
    try:
        for _, page in WALK:
            m = one.wait_for(r"start screen page: %s\n" % re.escape(page), 60)
            ok &= check(m is not None, "the menu shows %s" % page)
            if m is None:
                break
            time.sleep(6.0 if page == "MAIN" else 1.0)
            name = page.lower().replace(" ", "-")
            ok &= check(shoot(one.proc.pid, display, os.path.join(shots, "menu-%s.png" % name)),
                        "a picture of %s" % page)
        built = re.findall(r"background, level (\d+): (\d+) ms, (\d+) KB", one.text())
        ok &= check(len(built) == 6 and len(set(b[0] for b in built)) == 6,
                    "six pages have six levels behind them, each built once")
        for level, ms, kb in built:
            print("  level %s: %s ms, %s KB" % (level, ms, kb))
    finally:
        one.stop()
    return ok


def xkey(display, pid, *keys):
    env = dict(os.environ, DISPLAY=display)
    wid = window_of(pid, display)
    if wid:
        subprocess.run(["xdotool", "windowfocus", "--sync", wid], env=env, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)
        time.sleep(0.3)
    for k in keys:
        subprocess.run(["xdotool", "key", k], env=env)
        time.sleep(0.4)


def windows(args, work, display, shots):
    """SETTINGS' CONTROLS, PICTURE and SOUND open the Esc menu's windows. Esc closes each, and the bars take the keys
    again."""
    ok = True
    one = Program(args, work, "windows", display, {"G64_LAUNCHER_KEYS": "down,down,down,a,down,down,down,a",
                                                   "WEEMITT_WINDOW_SIZE": "960x720"}, [])
    try:
        for i, name in enumerate(("CONTROLS", "PICTURE", "SOUND")):
            if i > 0:
                xkey(display, one.proc.pid, "Escape")
                time.sleep(1)
                xkey(display, one.proc.pid, "Down", "Return")
            m = one.wait_for(r"start screen window: %s\n" % name, 40)
            ok &= check(m is not None, "SETTINGS, %s opens its window%s" % (name, "" if i == 0 else
                                                                            ", after Esc closed the one before"))
            if m is None:
                break
            time.sleep(1.5)
            shoot(one.proc.pid, display, os.path.join(shots, "menu-window-%s.png" % name.lower()))
    finally:
        one.stop()
    return ok


def hosting(args, work, display, shots):
    """A host waits for 3 players in a listed game with a long title: its page shows the room code and the players.
    Another program's JOIN GAME lists the game, and a joiner comes in: the host counts 2 of 3."""
    ok = True
    title = "A VERY LONG TITLE FOR THE LIST!!"
    # The windows don't overlap: a picture of a window shows what is on the screen there.
    host = Program(args, work, "hosting", display, {"G64_LAUNCHER_AUTO": "host", "WEEMITT_WINDOW_SIZE": "960x720",
                                                    "SDL_VIDEO_WINDOW_POS": "0,0"},
                   ["--players", "3", "--public", title, "--name", "HOSTY"])
    lister = joiner = None
    try:
        m = host.wait_for(r"Room code: ([A-Z0-9]{6})", 60)
        ok &= check(m is not None, "the host gets a room")
        if m is None:
            return ok
        time.sleep(8)
        shoot(host.proc.pid, display, os.path.join(shots, "menu-hosting.png"))
        lister = Program(args, work, "lister", display, {"G64_LAUNCHER_KEYS": "down,a,down,a",
                                                         "WEEMITT_WINDOW_SIZE": "960x720",
                                                         "SDL_VIDEO_WINDOW_POS": "960,0"}, ["--name", "LISTER"])
        ok &= check(lister.wait_for(r"start screen page: JOIN GAME\n", 60) is not None, "the lister opens JOIN GAME")
        time.sleep(8)
        shoot(lister.proc.pid, display, os.path.join(shots, "menu-join-list.png"))
        joiner = Program(args, work, "joiner", display, {"G64_LAUNCHER_AUTO": "join:" + m.group(1),
                                                         "SDL_VIDEO_WINDOW_POS": "0,740"},
                         ["--name", "BUDDY"])
        # Under Xvfb the host's window draws black once a second program shows a window over it: the old start
        # screen does the same. The count is read from the log.
        ok &= check(host.wait_for(r"start screen note: 2 of 3 players are in", 60) is not None,
                    "the host's page counts 2 of 3")
    finally:
        for p in (joiner, lister, host):
            if p:
                p.stop()
    return ok


def modes(args, work, display):
    """Solo and a game hosted alone (G64_LAUNCHER_ROUNDS), each left at frame 400, then EXIT."""
    ok = True
    one = Program(args, work, "modes", display, {"G64_LAUNCHER_ROUNDS": "solo,alone", "G64_TEST_LEAVE": "400"}, [])
    try:
        ok &= check(one.wait_for(r"start screen round 1: solo", 60) is not None, "the menu starts solo")
        ok &= check(one.wait_for(r"back to the start screen", 120) is not None, "solo goes back to the menu")
        ok &= check(one.wait_for(r"start screen round 2: alone", 60) is not None, "the menu hosts a game alone")
        m = one.wait_for(r"back to the start screen(.|\n)*back to the start screen", 180)
        ok &= check(m is not None, "the online game goes back to the menu")
    finally:
        one.stop()
    quit_keys = ["down"] * 5 + ["a"]
    two = Program(args, work, "exit", display, {"G64_LAUNCHER_KEYS": ",".join(quit_keys)}, [])
    try:
        code = two.proc.wait(60)
    except subprocess.TimeoutExpired:
        code = None
    two.stop()
    ok &= check(code == 0, "EXIT ends the program")
    return ok


def rss(pid):
    try:
        with open("/proc/%d/status" % pid) as f:
            for line in f:
                if line.startswith("VmRSS"):
                    return int(line.split()[1])
    except OSError:
        pass
    return None


def rounds(args, work, display):
    """Host alone, solo, join a listed game; each left; --rounds times."""
    ok = True
    n = args.rounds
    env = {"G64_TEST_HASH": "300", "G64_TEST_LEAVE": "420"}
    host = Program(args, work, "rounds-host", display, dict(env, G64_LAUNCHER_ROUNDS="host2", G64_TEST_LEAVE="700"),
                   ["--public", "ROUNDS", "--name", "BEE"])
    one = Program(args, work, "rounds", display, dict(env, G64_LAUNCHER_ROUNDS="alone,solo,list"), ["--name", "AYE"])
    mem = []
    try:
        seen = 0
        end = time.time() + 150 * n
        while time.time() < end:
            back = one.text().count("back to the start screen")
            if back > seen:
                seen = back
                mem.append(rss(one.proc.pid))
            if back >= 3 * n or one.proc.poll() is not None:
                break
            time.sleep(0.5)
        ok &= check(seen >= 3 * n, "%d rounds of host, solo and join, each back to the menu (%d)" % (n, seen))
        friends = os.path.join(pref_dir(one.home), "friends.txt")
        text = open(friends).read() if os.path.exists(friends) else ""
        ok &= check("BEE" in text.split("\n"), "the host of the listed game is kept as a friend")
        hashes = re.findall(r"test hash: (host|join|solo) frame \d+: ([0-9a-f]+)", one.text())
        for kind in ("host", "join", "solo"):
            got = [h for k, h in hashes if k == kind]
            if kind == "solo":
                got = got[1:]
            ok &= check(len(got) >= (n - 1 if kind == "solo" else n) and len(set(got)) == 1,
                        "every %s game gives the same hash (%s)" % (kind, ", ".join(sorted(set(got)))))
        # Memory, from the second round on: the first round builds what stays (the menu's levels, the sound). A
        # reading falls at any moment of a game's end, so the readings go up and down: the lowest reading of the last
        # third and the highest of all must stay near those of the first third.
        later = [m for m in mem[3:] if m]
        if len(later) >= 6:
            print("  VmRSS after each game, KB: %s" % " ".join(str(m) for m in mem))
            third = len(later) // 3
            first, last = later[:third], later[-third:]
            ok &= check(min(last) <= min(first) + 32 * 1024 and max(later) <= max(first) + 64 * 1024,
                        "the memory doesn't keep growing (lowest %d KB, then %d KB; highest %d KB, then %d KB)" %
                        (min(first), min(last), max(first), max(later)))
    finally:
        one.stop()
        host.stop()
    return ok


# The level editor's pages from the first page, as keys.
EDITOR = ["down", "down", "a"]


def editor_program(args, work, name, display, keys, leave, size="640x480"):
    """A program with a saved level of the Forge (a forge- folder in its packs) that presses keys on the start
    screen."""
    home = os.path.join(work, name)
    saved = os.path.join(pref_dir(home), "packs", "forge-mine")
    shutil.copytree("packs/garib-island", saved)
    with open(os.path.join(saved, "pack.txt"), "w") as f:
        f.write("format=1\nname=MINE\nlevel=10\n")
    return Program(args, work, name, display, {"G64_LAUNCHER_KEYS": ",".join(["w"] * 40 + keys),
                                               "G64_TEST_LEAVE": str(leave), "WEEMITT_WINDOW_SIZE": size}, [])


def editor(args, work, display, shots):
    """The level editor's bars: each page, then the canvas, a level and a saved level, each alone in edit mode."""
    ok = True
    # The pages, then B back to LEVEL EDITOR and up to CANVAS.
    keys = EDITOR + WAIT + ["down", "a"] + WAIT + ["b", "down", "a"] + WAIT + ["b", "down", "a"] + WAIT + \
        ["b", "up", "up", "up"] + WAIT + ["a"]
    one = editor_program(args, work, "editor", display, keys, 1500, "960x720")
    try:
        for page in ("LEVEL EDITOR", "EDIT LEVEL", "EDIT PACK", "MY LEVELS"):
            m = one.wait_for(r"start screen page: %s\n" % re.escape(page), 90)
            ok &= check(m is not None, "the menu shows %s" % page)
            if m is None:
                return ok
            time.sleep(1.5)
            shoot(one.proc.pid, display, os.path.join(shots, "editor-%s.png" % page.lower().replace(" ", "-")))
        m = one.wait_for(r"player 1 of \d+, level (\d+), deadline \d+, input delay (\d+), level editor", 90)
        ok &= check(m is not None and m.group(1) == "38" and m.group(2) == "0",
                    "CANVAS starts the level editor in level 38 with no input delay")
        ok &= check(one.wait_for(r"the canvas: level 38 without its boss", 10) is not None, "the canvas is made")
        ok &= check(one.wait_for(r"forge: parked", 30) is not None, "edit mode is on at the start")
        time.sleep(4)
        shoot(one.proc.pid, display, os.path.join(shots, "editor-canvas-edit.png"))
        # Tab goes back to play: the glove comes back.
        xkey(display, one.proc.pid, "Tab")
        time.sleep(5)
        shoot(one.proc.pid, display, os.path.join(shots, "editor-canvas-play.png"))
        ok &= check(one.wait_for(r"back to the start screen", 120) is not None, "the canvas goes back to the menu")
    finally:
        one.stop()
    # A level from EDIT LEVEL: the fifteenth row. The list scrolls, and has every level up to 38: the row is Atlantis
    # bonus (level 14). Edit mode starts there once its opening has run.
    two = editor_program(args, work, "editlevel", display, EDITOR + ["down", "a"] + WAIT + ["down"] * 14 + ["a"], 600)
    try:
        m = two.wait_for(r"player 1 of \d+, level (\d+), deadline \d+, input delay (\d+), level editor", 150)
        ok &= check(m is not None and m.group(1) == "14" and m.group(2) == "0",
                    "EDIT LEVEL's fifteenth row starts Atlantis bonus (14) (%s)" %
                    (m and m.group(1)))
        ok &= check(two.wait_for(r"forge: parked", 30) is not None, "edit mode is on in the level")
        ok &= check(two.wait_for(r"back to the start screen", 120) is not None, "the level goes back to the menu")
    finally:
        two.stop()
    # The canvas, then a game hosted alone, against a game hosted alone in a program that never edited. Both have a
    # pack: the canvas puts it away, and it must come back.
    env = {"G64_TEST_HASH": "300", "G64_TEST_LEAVE": "420"}
    pack = ["--pack", "packs/garib-island"]
    after = Program(args, work, "after-canvas", display, dict(env, G64_LAUNCHER_ROUNDS="canvas,alone"), pack)
    fresh = Program(args, work, "fresh-host", display, dict(env, G64_LAUNCHER_ROUNDS="alone"), pack)
    try:
        m = after.wait_for(r"back to the start screen(.|\n)*back to the start screen", 240)
        ok &= check(m is not None, "the canvas, then a game hosted alone, each back to the menu")
        f = fresh.wait_for(r"test hash: host frame 300: ([0-9a-f]+)", 240)
        starts = re.findall(r"player 1 of \d+, level (\d+), deadline \d+, input delay \d+(, level editor)?",
                            after.text())
        hashes = re.findall(r"test hash: host frame 300: ([0-9a-f]+)", after.text())
        ok &= check(len(starts) >= 2 and starts[0] == ("38", ", level editor") and starts[1] == ("0", ""),
                    "after the canvas, the hosted game is no level editor and starts in the hub (%s)" % starts[:2])
        ok &= check(len(hashes) >= 2 and f is not None and hashes[1] == f.group(1),
                    "the hosted game after the canvas gives the hash of a program that never edited (%s, %s)" %
                    (hashes[1:2], f.group(1) if f else None))
        text = after.text()
        canvas_at = text.find("level editor")
        ok &= check(canvas_at >= 0 and
                    text.find('level pack "Garib Island" can download it from this host', canvas_at) > canvas_at,
                    "the player's pack comes back after the canvas: the hosted game offers it")
    finally:
        after.stop()
        fresh.stop()
    # EDIT LEVEL with a pack of Atlantis 1 chosen: the game's own Atlantis 1 is edited, not the pack. The pack comes
    # back for a game hosted after it.
    pick = Program(args, work, "editlevel-pack", display,
                   {"G64_LAUNCHER_ROUNDS": "editlevel,alone", "G64_TEST_LEAVE": "300"}, pack)
    try:
        m = pick.wait_for(r"back to the start screen(.|\n)*back to the start screen", 240)
        ok &= check(m is not None, "EDIT LEVEL with a pack, then a game hosted alone, each back to the menu")
        log = pick.log()
        start = log.find("level 10, deadline")
        ok &= check(start >= 0 and "level editor" in log[start:start + 80] and
                    'takes the place of level 10' not in log[:start],
                    "EDIT LEVEL edits the game's Atlantis 1, not the chosen pack")
        ok &= check('takes the place of level 10' in log[start:], "the pack comes back for the hosted game")
    finally:
        pick.stop()
    # The saved level from MY LEVELS.
    three = editor_program(args, work, "mylevels", display, EDITOR + ["down", "down", "down", "a"] + WAIT + ["a"], 600)
    try:
        m = three.wait_for(r"player 1 of \d+, level (\d+), deadline \d+, input delay (\d+), level editor", 120)
        ok &= check(m is not None and m.group(1) == "10", "MY LEVELS starts the saved level in its level")
        ok &= check(three.wait_for(r"back to the start screen", 120) is not None, "the saved level goes back")
    finally:
        three.stop()
    return ok


# SINGLEPLAYER's pages from the first page, as keys. With no file played yet, CONTINUE is gray and NEW GAME is
# picked; on SAVE FILE the first file is empty, and CHOSIS (file 2) is picked.
SINGLE = ["a"] + WAIT


def single(args, work, display, shots):
    """SINGLEPLAYER's LEVEL SELECT, CHEATS and LOAD PACK: each plays alone with no input delay and leaves at a frame.
    LEVEL SELECT offers no cheats; CHEATS opens the Cheats window, and the host may use it. Then a game hosted alone
    after LEVEL SELECT gives the hash of a program that never played one."""
    ok = True
    # LEVEL SELECT, CHOSIS, the eleventh row: Atlantis 1 (level 10).
    keys = SINGLE + ["down", "a"] + WAIT + ["a"] + WAIT + ["down"] * 10 + WAIT + ["a"]
    one = Program(args, work, "levelselect", display,
                  {"G64_LAUNCHER_KEYS": ",".join(["w"] * 40 + keys), "G64_TEST_LEAVE": "900",
                   "G64_TEST_CHEATS": "1000000", "WEEMITT_WINDOW_SIZE": "960x720"}, [])
    try:
        for page in ("SINGLEPLAYER", "SAVE FILE", "LEVEL SELECT"):
            m = one.wait_for(r"start screen page: %s\n" % re.escape(page), 90)
            ok &= check(m is not None, "the menu shows %s" % page)
            if m is None:
                return ok
            time.sleep(2.5 if page == "LEVEL SELECT" else 1.5)
            shoot(one.proc.pid, display, os.path.join(shots, "single-%s.png" % page.lower().replace(" ", "-")))
        m = one.wait_for(r"player 1 of \d+, level (\d+), deadline \d+, input delay (\d+)(.*)", 90)
        ok &= check(m is not None and m.group(1) == "10" and m.group(2) == "0" and
                    m.group(3).strip() == ", singleplayer: level select, save file 2",
                    "LEVEL SELECT starts CHOSIS alone at Atlantis 1 with no input delay (%s)" % (m and m.group(0)))
        ok &= check(m is not None and "level editor" not in m.group(0), "it is no level editor")
        time.sleep(6)
        shoot(one.proc.pid, display, os.path.join(shots, "single-level-select-game.png"))
        c = one.wait_for(r"cheats: on [0-9a-f]+ held [0-9a-f]+ everyone \d allowed (\d)", 30, "log")
        ok &= check(c is not None and c.group(1) == "0", "LEVEL SELECT offers no cheats")
        ok &= check(one.wait_for(r"back to the start screen", 120) is not None, "LEVEL SELECT goes back to the menu")
        ok &= check("progress written" not in one.text(), "CHOSIS is never written")
    finally:
        one.stop()
    # CHEATS, CHOSIS, the first row: the hub.
    keys = SINGLE + ["down", "down", "a"] + WAIT + ["a"] + WAIT + ["a"]
    two = Program(args, work, "cheats", display,
                  {"G64_LAUNCHER_KEYS": ",".join(["w"] * 40 + keys), "G64_TEST_LEAVE": "900",
                   "G64_TEST_CHEATS": "1000000", "G64_TEST_MENU_LOG": "1", "WEEMITT_WINDOW_SIZE": "960x720"}, [])
    try:
        ok &= check(two.wait_for(r"start screen page: CHEATS\n", 90) is not None, "CHEATS' level page is headed CHEATS")
        m = two.wait_for(r"player 1 of \d+, level (\d+), deadline \d+, input delay (\d+)(.*)", 90)
        ok &= check(m is not None and m.group(1) == "0" and m.group(2) == "0" and
                    m.group(3).strip() == ", singleplayer: cheats, save file 2",
                    "CHEATS starts CHOSIS alone in the hub (%s)" % (m and m.group(0)))
        ok &= check(two.wait_for(r"menu test: the menu is open", 30, "log") is not None or
                    two.wait_for(r"menu test: the menu is open", 5) is not None, "CHEATS opens the menu at the start")
        c = two.wait_for(r"cheats: on [0-9a-f]+ held [0-9a-f]+ everyone \d allowed (\d)", 30, "log")
        ok &= check(c is not None and c.group(1) == "1", "CHEATS lets the player use cheats")
        time.sleep(4)
        shoot(two.proc.pid, display, os.path.join(shots, "single-cheats-game.png"))
        ok &= check(two.wait_for(r"back to the start screen", 120) is not None, "CHEATS goes back to the menu")
    finally:
        two.stop()
    # LOAD PACK: the sample pack, at its level.
    keys = SINGLE + ["down", "down", "down", "a"] + WAIT + ["a"]
    three = Program(args, work, "loadpack", display,
                    {"G64_LAUNCHER_KEYS": ",".join(["w"] * 40 + keys), "G64_TEST_LEAVE": "900",
                     "WEEMITT_WINDOW_SIZE": "960x720"}, ["--pack", "packs/garib-island"])
    try:
        m = three.wait_for(r"start screen page: LOAD PACK\n", 90)
        ok &= check(m is not None, "the menu shows LOAD PACK")
        time.sleep(1.5)
        shoot(three.proc.pid, display, os.path.join(shots, "single-load-pack.png"))
        m = three.wait_for(r"player 1 of \d+, level (\d+), deadline \d+, input delay (\d+)(.*)", 90)
        ok &= check(m is not None and m.group(1) == "10" and m.group(2) == "0" and
                    m.group(3).strip() == ", singleplayer: level pack",
                    "LOAD PACK plays the pack alone at its level (%s)" % (m and m.group(0)))
        time.sleep(5)
        shoot(three.proc.pid, display, os.path.join(shots, "single-load-pack-game.png"))
        ok &= check(three.wait_for(r"back to the start screen", 120) is not None, "LOAD PACK goes back to the menu")
    finally:
        three.stop()
    # LEVEL SELECT, then a game hosted alone, against a game hosted alone in a program that played none.
    env = {"G64_TEST_HASH": "300", "G64_TEST_LEAVE": "420"}
    after = Program(args, work, "after-single", display, dict(env, G64_LAUNCHER_ROUNDS="levels,alone"), [])
    fresh = Program(args, work, "fresh-host", display, dict(env, G64_LAUNCHER_ROUNDS="alone"), [])
    try:
        m = after.wait_for(r"back to the start screen(.|\n)*back to the start screen", 240)
        ok &= check(m is not None, "LEVEL SELECT, then a game hosted alone, each back to the menu")
        ok &= check(fresh.wait_for(r"back to the start screen", 240) is not None, "the other program's game ends")
        starts = re.findall(r"player 1 of \d+, level (\d+), deadline \d+, input delay \d+(.*)", after.text())
        ok &= check(len(starts) >= 2 and starts[1][1].strip() == "",
                    "after LEVEL SELECT, the hosted game is no single game (%s)" % starts[:2])
        a = re.findall(r"test hash: host frame 300: ([0-9a-f]+)", after.text())
        b = re.findall(r"test hash: host frame 300: ([0-9a-f]+)", fresh.text())
        ok &= check(len(a) >= 2 and len(b) >= 1 and a[1] == b[0],
                    "the hosted game after LEVEL SELECT gives the hash of a program that played none (%s, %s)" %
                    (a[1:2], b[:1]))
    finally:
        after.stop()
        fresh.stop()
    return ok


def no_start(args, work, display, shots):
    """A game that doesn't start goes back to the menu with the reason. G64_TEST_NO_START makes the program's first
    start fail after the host's instances are made. Each visit of the menu starts LEVEL SELECT with CHOSIS at
    Atlantis 1 (G64_LAUNCHER_ROUNDS): the second start plays, and leaves back to the menu."""
    ok = True
    one = Program(args, work, "nostart", display,
                  {"G64_LAUNCHER_ROUNDS": "levels", "G64_TEST_LEAVE": "300", "G64_TEST_NO_START": "1",
                   "WEEMITT_WINDOW_SIZE": "960x720"}, [])
    try:
        m = one.wait_for(r"the game didn't start: (.*)\n", 150)
        ok &= check(m is not None, "the first start fails (%s)" % (m and m.group(1)))
        if m is None:
            return ok
        n = one.wait_for(r"start screen note: can't start the game\n", 30)
        ok &= check(n is not None and one.proc.poll() is None,
                    "the program stays open, and the menu shows the reason")
        text = one.text()
        ok &= check(text.count("start screen page: MAIN") >= 2, "the menu's first page shows again")
        shoot(one.proc.pid, display, os.path.join(shots, "menu-no-start.png"))
        s = one.wait_for(r"player 1 of \d+, level 10, deadline \d+, input delay 0, singleplayer: level select", 150)
        ok &= check(s is not None, "the next start plays")
        ok &= check(one.wait_for(r"singleplayer: level select(.|\n)*back to the start screen", 150) is not None,
                    "and goes back to the menu")
    finally:
        one.stop()
    return ok

# MODS from the first page, as keys.
MODS = ["down"] * 4 + ["a"]
DOWNLOAD_ID = "0123456789abcdef0123456789abcdef"


def own_pack(home, folder, name, level=10):
    """A copy of the sample pack's files in the program's folder for settings, as a download or a save of the Forge
    is written: the pack's files only."""
    path = os.path.join(pref_dir(home), "packs", folder)
    os.makedirs(path)
    for f in ("level.lev", "script.lua", "models.bin"):
        shutil.copy(os.path.join("packs/garib-island", f), path)
    with open(os.path.join(path, "pack.txt"), "w") as f:
        f.write("format=1\nname=%s\nlevel=%d\n" % (name, level))
    return path


def break_level(path):
    """The level file keeps its size and its name, and every byte after the name is 0xFF: no token the game has."""
    lev = os.path.join(path, "level.lev")
    data = bytearray(open(lev, "rb").read())
    end = data.index(0, 4) + 1
    data[end:] = b"\xff" * (len(data) - end)
    with open(lev, "wb") as f:
        f.write(data)


def mods(args, work, display, shots):
    """MODS's pack pages: CHECK, DELETE, the choice, and the list kept in sync."""
    ok = True
    home = os.path.join(work, "mods")
    download = own_pack(home, DOWNLOAD_ID, "DOWNLOAD")
    broken = own_pack(home, "forge-broken", "BROKEN")
    break_level(broken)
    mine = own_pack(home, "forge-mine", "MINE")
    one = Program(args, work, "mods", display, {"WEEMITT_WINDOW_SIZE": "960x720"}, [])
    pid = one.proc.pid

    def keys(*k):
        xkey(display, pid, *k)

    def seen(pattern, seconds=20):
        return one.wait_for(pattern, seconds)

    try:
        ok &= check(seen(r"start screen page: MAIN\n", 90) is not None, "the menu shows")
        time.sleep(4)
        keys("Down", "Down", "Down", "Down", "Return")
        m = seen(r"start screen mods: (.*)\n")
        ok &= check(m is not None and m.group(1) == "Clones; Flood; Garib Island; DOWNLOAD; BROKEN; MINE;",
                    "MODS lists the sample packs, the download and the saves (%s)" % (m and m.group(1)))
        # A pack of a script alone: PLAY is on, EDIT is gray, and so is DELETE for a pack in the program's folder.
        keys("Down", "Down", "Return")
        m = seen(r"start screen pack: (Flood.*)\n")
        ok &= check(m is not None and m.group(1) == "Flood, FOLDER, game data NO, gray: EDIT DELETE",
                    "a pack of a script alone: EDIT gray (%s)" % (m and m.group(1)))
        keys("Down", "Down", "Return")
        m = seen(r"start screen check: Flood: (.*)\n")
        ok &= check(m is not None and m.group(1) == "OK", "CHECK passes on a pack of a script alone (%s)"
                    % (m and m.group(1)))
        time.sleep(1)
        shoot(pid, display, os.path.join(shots, "mods-script-pack.png"))
        keys("Escape")
        ok &= check(seen(r"start screen mods: Clones; Flood \(OK\);") is not None, "back to MODS on its row")
        # The sample pack's page: it comes from the program's folder, and DELETE is gray.
        keys("Down", "Return")
        m = seen(r"start screen pack: (Garib Island.*)\n")
        ok &= check(m is not None and m.group(1) == "Garib Island, FOLDER, game data NO, gray: DELETE",
                    "the sample pack's page: FOLDER, no game data, DELETE gray (%s)" % (m and m.group(1)))
        keys("Down", "Down", "Down", "Return")
        m = seen(r"start screen check: Garib Island: (.*)\n")
        ok &= check(m is not None and m.group(1) == "OK", "CHECK passes on the sample pack (%s)" % (m and m.group(1)))
        time.sleep(1)
        shoot(pid, display, os.path.join(shots, "mods-pack.png"))
        # Down from CHECK skips the gray DELETE: it goes round to CHOOSE. B goes back to MODS.
        keys("Escape")
        m = seen(r"start screen mods: Clones; Flood \(OK\); Garib Island \(OK\);")
        ok &= check(m is not None, "the check's result shows on the pack's row")
        time.sleep(1)
        shoot(pid, display, os.path.join(shots, "mods-list-checked.png"))
        # The download: DELETE, then YES.
        keys("Down", "Return")
        m = seen(r"start screen pack: (DOWNLOAD.*)\n")
        ok &= check(m is not None and m.group(1) == "DOWNLOAD, DOWNLOADED, game data NO, gray:",
                    "the download's page: DOWNLOADED, every bar on (%s)" % (m and m.group(1)))
        keys("Down", "Down", "Down", "Down", "Return")
        ok &= check(seen(r"start screen page: PACK\n") is not None, "the page shows")
        time.sleep(1)
        shoot(pid, display, os.path.join(shots, "mods-delete-ask.png"))
        keys("Up", "Return")
        m = seen(r"start screen delete: DOWNLOAD: (.*)\n")
        ok &= check(m is not None and m.group(1) == "deleted" and not os.path.exists(download),
                    "DELETE removes the download's folder (%s)" % (m and m.group(1)))
        ok &= check(seen(r"start screen mods: Clones; Flood \(OK\); Garib Island \(OK\); BROKEN; MINE;\n") is not None,
                    "the list goes on without the download")
        # The broken pack: CHECK fails, and says why. The cursor is back at the top.
        keys("Down", "Down", "Down", "Down", "Return")
        ok &= check(seen(r"start screen pack: BROKEN, SAVED") is not None, "the broken pack's page")
        keys("Down", "Down", "Down", "Return")
        m = seen(r"start screen check: BROKEN: (.*)\n")
        ok &= check(m is not None and m.group(1).startswith("LEVEL FILE: "),
                    "CHECK fails on a broken level file (%s)" % (m and m.group(1)))
        ok &= check(seen(r"start screen note: the pack's level file doesn't pass the check") is not None,
                    "the page shows why in a note")
        time.sleep(1)
        shoot(pid, display, os.path.join(shots, "mods-check-failed.png"))
        keys("Escape")
        ok &= check(seen(r"BROKEN \(LEVEL FILE\);") is not None, "the failed check shows on the pack's row")
        # A save of the Forge, chosen, then deleted: the choice goes to NONE.
        keys("Down", "Return")
        ok &= check(seen(r"start screen pack: MINE, SAVED, game data NO, gray:\n") is not None, "the save's page")
        keys("Return")
        ok &= check(seen(r"start screen choice: MINE\n") is not None, "CHOOSE chooses the save")
        keys("Return")
        ok &= check(seen(r"start screen choice: MINE\n(.|\n)*start screen page: PACK") is not None,
                    "A on its row opens its page again")
        keys("Down", "Down", "Down", "Down", "Return", "Up", "Return")
        m = seen(r"start screen delete: MINE: (.*)\n")
        ok &= check(m is not None and m.group(1) == "deleted" and not os.path.exists(mine),
                    "DELETE removes the save's folder (%s)" % (m and m.group(1)))
        ok &= check(seen(r"start screen choice: MINE\n(.|\n)*start screen choice: NONE\n"
                         r"start screen delete: MINE: deleted") is not None,
                    "deleting the chosen pack sets the choice to NONE")
        options = os.path.join(pref_dir(home), "options.txt")
        ok &= check(not os.path.exists(options) or "forge-mine" not in open(options).read(),
                    "the choice isn't kept for the next start")
        # A save made while the menu is open shows when MODS opens again.
        own_pack(home, "forge-new", "NEW")
        keys("Escape", "Return")
        ok &= check(seen(r"start screen mods: Clones; Flood \(OK\); Garib Island \(OK\); BROKEN \(LEVEL FILE\); NEW;\n") is not None,
                    "a new save shows, and the checks stay with their packs")
        ok &= check(os.path.isdir(broken) and os.path.exists("packs/garib-island/pack.txt"),
                    "nothing else was deleted")
    finally:
        if not ok:
            print(one.text()[-3000:])
        one.stop()
    # PLAY and EDIT from a pack's page: the sample pack alone, then in the level editor.
    # Clones, a pack of a script alone, plays from HOST GAME's LEVEL: the hub at first.
    for bar, row, downs, level, pattern in (("PLAY", 3, 1, "10", r", singleplayer: level pack"),
                                            ("EDIT", 3, 2, "10", r", level editor"),
                                            ("PLAY-SCRIPT", 1, 1, "0", r", singleplayer: level pack")):
        keys = MODS + WAIT + ["down"] * row + ["a"] + WAIT + ["down"] * downs + ["a"]
        two = Program(args, work, "mods-" + bar.lower(), display,
                      {"G64_LAUNCHER_KEYS": ",".join(["w"] * 40 + keys), "G64_TEST_LEAVE": "300"}, [])
        try:
            m = two.wait_for(r"player 1 of \d+, level (\d+), deadline \d+, input delay (\d+)(.*)", 120)
            ok &= check(m is not None and m.group(1) == level and m.group(2) == "0" and pattern in m.group(3),
                        "%s plays the pack alone at its level (%s)" % (bar, m and m.group(0)))
            back = two.wait_for(r"back to the start screen", 120) is not None
            ok &= check(back, "%s goes back to the menu" % bar)
            if m is None or not back:
                print(two.text()[-3000:])
        finally:
            two.stop()
    return ok


# The menu's bars in a 960x720 window (three pixels for each of the picture's points): their middle, and the middle
# of the bar of row i of the window (g64title.c: the rows' places are MENU_TOP + MENU_STEP i, that is 54 + 31 i, and
# the bar's middle is 2 points above).
BAR_X = 240


def bar_y(i):
    return 3 * (52 + 31 * i)


def xmouse(display, pid, *words):
    """xdotool's words, for the program's window: mousemove X Y moves the mouse in the window."""
    env = dict(os.environ, DISPLAY=display)
    wid = window_of(pid, display)
    if not wid:
        return
    subprocess.run(["xdotool", "windowfocus", "--sync", wid], env=env, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    args = []
    for w in words:
        args.append(w)
        if w == "mousemove":
            args += ["--window", wid]
    subprocess.run(["xdotool"] + args, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def move_to(display, pid, x, y):
    """A move that SDL sees as motion: two steps, the second onto the place."""
    xmouse(display, pid, "mousemove", str(x - 4), str(y - 4))
    time.sleep(0.3)
    xmouse(display, pid, "mousemove", str(x), str(y))
    time.sleep(0.6)


def pale(shot, box):
    """The pale pixels (the pointer's white glove) in a box of the picture."""
    w, h, px = shot
    x0, y0, x1, y1 = box
    n = 0
    for y in range(max(0, y0), min(h, y1)):
        for x in range(max(0, x0), min(w, x1)):
            i = (y * w + x) * 3
            if px[i] > 200 and px[i + 1] > 200 and px[i + 2] > 200:
                n += 1
    return n


def mouse(args, work, display, shots):
    """The start screen with the mouse."""
    ok = True
    one = Program(args, work, "mouse", display, {"WEEMITT_WINDOW_SIZE": "960x720"}, [])
    opts = os.path.join(pref_dir(os.path.join(work, "mouse")), "options.txt")
    try:
        ok &= check(one.wait_for(r"start screen page: MAIN\n", 60) is not None, "the menu shows")
        time.sleep(6)
        pid = one.proc.pid
        # The pointer at the mouse, over the level at the right, and back at the bar after a key.
        move_to(display, pid, 620, 330)
        time.sleep(0.5)
        at = screenshot(pid, display)
        box = (520, 300, 640, 360)
        xmouse(display, pid, "key", "Down")
        time.sleep(1.5)
        back = screenshot(pid, display)
        if at and back:
            ok &= check(pale(at, box) > 150 and pale(back, box) < pale(at, box) // 4,
                        "the pointer stands at the mouse (%d pale pixels), and goes back to the bar after a key (%d)"
                        % (pale(at, box), pale(back, box)))
        # A click on the panel at the right presses nothing.
        move_to(display, pid, 700, 600)
        xmouse(display, pid, "click", "1")
        time.sleep(1.0)
        ok &= check("start screen page: SINGLEPLAYER" not in one.text() and "page: SETTINGS" not in one.text(),
                    "a click on the panel does nothing")
        # SETTINGS (row 3), ONLINE (row 2), INPUT DELAY's plus twice and minus once, then back with right clicks.
        move_to(display, pid, BAR_X, bar_y(3))
        xmouse(display, pid, "click", "1")
        ok &= check(one.wait_for(r"start screen page: SETTINGS\n", 10) is not None,
                    "a move over SETTINGS and a left click open SETTINGS")
        move_to(display, pid, BAR_X, bar_y(2))
        xmouse(display, pid, "click", "1")
        ok &= check(one.wait_for(r"start screen page: ONLINE\n", 10) is not None, "a click on ONLINE opens it")
        move_to(display, pid, BAR_X, bar_y(0))
        before = None
        for x, n in ((388, 2), (82, 1)):
            move_to(display, pid, x, bar_y(0))
            for _ in range(n):
                xmouse(display, pid, "click", "1")
                time.sleep(0.5)
            time.sleep(0.5)
            if before is None:
                try:
                    with open(opts) as f:
                        before = int(f.read().split()[0])
                except (OSError, ValueError, IndexError):
                    before = -1
        try:
            with open(opts) as f:
                after = int(f.read().split()[0])
        except (OSError, ValueError, IndexError):
            after = -1
        ok &= check(before == 3 and after == 2,
                    "two clicks on INPUT DELAY's plus make it 3 (%d), a click on its minus 2 (%d)" % (before, after))
        xmouse(display, pid, "click", "3")
        ok &= check(one.wait_for(r"page: ONLINE\n(.|\n)*page: SETTINGS\n", 10) is not None,
                    "a right click goes back to SETTINGS")
        xmouse(display, pid, "click", "3")
        ok &= check(one.wait_for(r"page: SETTINGS\n(.|\n)*page: MAIN\n", 10) is not None,
                    "another right click goes back to the first page")
        # The first page has six rows and shows five. From SETTINGS, two downs choose EXIT and the rows move up by one;
        # an up chooses MODS, now the fourth bar. A click on the fourth bar opens MODS.
        for k in ("Down", "Down", "Up"):
            xmouse(display, pid, "key", k)
            time.sleep(0.8)
        move_to(display, pid, BAR_X, bar_y(3))
        xmouse(display, pid, "click", "1")
        ok &= check(one.wait_for(r"start screen page: MODS\n", 10) is not None,
                    "the keys scroll the first page, and a click on its fourth bar opens MODS")
        xmouse(display, pid, "click", "3")
        ok &= check(one.wait_for(r"page: MODS\n(.|\n)*page: MAIN\n", 10) is not None, "a right click goes back")
        # A notch of the wheel down moves the rows up by one: the first bar is MULTIPLAYER.
        move_to(display, pid, BAR_X, bar_y(0))
        xmouse(display, pid, "click", "5")
        time.sleep(1.0)
        xmouse(display, pid, "click", "1")
        ok &= check(one.wait_for(r"start screen page: MULTIPLAYER\n", 10) is not None,
                    "the wheel scrolls the first page, and a click on its first bar opens MULTIPLAYER")
        xmouse(display, pid, "click", "3")
        ok &= check(one.wait_for(r"page: MULTIPLAYER\n(.|\n)*page: MAIN\n", 10) is not None,
                    "a right click goes back")
        # LEVEL EDITOR, EDIT LEVEL, five notches of the wheel, and the third bar shown: Hub 8 (level 7).
        move_to(display, pid, BAR_X, bar_y(2))
        xmouse(display, pid, "click", "1")
        ok &= check(one.wait_for(r"start screen page: LEVEL EDITOR\n", 10) is not None, "a click opens LEVEL EDITOR")
        move_to(display, pid, BAR_X, bar_y(1))
        xmouse(display, pid, "click", "1")
        ok &= check(one.wait_for(r"start screen page: EDIT LEVEL\n", 10) is not None, "a click opens EDIT LEVEL")
        move_to(display, pid, BAR_X, bar_y(4))
        xmouse(display, pid, "click", "--repeat", "5", "--delay", "120", "5")
        time.sleep(1.0)
        xmouse(display, pid, "click", "--repeat", "2", "--delay", "120", "4")
        time.sleep(1.0)
        xmouse(display, pid, "click", "--repeat", "2", "--delay", "120", "5")
        time.sleep(1.0)
        if shots:
            subprocess.run(["import", "-window", window_of(pid, display), os.path.join(shots, "menu-mouse-wheel.png")],
                           env=dict(os.environ, DISPLAY=display), stderr=subprocess.DEVNULL)
        move_to(display, pid, BAR_X, bar_y(2))
        xmouse(display, pid, "click", "1")
        m = one.wait_for(r"player 1 of \d+, level (\d+), deadline \d+, input delay (\d+), level editor", 90)
        ok &= check(m is not None and m.group(1) == "7",
                    "five notches down, two up and two down scroll EDIT LEVEL by five, and a click on the third bar "
                    "starts Hub 8 (level %s)" % (m and m.group(1)))
    finally:
        one.stop()
    return ok


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--rom", default=os.environ.get("GLOVER_ROM"))
    p.add_argument("--exe", default="weemitt/build/studio64/weemitt-studio")
    p.add_argument("--lobby", default="build/lobby")
    p.add_argument("--rounds", type=int, default=10)
    p.add_argument("--shots", default=None)
    p.add_argument("--only", default=None, help="walk, modes, rounds, editor, mods, single or mouse")
    args = p.parse_args()
    if not args.rom or not os.path.exists(args.rom):
        print("menu: skipped, no ROM (set GLOVER_ROM)")
        return 0
    if not shutil.which("Xvfb") or not shutil.which("xdotool"):
        print("menu: skipped, no Xvfb or xdotool")
        return 0
    args.exe = os.path.abspath(args.exe)
    args.rom = os.path.abspath(args.rom)
    work = tempfile.mkdtemp(prefix="g64menu-")
    shots = args.shots or os.path.join(work, "shots")
    os.makedirs(shots, exist_ok=True)
    rd, wr = os.pipe()
    # Xvfb writes its number to the pipe again each time it resets, and stops when it can't. The pipe stays open
    # until the test ends, and -noreset keeps it from resetting when the programs leave for a moment.
    xvfb = subprocess.Popen(["Xvfb", "-noreset", "-displayfd", str(wr), "-screen", "0", "1920x1080x24"], pass_fds=(wr,),
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.close(wr)
    display = ":" + os.read(rd, 16).decode().strip()
    lobby = subprocess.Popen([os.path.abspath(args.lobby)],
                             env=dict(os.environ, PORT=str(LOBBY_PORT), LOBBY_RELAY_PORT=str(RELAY_PORT)),
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(1)
    ok = True
    try:
        if args.only in (None, "walk"):
            ok &= walk(args, work, display, shots)
            ok &= windows(args, work, display, shots)
            ok &= hosting(args, work, display, shots)
        if args.only in (None, "modes"):
            ok &= modes(args, work, display)
        if args.only in (None, "editor"):
            ok &= editor(args, work, display, shots)
        if args.only in (None, "mods"):
            ok &= mods(args, work, display, shots)
        if args.only in (None, "single"):
            ok &= single(args, work, display, shots)
            ok &= no_start(args, work, display, shots)
        if args.only in (None, "mouse"):
            ok &= mouse(args, work, display, shots)
        if args.only in (None, "rounds"):
            ok &= rounds(args, work, display)
    finally:
        lobby.terminate()
        xvfb.terminate()
        if args.shots:
            print("menu: pictures in %s" % shots)
        shutil.rmtree(work, ignore_errors=True)
    print("menu: %s" % ("passed" if ok else "FAILED"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
