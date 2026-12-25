#!/usr/bin/env python3
"""Touch smoke test of the APK on an emulator (CI job "emulator").

  emulator_touch_test.py <apk> [outdir]

Installs and starts the app, answers the start-up questions by tapping
their buttons, then taps the eight direction-pad arrows and the map, and
checks with the app's input trace (log tag nethackfa at DEBUG) that the
game received direction codes and map clicks and that the hero moved,
and that nothing crashed (no FATAL EXCEPTION, process alive).
"""
import os
import re
import subprocess
import sys
import time
import xml.etree.ElementTree as ET

PKG = "ir.ahuracode.nethackfa"
APK = sys.argv[1]
OUT = sys.argv[2] if len(sys.argv) > 2 else "emulator-out"
os.makedirs(OUT, exist_ok=True)


def adb(*a, check=True, text=True):
    r = subprocess.run(["adb", *a], capture_output=True, text=text, timeout=120)
    if check and r.returncode != 0:
        raise RuntimeError("adb %s: %s %s" % (" ".join(a), r.stdout, r.stderr))
    return r.stdout


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def dump():
    for _ in range(5):
        adb("shell", "rm", "-f", "/sdcard/ui.xml", check=False)
        adb("shell", "uiautomator", "dump", "/sdcard/ui.xml", check=False)
        x = adb("exec-out", "cat", "/sdcard/ui.xml", check=False)
        if x.strip().startswith("<?xml"):
            try:
                return ET.fromstring(x.encode("utf-8"))
            except ET.ParseError:
                pass
        time.sleep(1)
    return None


def nodes(root):
    return [] if root is None else list(root.iter("node"))


def center(n):
    x1, y1, x2, y2 = map(int, re.findall(r"\d+", n.get("bounds")))
    return (x1 + x2) // 2, (y1 + y2) // 2


def bounds(n):
    return tuple(map(int, re.findall(r"\d+", n.get("bounds"))))


def tap(n_or_xy, long=False):
    x, y = center(n_or_xy) if not isinstance(n_or_xy, tuple) else n_or_xy
    if long:
        adb("shell", "input", "swipe", str(x), str(y), str(x), str(y), "800")
    else:
        adb("shell", "input", "tap", str(x), str(y))


def text(n):
    return (n.get("text") or "").replace("\u2066", "").replace("\u2069", "")


def find(ns, pred):
    for n in ns:
        if n.get("package") == PKG and pred(n):
            return n
    return None


def trace():
    return adb("logcat", "-d", "-v", "brief", "-s", "nethackfa:D", check=False)


def cursor():
    c = re.findall(r"cursor (\d+),(\d+)", trace())
    return tuple(map(int, c[-1])) if c else None


def keys_received():
    return [int(k) for k in re.findall(r"key (-?\d+) mode=", trace())]


def fatal():
    full = adb("logcat", "-d", "-v", "brief", check=False)
    bad = [l for l in full.splitlines() if "FATAL EXCEPTION" in l or ("Fatal signal" in l and PKG in full)]
    return bad


def handle_dialogs(max_rounds=12):
    """Answers whatever question or dialog is up; True when the game waits
    for a command (direction pad shown, nothing else open)."""
    for _ in range(max_rounds):
        ns = nodes(dump())
        texts = [text(n) for n in ns if n.get("package") == PKG]
        # the hero's name (a text dialog): type one and confirm
        edit = find(ns, lambda n: n.get("class") == "android.widget.EditText"
                    and bounds(n)[2] - bounds(n)[0] > 50)
        if edit is not None:
            log("name: typing Touch")
            tap(edit)
            time.sleep(0.5)
            adb("shell", "input", "text", "Touch")
            time.sleep(0.5)
            ok = find(ns, lambda n: n.get("resource-id") == "android:id/button1")
            if ok is not None:
                tap(ok)
            else:
                adb("shell", "input", "keyevent", "66")
            time.sleep(2)
            continue
        # a menu (ListView): decline the tutorial, else pick "y" or the first item
        items = [n for n in ns if n.get("package") == PKG and n.get("class") == "android.widget.TextView"
                 and re.match(r"^. - ", text(n))]
        if items:
            want = "n - " if any("آموزش" in t for t in texts) else "y - "
            pick = next((n for n in items if text(n).startswith(want)), items[0])
            log("menu: tap", text(pick)[:40])
            tap(pick)
            time.sleep(1.5)
            continue
        yes = find(ns, lambda n: "(y)" in text(n))
        if yes is not None:
            log("question: tap", text(yes))
            tap(yes)
            time.sleep(1.5)
            continue
        more = find(ns, lambda n: text(n).startswith("ادامه") or text(n).startswith("More"))
        if more is not None:
            tap(more)
            time.sleep(1)
            continue
        close = find(ns, lambda n: text(n) in ("بستن", "تأیید", "لغو", "Close", "OK"))
        if close is not None and find(ns, lambda n: n.get("resource-id") == "android:id/button1") is not None:
            log("dialog: tap", text(close))
            tap(close)
            time.sleep(1)
            continue
        # the prompt bar's cancel ("لغو (Esc)"), not the command bar's "Esc"
        esc = find(ns, lambda n: text(n) == "لغو (Esc)")
        if esc is not None:
            log("prompt: tap", text(esc))
            tap(esc)
            time.sleep(1)
            continue
        if find(ns, lambda n: text(n) == "→") is not None:
            return True
        time.sleep(2)
    return False


