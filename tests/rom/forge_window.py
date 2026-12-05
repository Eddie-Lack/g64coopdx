#!/usr/bin/env python3
"""The Forge's edit mode in the real window, under Xvfb.

Seven rounds:

1. A player alone with the sample pack in the level editor (--try-pack), with the keyboard and the mouse, as xdotool
   gives them: edit mode is on at the start, a click picks the raft under the cursor, D moves it, G sets its snap and E turns it, R
   resets the turn, Ctrl+Z undoes, a number typed in the panel moves it, Tab switches back. The log must have a line for each, in that order. The panel
   must be in the picture (this check needs ImageMagick's import and convert, and is left out without them). Then
   the pack that the player saved plays in the level editor: a save with nothing changed writes no change, and a
   delete or an undo on a locked object is refused.
2. The same player with a two-stick pad (WEEMITT_VIRTUAL_PADS and WEEMITT_VIRTUAL_PLAN): Back to play and Back to edit
   mode, A, the left stick, the right trigger, X, the right bumper, Y, the D-pad, B, Back.
3. A host in the level editor in the hub (--edit-level 0) invites friends (G64_TEST_INVITE presses the pause menu's
   Invite), and a joiner comes in with the room code. The joiner is in edit mode once the game lets it, picks an object
   (G64_TEST_FORGE_PICK names it, as nothing may be under the cursor), moves it and switches back. The host, in edit
   mode since the start, then does the same. Both programs must end with 0 desyncs, and the host with 0 hash
   mismatches.
4. The canvas (--canvas) invites a joiner, once without a pack and once with one of its own: the joiner makes the
   canvas from its own ROM, with the session's seed, and plays with no desync. The canvas saved with Ctrl+S plays the
   canvas's song.
5. A game of MULTIPLAYER has no edit mode: the joiner's Tab does nothing.
6. Back sides and the wheel, on the canvas: the edit camera starts under the floor (G64_TEST_EDITCAM) and looks up.
   With Back sides on (the start), the floor's underside shows; a click on the panel's box turns it off, and the
   picture shows the sky through the floor. Play mode never draws back sides. In play mode the mouse's wheel steps the
   camera's distance: toward the player to the farthest step, away from the player back.
7. Which packs a host sends: a Forge save of the sample pack travels, and the joiner plays it. A Forge save of the
   game's own hub stays on this machine: HOST GAME marks it, and SOLO plays it.

    tests/rom/forge_window.py --rom ROM --exe weemitt/build/studio64/weemitt-studio --lobby build/lobby [--shots DIR]

It needs the ROM, Xvfb and xdotool, and skips without them. --shots keeps pictures of each step in DIR.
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
import startscreen
from startscreen import Program, check, meet, window_of, screenshot

SHOTS = None


def shot(display, name):
    if SHOTS and shutil.which("import"):
        subprocess.run(["import", "-window", "root", os.path.join(SHOTS, name + ".png")],
                       env=dict(os.environ, DISPLAY=display), stderr=subprocess.DEVNULL)


def settle(seconds):
    """A wait for the window to draw before a picture: only with --shots."""
    if SHOTS:
        time.sleep(seconds)


def wait_checks(program, least=21, seconds=60):
    """Waits until the host's newest status line counts at least `least` hash checks."""
    end = time.time() + seconds
    while time.time() < end:
        counts = re.findall(r"(\d+) hash checks", program.log())
        if counts and int(counts[-1]) >= least:
            return True
        time.sleep(0.5)
    return False


def xdo(display, *words):
    subprocess.run(["xdotool"] + list(words), env=dict(os.environ, DISPLAY=display), stderr=subprocess.DEVNULL)


def hold(display, key, seconds):
    xdo(display, "keydown", key)
    time.sleep(seconds)
    xdo(display, "keyup", key)


def in_order(text, lines):
    """True when each of the patterns is in the text, after the one before it."""
    at = 0
    for line in lines:
        m = re.compile(line).search(text, at)
        if not m:
            return False, line
        at = m.end()
    return True, None


def clean_end(program, host=True):
    """The last status line of a program's log: no desyncs, and on the host no hash mismatches."""
    lines = re.findall(r"frame \d+, .*?(\d+) desyncs(?:.*?(\d+) hash checks, (\d+) mismatches)?", program.log())
    if not lines:
        return False
    desyncs, checks, mismatches = lines[-1]
    return desyncs == "0" and (not host or (int(checks or 0) > 20 and mismatches == "0"))