def main():
    adb("wait-for-device")
    adb("install", "-r", "-g", APK)
    adb("shell", "setprop", "log.tag.nethackfa", "DEBUG")
    # run the app in Persian (right-to-left UI), as its players do
    adb("shell", "cmd", "locale", "set-app-locales", PKG, "--locales", "fa-IR", check=False)
    adb("logcat", "-c")
    adb("shell", "am", "start", "-W", "-n", PKG + "/.MainActivity")
    ok = False
    t0 = time.time()
    while time.time() - t0 < 240 and not ok:
        ok = handle_dialogs()
    adb("shell", "screencap", "-p", "/sdcard/start.png", check=False)
    adb("pull", "/sdcard/start.png", OUT + "/start.png", check=False)
    if not ok:
        raise SystemExit("game never reached the command prompt")
    log("ready; cursor", cursor(), "; Persian UI:", find(nodes(dump()), lambda n: text(n) == "جهت‌ها") is not None)

    # 1. the direction pad: 8 arrows
    positions = [cursor()]
    before = len(keys_received())
    for arrow in ["→", "←", "↓", "↑", "↘", "↖", "↙", "↗"]:
        ns = nodes(dump())
        b = find(ns, lambda n: text(n) == arrow)
        if b is None:
            handle_dialogs()
            ns = nodes(dump())
            b = find(ns, lambda n: text(n) == arrow)
        if b is None:
            raise SystemExit("direction button %s not found" % arrow)
        tap(b)
        time.sleep(1.2)
        handle_dialogs(4)
        positions.append(cursor())
    got = keys_received()[before:]
    dirs = [k for k in got if 0x10100 <= k < 0x10120]
    log("pad: keys", got, "positions", positions)
    if len(dirs) < 6:
        raise SystemExit("direction pad: only %d direction codes reached the game: %s" % (len(dirs), got))
    if len(set(p for p in positions if p)) < 2:
        raise SystemExit("direction pad: the hero never moved: %s" % positions)

    # 2. the map: taps around the middle of the view
    ns = nodes(dump())
    m = find(ns, lambda n: n.get("content-desc") == "map")
    if m is None:
        raise SystemExit("map view not found")
    x1, y1, x2, y2 = bounds(m)
    before = len(keys_received())
    for fx, fy in [(0.5, 0.5), (0.3, 0.5), (0.7, 0.5), (0.5, 0.3), (0.5, 0.7)]:
        tap((int(x1 + (x2 - x1) * fx), int(y1 + (y2 - y1) * fy)))
        time.sleep(1.5)
        handle_dialogs(4)
    got = keys_received()[before:]
    clicks = [k for k in got if k < 0]
    log("map: keys", got, "cursor", cursor())
    if not clicks:
        raise SystemExit("map taps: no click reached the game: %s" % got)

    # 3. a long press on the map (look) and a long press on an arrow (run)
    tap((int(x1 + (x2 - x1) * 0.5), int(y1 + (y2 - y1) * 0.5)), long=True)
    time.sleep(1.5)
    handle_dialogs(4)
    b = find(nodes(dump()), lambda n: text(n) == "→")
    if b is not None:
        tap(b, long=True)
        time.sleep(1.5)
        handle_dialogs(4)

    adb("shell", "screencap", "-p", "/sdcard/end.png", check=False)
    adb("pull", "/sdcard/end.png", OUT + "/end.png", check=False)
    bad = fatal()
    alive = adb("shell", "pidof", PKG, check=False).strip()
    if bad:
        raise SystemExit("crash in logcat: %s" % bad[:5])
    if not alive:
        raise SystemExit("app process is gone")
    log("OK: %d direction codes, %d map clicks, hero positions %s" % (len(dirs), len(clicks), positions))


try:
    main()
finally:
    with open(os.path.join(OUT, "logcat.txt"), "w") as f:
        f.write(adb("logcat", "-d", "-v", "threadtime", check=False))