def panel_drawn(display, wid):
    """The panel is dark and stands in the picture's top right corner, where the sample level has bright sky."""
    if not shutil.which("import") or not shutil.which("convert"):
        return None
    env = dict(os.environ, DISPLAY=display)
    out = subprocess.run("import -window %s png:- | convert png:- -gravity NorthEast -crop 90x16+16+14 +repage "
                         "-colorspace Gray -format '%%[fx:mean]' info:" % wid, shell=True, env=env,
                         stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout.decode().strip()
    try:
        return float(out) < 0.35
    except ValueError:
        return False


def alone_keys(args, work, display):
    ok = True
    one = Program(args, work, "forge-keys", display, {"WEEMITT_WINDOW_SIZE": "960x720"},
                  ["--try-pack", "packs/garib-island"])
    try:
        ok &= check(one.wait_for(r"level 10, frame 300", 90, "log") is not None, "the pack's level plays")
        wid = window_of(one.proc.pid, display)
        xdo(display, "windowfocus", "--sync", wid)
        shot(display, "keys-0-start")
        ok &= check(one.wait_for(r"forge: parked", 60, "log") is not None, "edit mode is on at the start")
        time.sleep(1.5)
        drawn = panel_drawn(display, wid)
        if drawn is not None:
            ok &= check(drawn, "the panel is in the picture")
        shot(display, "keys-1-edit")
        # The raft lies in front of the glove's start, under the picture's middle.
        xdo(display, "mousemove", "--window", wid, "480", "520")
        time.sleep(0.5)
        shot(display, "keys-2-aim")
        xdo(display, "click", "1")
        ok &= check(one.wait_for(r"forge: picked \w+ raft", 10, "log") is not None, "a click picks the raft")
        time.sleep(0.5)
        shot(display, "keys-3-picked")
        hold(display, "d", 1.0)
        hold(display, "space", 0.6)
        ok &= check(one.wait_for(r"forge: moved", 10, "log") is not None, "D and Space move it")
        time.sleep(0.5)
        shot(display, "keys-4-moved")
        for _ in range(3):
            xdo(display, "key", "g")
            time.sleep(0.2)
        xdo(display, "key", "e")
        ok &= check(one.wait_for(r"forge: turned \w+ to (90|270)\.0", 10, "log") is not None,
                    "G sets the snap to 90 and E turns it a quarter")
        time.sleep(0.8)
        shot(display, "keys-5-turned")
        xdo(display, "key", "r")
        ok &= check(one.wait_for(r"forge: turned \w+ to 0\.0", 10, "log") is not None, "R resets the turn")
        time.sleep(0.8)
        xdo(display, "key", "ctrl+z")
        ok &= check(one.wait_for(r"forge: undone", 10, "log") is not None, "Ctrl+Z undoes")
        time.sleep(0.8)
        shot(display, "keys-6-undone")
        xdo(display, "key", "ctrl+y")
        time.sleep(0.8)
        # A number typed in the panel's X field. Enter is also Start: held a moment, as a hand holds it, it must not
        # open the pause menu, where the edit keys do nothing.
        xdo(display, "mousemove", "--window", wid, "850", "66")
        time.sleep(0.3)
        xdo(display, "click", "1")
        time.sleep(0.3)
        xdo(display, "key", "ctrl+a")
        xdo(display, "type", "50")
        hold(display, "Return", 0.4)
        ok &= check(one.wait_for(r"forge: moved \w+ to 50\.0", 10, "log") is not None,
                    "a number typed in the panel moves the raft")
        time.sleep(1.0)
        turns = one.log().count("forge: turned")
        xdo(display, "key", "e")
        time.sleep(1.0)
        ok &= check(one.log().count("forge: turned") == turns + 1, "the Enter that ended the number opens no pause menu")
        shot(display, "keys-6b-typed")
        ok &= stage2_keys(one, display, wid)
        # The right button on nothing drops the raft; held, it turns the camera.
        xdo(display, "mousemove", "--window", wid, "200", "600", "click", "3")
        time.sleep(0.4)
        xdo(display, "mousedown", "3")
        time.sleep(0.2)
        xdo(display, "mousemove_relative", "--", "80", "-20")
        time.sleep(0.3)
        xdo(display, "mouseup", "3")
        hold(display, "w", 0.6)
        shot(display, "keys-7-fly")
        xdo(display, "key", "Tab")
        ok &= check(one.wait_for(r"forge: edit off at", 10, "log") is not None, "Tab switches back to play")
        settle(3)
        shot(display, "keys-8-back")
        good, missing = in_order(one.log(), [r"forge: edit on", r"forge: picked", r"forge: moved", r"forge: turned",
                                             r"forge: turned \w+ to 0\.0", r"forge: undone", r"forge: edit off"])
        ok &= check(good, "the log has the steps in order" + ("" if good else " (missing: %s)" % missing))
        ok &= check("refused" not in one.log(), "nothing was refused")
        one.wait_for(r"NEVER", 4, "log")
        ok &= check(clean_end(one), "alone with the keys: no desyncs and no hash mismatches")
        saved = re.search(r'forge: saved "Forge Atlantis 1" to (\S+) ', one.log())
        raft = re.search(r"forge: picked (\w+) raft", one.log())
    finally:
        one.stop()
    if saved:
        SAVED["sample"] = saved.group(1)
        ok &= saved_pack(args, work, display, saved.group(1), raft.group(1) if raft else "0000")
    return ok


def stage2_keys(one, display, wid):
    """Stage 2 with the keyboard: the palette, an add of each kind that the sample level's banks hold, a copy, a
    lock, a delete with its undo, and a save. The raft is picked when it starts."""
    ok = True
    xdo(display, "key", "f")
    ok &= check(one.wait_for(r"forge: palette open", 10, "log") is not None, "F opens the palette")
    time.sleep(0.6)
    shot(display, "keys-s2-1-palette")
    # The garibs' tab: two to the right of the platforms'. Then the second row.
    xdo(display, "key", "Right")
    time.sleep(0.2)
    xdo(display, "key", "Right")
    time.sleep(0.2)
    xdo(display, "key", "Down")
    time.sleep(0.5)
    shot(display, "keys-s2-2-garibs")
    xdo(display, "key", "Return")
    ok &= check(one.wait_for(r"forge: added 2\w\w\w", 15, "log") is not None, "Enter adds the chosen garib")
    ok &= check(one.wait_for(r"forge: picked 2\w\w\w", 10, "log") is not None, "the new garib is picked")
    time.sleep(0.8)
    shot(display, "keys-s2-3-added")
    hold(display, "space", 0.5)
    xdo(display, "key", "c")
    ok &= check(one.wait_for(r"forge: copy 2\w\w\w at", 10, "log") is not None, "C asks for a copy of it")
    time.sleep(1.5)
    ok &= check(len(re.findall(r"forge: added 2", one.log())) == 2, "the copy is added")
    xdo(display, "key", "l")
    ok &= check(one.wait_for(r"forge: lock 2\w\w\w done", 10, "log") is not None, "L locks the picked garib")
    time.sleep(0.6)
    shot(display, "keys-s2-4-locked")
    moves = one.log().count("forge: moved")
    hold(display, "d", 0.6)
    time.sleep(0.6)
    ok &= check(one.log().count("forge: moved") == moves, "a locked garib does not move")
    xdo(display, "key", "l")
    ok &= check(one.wait_for(r"forge: unlock 2\w\w\w done", 10, "log") is not None, "L unlocks it")
    time.sleep(0.4)
    xdo(display, "key", "Delete")
    ok &= check(one.wait_for(r"forge: delete 2\w\w\w done", 10, "log") is not None, "Delete deletes it")
    time.sleep(0.6)
    shot(display, "keys-s2-5-deleted")
    undone = one.log().count("forge: undone")
    xdo(display, "key", "ctrl+z")
    time.sleep(1.2)
    ok &= check(one.log().count("forge: undone") == undone + 1, "Ctrl+Z brings it back")
    # A platform and an enemy from the palette, which is still open: the tab, then the first row.
    ok &= check(one.log().count("forge: palette") == 1, "the palette stays open after an add")
    xdo(display, "key", "Left")
    time.sleep(0.2)
    xdo(display, "key", "Left")
    time.sleep(0.5)
    shot(display, "keys-s2-6-platforms")
    xdo(display, "key", "Return")
    ok &= check(one.wait_for(r"forge: added 0\w\w\w", 15, "log") is not None, "a platform is added from the palette")
    time.sleep(1.0)
    xdo(display, "key", "e")
    time.sleep(0.8)
    shot(display, "keys-s2-7-platform")
    xdo(display, "key", "Right")
    time.sleep(0.4)
    xdo(display, "key", "Return")
    ok &= check(one.wait_for(r"forge: added 1\w\w\w", 15, "log") is not None, "an enemy is added from the palette")
    time.sleep(1.0)
    shot(display, "keys-s2-8-enemy")
    xdo(display, "key", "ctrl+s")
    ok &= check(one.wait_for(r'forge: saved "Forge Atlantis 1" to \S+ \(\d+ changes', 10, "log") is not None,
                "Ctrl+S saves the level as a pack")
    time.sleep(0.5)
    shot(display, "keys-s2-9-saved")
    # Esc closes the palette, and opens no menu: the edit keys still work after it.
    xdo(display, "key", "Escape")
    ok &= check(one.wait_for(r"forge: palette closed", 10, "log") is not None, "Esc closes the palette")
    time.sleep(0.5)
    # The new enemy has no snap: E turns it while it is held.
    turns = one.log().count("forge: turned")
    hold(display, "e", 0.5)
    time.sleep(1.0)
    ok &= check(one.log().count("forge: turned") > turns, "Esc opened no menu: E still turns the picked enemy")
    shot(display, "keys-s2-10-closed")
    return ok


def refusals(two, display, wid):
    """What is refused, and what a refusal leaves: a locked object's delete keeps the pick, the undo of a step on a
    locked object keeps the step, a name with a y in it stays in its field, and an add with nothing picked stands
    on the ground. The raft is picked when it starts."""
    ok = True
    hold(display, "d", 0.6)
    ok &= check(two.wait_for(r"forge: moved", 10, "log") is not None, "the raft moves")
    time.sleep(0.8)
    xdo(display, "key", "l")
    ok &= check(two.wait_for(r"forge: lock 0\w\w\w done", 10, "log") is not None, "L locks the raft")
    time.sleep(0.5)
    xdo(display, "key", "Delete")
    ok &= check(two.wait_for(r"forge: delete refused here", 10, "log") is not None, "Delete of the locked raft is refused")
    time.sleep(0.4)
    shot(display, "refused-1-delete")
    xdo(display, "key", "ctrl+z")
    ok &= check(two.wait_for(r"forge: undo refused here: \w+ is locked", 10, "log") is not None,
                "the undo of the locked raft's move is refused")
    time.sleep(0.4)
    shot(display, "refused-2-undo")
    xdo(display, "key", "l")
    ok &= check(two.wait_for(r"forge: unlock 0\w\w\w done", 10, "log") is not None,
                "the raft is still picked after the refused delete: L unlocks it")
    time.sleep(0.5)
    undone = two.log().count("forge: undone")
    xdo(display, "key", "ctrl+z")
    time.sleep(1.2)
    ok &= check(two.log().count("forge: undone") == undone + 1, "the step is still there: Ctrl+Z undoes the move now")
    # A name with the chat key's letter in it.
    at = re.findall(r"forge: name field at (\d+) (\d+)", two.log())
    if at:
        xdo(display, "mousemove", "--window", wid, at[-1][0], at[-1][1])
        time.sleep(0.3)
        xdo(display, "click", "1")
        time.sleep(0.6)
        xdo(display, "keydown", "ctrl")
        time.sleep(0.1)
        xdo(display, "key", "a")
        time.sleep(0.1)
        xdo(display, "keyup", "ctrl")
        time.sleep(0.3)
        xdo(display, "type", "--delay", "40", "My yard by Yoyo")
        time.sleep(0.4)
        shot(display, "refused-3-name")
        hold(display, "Return", 0.3)
        time.sleep(0.5)
        xdo(display, "key", "ctrl+s")
        ok &= check(two.wait_for(r'forge: saved "My yard by Yoyo" to', 10, "log") is not None,
                    "a name with a y in it is typed into the field and saved")
        time.sleep(0.8)
        shot(display, "refused-4-saved-over")
    else:
        ok &= check(False, "the log says where the name's field is")
    # Nothing picked: the new garib stands on the ground, not under it. The sample level's sand lies at about 0.
    xdo(display, "mousemove", "--window", wid, "200", "600", "click", "3")
    time.sleep(0.5)
    xdo(display, "key", "f")
    time.sleep(0.4)
    xdo(display, "key", "Right")
    time.sleep(0.2)
    xdo(display, "key", "Right")
    time.sleep(0.3)
    xdo(display, "key", "Return")
    m = two.wait_for(r"forge: add 2\w\w\w at (-?\d+) (-?\d+) (-?\d+)", 15, "log")
    ok &= check(m is not None and int(m.group(2)) > -15, "an add with nothing picked stands on the ground" +
                ("" if m is None else " (at height %s)" % m.group(2)))
    time.sleep(1.0)
    shot(display, "refused-5-on-ground")
    xdo(display, "key", "Escape")
    time.sleep(0.4)
    return ok


def saved_pack(args, work, display, folder, raft):
    """The saved pack's folder holds a pack that the pack tool takes, and that plays."""
    ok = True
    ok &= check(os.path.exists(os.path.join(folder, "pack.txt")) and os.path.exists(os.path.join(folder, "level.lev")),
                "the saved pack's folder has pack.txt and level.lev")
    tool = os.path.join(os.path.dirname(os.path.abspath(args.lobby)), "g64pack")
    if os.path.exists(tool):
        r = subprocess.run([tool, "check", folder, "--rom", args.rom], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        ok &= check(r.returncode == 0, "the pack tool's check takes the saved pack")
        if r.returncode != 0:
            print(r.stdout.decode(errors="replace"))
    two = Program(args, work, "forge-saved", display, {"WEEMITT_WINDOW_SIZE": "960x720", "G64_TEST_FORGE_PICK": raft,
                                                       "G64_TEST_FORGE_PANEL": "1"},
                  ["--try-pack", folder])
    try:
        ok &= check(two.wait_for(r"level 10, frame 300", 90, "log") is not None, "the saved pack's level plays")
        time.sleep(1)
        shot(display, "saved-1-plays")
        ok &= check("can't be played" not in two.log() and "UNPLAYABLE" not in two.log(), "it is not marked unplayable")
        wid = window_of(two.proc.pid, display)
        xdo(display, "windowfocus", "--sync", wid)
        ok &= check(two.wait_for(r"forge: parked", 30, "log") is not None, "edit mode is on in the saved level")
        time.sleep(1.5)
        shot(display, "saved-2-edit")
        # A save with an object picked and nothing changed: the picked object is shown where the player holds it,
        # and the save must not take that for an edit.
        # The raft, by its ref: it is not under the cursor here.
        xdo(display, "mousemove", "--window", wid, "40", "700")
        time.sleep(0.4)
        xdo(display, "click", "1")
        picked = two.wait_for(r"forge: picked \w+ raft", 10, "log") is not None
        time.sleep(1.0)
        xdo(display, "key", "ctrl+s")
        ok &= check(two.wait_for(r"forge: saved .* \(0 changes", 10, "log") is not None and picked,
                    "a save with an untouched object picked writes no change")
        ok &= refusals(two, display, wid)
        two.wait_for(r"NEVER", 3, "log")
        ok &= check(clean_end(two), "the saved level: no desyncs and no hash mismatches")
    finally:
        two.stop()
    return ok


def alone_pad(args, work, display):
    ok = True
    # Frames of the game: Back to play (edit mode is on at the start), Back to edit mode, A on the raft, the left stick, the right trigger, X three times (snap 90), the right
    # bumper, Y, D-pad down and up, B, the left stick ahead, a click of the left stick, the right stick, Back.
    plan = ("b:4:200:203,b:4:300:303,b:0:340:343,a:0:360:390:32767,a:5:400:420:32767,b:2:430:432,b:2:440:442,b:2:450:452,"
            "b:10:460:462,b:3:480:482,b:12:500:502,b:11:520:522,b:1:540:542,a:1:550:570:-32767,b:7:575:577,"
            "a:2:580:590:20000,"
            # Stage 2: the right stick's click opens the palette, the D-pad goes to the garibs and one row down, A
            # adds, B closes the palette. A click of the left stick locks the new garib, and another unlocks it.
            # Then the palette again: Y copies, X deletes the copy, a click of the left stick does nothing, both
            # bumpers held for a second and a half save, B closes.
            "b:8:600:602,b:14:610:612,b:14:620:622,b:12:630:632,b:0:640:642,b:1:670:672,b:7:700:702,b:7:740:742,"
            "b:8:780:782,b:3:800:802,b:2:870:872,b:7:900:902,b:9:920:1100,b:10:920:1100,b:1:1120:1122,"
            "b:4:1150:1153")
    one = Program(args, work, "forge-pad", display,
                  {"WEEMITT_WINDOW_SIZE": "960x720", "WEEMITT_VIRTUAL_PADS": "1", "WEEMITT_VIRTUAL_PLAN": plan},
                  ["--try-pack", "packs/garib-island"])
    try:
        ok &= check(one.wait_for(r"forge: edit off at", 120, "log") is not None, "Back switches to play")
        ok &= check(one.wait_for(r"forge: picked \w+ raft", 120, "log") is not None,
                    "Back switches to edit mode again and A picks the raft at the picture's middle")
        shot(display, "pad-1-picked")
        ok &= check(one.wait_for(r"forge: turned \w+ to (90|270)\.0", 30, "log") is not None,
                    "X sets the snap and the right bumper turns a quarter")
        shot(display, "pad-2-turned")
        ok &= check(one.wait_for(r"forge: added 2\w\w\w", 40, "log") is not None,
                    "the palette, the D-pad and A add a garib")
        settle(1)
        shot(display, "pad-s2-1-added")
        ok &= check(one.wait_for(r"forge: saved ", 40, "log") is not None,
                    "both bumpers held with the palette open save")
        ok &= check(one.log().count("forge: saved ") == 1, "one save: the left stick's click saves nothing")
        shot(display, "pad-s2-2-saved")
        ok &= check(one.wait_for(r"forge: edit off at(.|\n)*forge: edit off at", 40, "log") is not None,
                    "Back switches back to play")
        settle(2)
        shot(display, "pad-3-back")
        good, missing = in_order(one.log(), [r"forge: palette open", r"forge: add 2", r"forge: added 2", r"forge: picked 2",
                                             r"forge: palette closed", r"forge: lock 2\w+ done", r"forge: unlock 2\w+ done", r"forge: palette open",
                                             r"forge: copy 2", r"forge: added 2", r"forge: delete 2\w+ done",
                                             r"forge: saved", r"forge: palette closed"])
        ok &= check(good, "the log has the pad's stage 2 steps in order" + ("" if good else " (missing: %s)" % missing))
        good, missing = in_order(one.log(), [r"forge: edit on", r"forge: edit off", r"forge: edit on",
                                             r"forge: picked", r"forge: moved", r"forge: moved",
                                             r"forge: turned", r"forge: turned \w+ to 0\.0", r"forge: undone",
                                             r"forge: undone", r"forge: edit off"])
        ok &= check(good, "the log has the pad's steps in order" + ("" if good else " (missing: %s)" % missing))
        one.wait_for(r"NEVER", 4, "log")
        ok &= check(clean_end(one), "alone with the pad: no desyncs and no hash mismatches")
    finally:
        one.stop()
    return ok


def two_players(args, work, display):
    ok = True
    # The level editor in the hub, alone. Invite opens a room at frame 60. The first hub enemy by its ref: kind 1,
    # place 0.
    host = Program(args, work, "forge-two-host", display, {"SDL_VIDEO_WINDOW_POS": "0,0", "G64_TEST_FORGE_PICK": "1000",
                                                           "G64_TEST_INVITE": "60"},
                   ["--name", "HOSTY", "--edit-level", "0"])
    joiner = None
    try:
        m = host.wait_for(r"Room code: ([A-Z0-9]{6})", 60)
        ok &= check(m is not None, "Invite gives the level editor a room code")
        ok &= check(re.search(r"player 1 of \d+, level 0, deadline \d+, input delay 0, level editor", host.text())
                    is not None, "the level editor starts alone with no input delay")
        if m is None:
            return ok
        joiner = Program(args, work, "forge-two-join", display, {"G64_LAUNCHER_AUTO": "join:" + m.group(1),
                                                                 "G64_TEST_FORGE_PICK": "1000",
                                                                 "SDL_VIDEO_WINDOW_POS": "640,0"}, ["--name", "BUDDY"])
        ok &= check(joiner.wait_for(r"player 2 of", 90, "log") is not None, "the joiner comes into the level editor")
        ok &= check(re.search(r"level editor", joiner.log()) is not None, "the joiner's game is the level editor")
        ok &= check(joiner.wait_for(r"level 0, frame 200", 90, "log") is not None, "the joiner plays in the hub")
        wid = window_of(joiner.proc.pid, display)
        # A joiner of the level editor asks for edit mode at once. The hub's opening holds the players for a while:
        # edit mode waits until the game lets the player edit.
        xdo(display, "windowfocus", "--sync", wid)
        ok &= check(joiner.wait_for(r"forge: edit on", 10, "log") is not None, "the joiner asks for edit mode")
        shot(display, "two-0-waiting")
        ok &= check(joiner.wait_for(r"forge: parked", 60, "log") is not None,
                    "the joiner is in edit mode once the hub's opening is over")
        time.sleep(1)
        shot(display, "two-1-edit")
        xdo(display, "mousemove", "--window", wid, "40", "400", "click", "1")
        ok &= check(joiner.wait_for(r"forge: picked 1000", 10, "log") is not None, "the joiner picks an object")
        time.sleep(1)
        shot(display, "two-2-picked")
        hold(display, "d", 1.0)
        hold(display, "space", 1.0)
        ok &= check(joiner.wait_for(r"forge: moved 1000", 10, "log") is not None, "the joiner moves it")
        time.sleep(1.5)
        shot(display, "two-3-moved")
        xdo(display, "key", "ctrl+z")
        ok &= check(joiner.wait_for(r"forge: undone", 10, "log") is not None, "the joiner undoes a move")
        # Stage 2: the joiner adds a garib beside the picked object, locks it, copies it and deletes the copy.
        time.sleep(0.5)
        xdo(display, "key", "f")
        time.sleep(0.4)
        xdo(display, "key", "Right")
        time.sleep(0.2)
        xdo(display, "key", "Right")
        time.sleep(0.3)
        xdo(display, "key", "Return")
        ok &= check(joiner.wait_for(r"forge: added 2\w\w\w", 15, "log") is not None, "the joiner adds a garib")
        time.sleep(1.0)
        shot(display, "two-3b-added")
        xdo(display, "key", "c")
        time.sleep(1.5)
        ok &= check(len(re.findall(r"forge: added 2", joiner.log())) == 2, "the joiner adds a copy of it")
        xdo(display, "key", "Delete")
        ok &= check(joiner.wait_for(r"forge: delete 2\w\w\w done", 10, "log") is not None, "the joiner deletes the copy")
        time.sleep(0.5)
        xdo(display, "key", "ctrl+z")
        time.sleep(1.0)
        xdo(display, "key", "ctrl+s")
        ok &= check(joiner.wait_for(r"forge: (saved|not saved)", 10, "log") is not None, "the joiner's save is answered")
        time.sleep(0.5)
        shot(display, "two-3c-saved")
        xdo(display, "key", "Tab")
        ok &= check(joiner.wait_for(r"forge: edit off at", 10, "log") is not None, "the joiner switches back")
        time.sleep(3)
        shot(display, "two-4-back")
        # The host edits too, while the joiner's glove is in play.
        hwid = window_of(host.proc.pid, display)
        # Without a window manager the windows lie on each other: the host's comes to the top for the mouse.
        xdo(display, "windowraise", hwid)
        xdo(display, "windowfocus", "--sync", hwid)
        ok &= check(host.wait_for(r"forge: parked", 10, "log") is not None, "the host is in edit mode since the start")
        time.sleep(1.5)
        xdo(display, "mousemove", "--window", hwid, "40", "400", "click", "1")
        ok &= check(host.wait_for(r"forge: picked 1000", 10, "log") is not None, "the host picks the same object")
        hold(display, "a", 1.0)
        ok &= check(host.wait_for(r"forge: moved 1000", 10, "log") is not None, "the host moves it")
        time.sleep(1.5)
        shot(display, "two-5-host-moved")
        xdo(display, "key", "Tab")
        ok &= check(host.wait_for(r"forge: edit off at", 10, "log") is not None, "the host switches back")
        time.sleep(6)
        shot(display, "two-6-host-back")
        ok &= check("refused" not in host.log(), "nothing of the host's was refused")
        if not ok:
            print("\n".join(l for l in joiner.log().splitlines() if "forge:" in l))
        hub = re.search(r'forge: saved "Forge Hub 1" to (\S+) ', joiner.log())
        if hub:
            SAVED["retail"] = hub.group(1)
        ok &= check(clean_end(joiner, host=False), "the joiner ends with no desyncs")
        ok &= check(clean_end(host), "the host ends with no desyncs and no hash mismatches")
    finally:
        if joiner:
            joiner.stop()
        host.stop()
    return ok


def canvas_invite(args, work, display, joiner_pack):
    """The canvas with a friend in two programs: the host starts --canvas and invites; the joiner comes in with the
    room code and makes the canvas from its own ROM. With joiner_pack, the joiner has a pack of its own, which the
    canvas doesn't use."""
    ok = True
    name = "canvas-pack" if joiner_pack else "canvas"
    host = Program(args, work, name + "-host", display, {"SDL_VIDEO_WINDOW_POS": "0,0", "G64_TEST_INVITE": "60"},
                   ["--name", "HOSTY", "--canvas"])
    joiner = None
    try:
        m = host.wait_for(r"Room code: ([A-Z0-9]{6})", 60)
        ok &= check(m is not None, "Invite gives the canvas a room code")
        if m is None:
            return ok
        joiner = Program(args, work, name + "-join", display, {"G64_LAUNCHER_AUTO": "join:" + m.group(1),
                                                               "SDL_VIDEO_WINDOW_POS": "640,0"},
                         ["--name", "BUDDY"] + (["--pack", "packs/garib-island"] if joiner_pack else []))
        j = joiner.wait_for(r"player 2 of \d+, level 38, deadline \d+, input delay (\d+), level editor", 90, "log")
        ok &= check(j is not None, "the joiner comes into the canvas" + (" with a pack of its own" if joiner_pack else ""))
        ok &= check(j is not None and int(j.group(1)) > 0, "the joiner plays with its own input delay (%s), the host "
                    "with none" % (j and j.group(1)))
        ok &= check(joiner.wait_for(r"the canvas: level 38 without its boss", 10, "log") is not None,
                    "the joiner makes the canvas from its own ROM")
        hs = re.search(r"song seed ([0-9a-f]+)", host.log())
        js = re.search(r"song seed ([0-9a-f]+)", joiner.log())
        ok &= check(hs is not None and js is not None and hs.group(1) == js.group(1),
                    "both have the session's seed (%s, %s)" % (hs and hs.group(1), js and js.group(1)))
        ok &= check(joiner.wait_for(r"level 38, frame 300", 90, "log") is not None, "the joiner plays the canvas")
        wait_checks(host)
        ok &= check(clean_end(joiner, host=False), "the joiner ends with no desyncs")
        ok &= check(clean_end(host), "the host ends with no desyncs and no hash mismatches")
    finally:
        if joiner:
            joiner.stop()
        host.stop()
    return ok


def canvas_saved(args, work, display):
    """The canvas saved with Ctrl+S: its folder gets canvas.txt, and the saved level plays the canvas's song, chosen by
    the session's seed, not level 38's boss song."""
    ok = True
    one = Program(args, work, "canvas-save", display, {"WEEMITT_WINDOW_SIZE": "960x720"}, ["--canvas"])
    folder = None
    try:
        ok &= check(one.wait_for(r"forge: parked", 90, "log") is not None, "the canvas starts in edit mode")
        wid = window_of(one.proc.pid, display)
        xdo(display, "windowfocus", "--sync", wid)
        time.sleep(1)
        xdo(display, "key", "ctrl+s")
        m = one.wait_for(r'forge: saved "Forge [^"]+" to (\S+) ', 20, "log")
        ok &= check(m is not None, "Ctrl+S saves the canvas")
        folder = m.group(1) if m else None
        ok &= check(folder is not None and os.path.exists(os.path.join(folder, "canvas.txt")),
                    "the saved canvas's folder has canvas.txt")
    finally:
        one.stop()
    if not folder:
        return ok
    two = Program(args, work, "canvas-saved", display, {"WEEMITT_WINDOW_SIZE": "960x720"}, ["--try-pack", folder])
    try:
        ok &= check(two.wait_for(r"level 38, frame 300", 90, "log") is not None, "the saved canvas plays")
        ok &= check(re.search(r"a save of the canvas: the canvas's song, song seed [0-9a-f]+", two.log()) is not None,
                    "the saved canvas plays the canvas's song")
    finally:
        two.stop()
    # A level 38 pack without canvas.txt is not the canvas: it keeps level 38's song.
    os.remove(os.path.join(folder, "canvas.txt"))
    three = Program(args, work, "canvas-unmarked", display, {"WEEMITT_WINDOW_SIZE": "960x720"}, ["--try-pack", folder])
    try:
        ok &= check(three.wait_for(r"level 38, frame 300", 90, "log") is not None, "the unmarked level 38 plays")
        ok &= check("a save of the canvas" not in three.log(), "without canvas.txt it is no canvas")
    finally:
        three.stop()
    return ok


def no_edit(args, work, display):
    """MULTIPLAYER: the host's game has no edit mode, and Tab does nothing."""
    ok = True
    host, joiner = meet(args, work, display, {"G64_LAUNCHER_START": "2", "SDL_VIDEO_WINDOW_POS": "0,0"},
                        {"SDL_VIDEO_WINDOW_POS": "640,0"}, "forge-none")
    if not host:
        return check(False, "the host gets a room code")
    try:
        ok &= check(joiner.wait_for(r"level 0, frame 200", 90, "log") is not None, "the joiner plays in the hub")
        ok &= check("level editor" not in host.log(), "a game of MULTIPLAYER is no level editor")
        wid = window_of(joiner.proc.pid, display)
        xdo(display, "windowraise", wid)
        xdo(display, "windowfocus", "--sync", wid)
        xdo(display, "key", "Tab")
        time.sleep(3)
        ok &= check("forge:" not in joiner.log(), "Tab does nothing in a game of MULTIPLAYER")
        ok &= check(clean_end(host), "the host ends with no desyncs and no hash mismatches")
    finally:
        joiner.stop()
        host.stop()
    return ok


def offer(args, work, display, folder, name, joins):
    """A host with a pack and a joiner without it. Returns the host's log once the joiner is in, or once the host
    has said whether it sends the pack."""
    host = Program(args, work, name + "-host", display, {"G64_LAUNCHER_AUTO": "host", "G64_LAUNCHER_START": "2"},
                   ["--name", "HOSTY", "--players", "3", "--pack", folder])
    joiner = None
    try:
        m = host.wait_for(r"Room code: ([A-Z0-9]{6})", 60)
        if not m:
            return "", False
        said = host.wait_for(r"can download it from this host|isn't sent to other players", 30) is not None
        joined = False
        if said and joins:
            joiner = Program(args, work, name + "-join", display,
                             {"G64_LAUNCHER_AUTO": "join:" + m.group(1), "G64_LAUNCHER_PACK": "yes"}, ["--name", "BUDDY"])
            joined = joiner.wait_for(r"player 2 of", 120, "log") is not None and \
                host.wait_for(r"level 0, frame 100", 60, "log") is not None
        return host.text() + host.log(), joined
    finally:
        if joiner:
            joiner.stop()
        host.stop()


def packs_travel(args, work, display, saved_sample, saved_retail):
    """Which packs a host sends to a joiner: a Forge save of the sample pack travels, and the joiner plays. A Forge
    save of one of the game's own levels holds game data and is not sent. cheats_window.py sends the sample pack
    itself."""
    ok = True
    if saved_sample:
        log, joined = offer(args, work, display, saved_sample, "travel-forge", True)
        ok &= check("can download it from this host" in log and joined,
                    "the host sends a Forge save of the sample pack, and the joiner plays with it")
    else:
        ok &= check(False, "there is a Forge save of the sample pack")
    # MULTIPLAYER, HOST GAME with each pack on the PACK bar: the start screen knows which one stays on this machine. Its START is
    # gray then, and its name orange.
    for folder, name, stays in (("packs/garib-island", "bar-sample", False), (saved_retail, "bar-retail", True)):
        if not folder:
            continue
        one = Program(args, work, name, display, {"G64_LAUNCHER_KEYS": "down,a,a", "WEEMITT_WINDOW_SIZE": "960x720"},
                      ["--pack", folder])
        try:
            m = one.wait_for(r"start screen: the pack (stays on this machine|can be sent)", 40)
            ok &= check(m is not None and (m.group(1) == "stays on this machine") == stays,
                        "HOST GAME marks a Forge save of the game's hub as a pack that stays on this machine" if stays
                        else "HOST GAME takes the sample pack as one that can be sent")
            settle(1.5)
            shot(display, "host-" + name)
        finally:
            one.stop()
    if saved_retail:
        # SOLO, the row after the gray START, plays the pack that stays on this machine: Down from PACK skips the gray START.
        one = Program(args, work, "bar-solo", display, {"G64_LAUNCHER_KEYS": "down,a,a,down,down,down,a"},
                      ["--pack", saved_retail])
        try:
            ok &= check(one.wait_for(r"player 1 of 2, level 0,", 60, "log") is not None,
                        "SOLO below the gray START plays the Forge save of the hub, in its level")
        finally:
            one.stop()
    if saved_retail:
        log, joined = offer(args, work, display, saved_retail, "travel-retail", False)
        ok &= check("holds most of level 0 of the ROM: the pack isn't sent to other players" in log,
                    "the host does not send a Forge save of the game's own hub")
    else:
        ok &= check(False, "there is a Forge save of the hub")
    return ok


def picture_change(a, b, box):
    """The mean difference of two pictures' pixels in a box, from 0 to 255."""
    w, h, pa = a
    _, _, pb = b
    x0, y0, x1, y1 = box
    total = n = 0
    for y in range(y0, y1, 2):
        for x in range(x0, x1, 2):
            i = (y * w + x) * 3
            total += abs(pa[i] - pb[i]) + abs(pa[i + 1] - pb[i + 1]) + abs(pa[i + 2] - pb[i + 2])
            n += 3
    return total / n if n else 0.0


def back_sides(args, work, display):
    """Back sides on and off under the canvas's floor, none in play mode, and the wheel's zoom in play mode."""
    ok = True
    one = Program(args, work, "forge-back", display,
                  {"WEEMITT_WINDOW_SIZE": "960x720", "G64_TEST_EDITCAM": "0,-150,0,0,0.9", "G64_TEST_FORGE_PANEL": "1"},
                  ["--canvas"])
    try:
        ok &= check(one.wait_for(r"forge: parked", 90, "log") is not None, "the canvas starts in edit mode")
        ok &= check(one.wait_for(r"forge: back sides drawn on", 20, "log") is not None,
                    "the edit view draws back sides at the start")
        box = one.wait_for(r"forge: back sides box at (\d+) (\d+)", 20, "log")
        ok &= check(box is not None, "the panel has the Back sides box")
        if box is None:
            return ok
        wid = window_of(one.proc.pid, display)
        xdo(display, "windowfocus", "--sync", wid)
        xdo(display, "mousemove", "--window", wid, "300", "650")
        time.sleep(1.5)
        # The panel settles in its first frames: the box's last place counts.
        box = list(re.finditer(r"forge: back sides box at (\d+) (\d+)", one.log()))[-1]
        on = screenshot(one.proc.pid, display)
        shot(display, "back-1-on")
        xdo(display, "mousemove", "--window", wid, box.group(1), box.group(2))
        time.sleep(0.4)
        xdo(display, "click", "1")
        ok &= check(one.wait_for(r"forge: back sides off", 10, "log") is not None, "a click on the box turns it off")
        ok &= check(one.wait_for(r"back sides drawn on(.|\n)*back sides drawn off", 10, "log") is not None,
                    "and the edit view draws none")
        xdo(display, "mousemove", "--window", wid, "300", "650")
        time.sleep(1.5)
        off = screenshot(one.proc.pid, display)
        shot(display, "back-2-off")
        if on and off:
            change = picture_change(on, off, (40, 200, 600, 650))
            ok &= check(change > 12.0, "the floor's underside shows with Back sides on, not with it off (%.1f)" % change)
        xdo(display, "mousemove", "--window", wid, box.group(1), box.group(2))
        time.sleep(0.4)
        xdo(display, "click", "1")
        ok &= check(one.wait_for(r"back sides drawn off(.|\n)*back sides drawn on", 10, "log") is not None,
                    "another click turns it on again")
        # Play mode: no back sides, and the wheel steps the camera.
        xdo(display, "key", "Tab")
        ok &= check(one.wait_for(r"forge: edit off at", 20, "log") is not None, "Tab switches to play")
        ok &= check(one.wait_for(r"forge: edit off at(.|\n)*back sides drawn off", 20, "log") is not None,
                    "play mode draws no back sides")
        time.sleep(3)
        xdo(display, "click", "5")
        time.sleep(1.5)
        xdo(display, "click", "5")
        time.sleep(1.5)
        xdo(display, "click", "4")
        time.sleep(1.5)
        xdo(display, "click", "4")
        time.sleep(1.5)
        steps = re.findall(r"wheel (-?\d+) at zoom step (\d)(, no zoom now)?", one.log())
        print("  the wheel: %s" % steps)
        ok &= check(steps[:4] == [("-1", "1", ""), ("-1", "2", ""), ("1", "2", ""), ("1", "1", "")],
                    "the wheel toward the player steps the camera to the farthest step (2) and stops there; away "
                    "from the player it steps back to 1")
        xdo(display, "key", "Tab")
        ok &= check(one.wait_for(r"forge: edit off at(.|\n)*back sides drawn on", 30, "log") is not None,
                    "back in edit mode, back sides show again")
    finally:
        one.stop()
    return ok


SAVED = {}


def main():
    global SHOTS
    p = argparse.ArgumentParser()
    p.add_argument("--rom", default=os.environ.get("GLOVER_ROM"))
    p.add_argument("--exe", required=True)
    p.add_argument("--lobby", required=True)
    p.add_argument("--shots")
    p.add_argument("--only", help="canvas: only the canvas with an invited friend; back: only back sides and the wheel")
    p.add_argument("--display", help="an X display that is running, such as :201; without it Xvfb starts one")
    args = p.parse_args()
    if not args.rom or not os.path.exists(args.rom):
        print("forge_window: skipped, no ROM (set GLOVER_ROM)")
        return
    for tool in ("Xvfb", "xdotool"):
        if shutil.which(tool) is None:
            print("forge_window: skipped, no %s" % tool)
            return
    SHOTS = args.shots
    if SHOTS:
        os.makedirs(SHOTS, exist_ok=True)
    work = tempfile.mkdtemp(prefix="forgewindow-")
    xvfb = None
    display = args.display
    if not display:
        rd, wr = os.pipe()
        # Xvfb writes its number to the pipe again each time it resets, and stops when it can't. The pipe stays open
        # until the test ends, and -noreset keeps it from resetting when the programs leave for a moment.
        xvfb = subprocess.Popen(["Xvfb", "-noreset", "-displayfd", str(wr), "-screen", "0", "1280x960x24"], pass_fds=(wr,),
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        os.close(wr)
        display = ":" + os.read(rd, 16).decode().strip()
    lobby = subprocess.Popen([args.lobby], env=dict(os.environ, PORT=str(startscreen.LOBBY_PORT),
                                                    LOBBY_RELAY_PORT=str(startscreen.RELAY_PORT)),
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    ok = True
    try:
        time.sleep(1)
        if args.only == "canvas":
            ok &= canvas_invite(args, work, display, False)
            ok &= canvas_invite(args, work, display, True)
            ok &= canvas_saved(args, work, display)
            raise StopIteration
        if args.only == "back":
            ok &= back_sides(args, work, display)
            raise StopIteration
        ok &= alone_keys(args, work, display)
        ok &= alone_pad(args, work, display)
        ok &= two_players(args, work, display)
        ok &= canvas_invite(args, work, display, False)
        ok &= canvas_invite(args, work, display, True)
        ok &= canvas_saved(args, work, display)
        ok &= no_edit(args, work, display)
        ok &= back_sides(args, work, display)
        ok &= packs_travel(args, work, display, SAVED.get("sample"), SAVED.get("retail"))
    except StopIteration:
        pass
    finally:
        lobby.terminate()
        lobby.wait()
        if xvfb:
            xvfb.terminate()
            xvfb.wait()
        shutil.rmtree(work, ignore_errors=True)
    print("forge_window: %s" % ("ok" if ok else "FAILED"))
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
