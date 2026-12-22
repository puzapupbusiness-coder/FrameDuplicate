"""Drives the test build in an emulator the way a person would, and reports what happened as GitHub annotations."""
import base64, functools, hashlib, http.server, json, os, re, subprocess, sys, tempfile, threading, time

APP = "app.frameduplicate.android"
HERE = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
PORT = 8124
results, failed = [], 0
started = time.time()


def annotate(kind, text):
    print("::%s::%s" % (kind, text.replace("%", "%25").replace("\r", "").replace("\n", "%0A")), flush=True)


def ok(what, good, detail=""):
    global failed
    line = "%s  %s%s" % ("ok   " if good else "FAIL ", what, "  (" + detail + ")" if detail else "")
    results.append(line)
    print("%5.0fs %s" % (time.time() - started, line), flush=True)
    if not good:
        failed += 1
        picture("after: " + what)
    return good


def adb(*a, timeout=60, binary=False):
    r = subprocess.run(["adb", *a], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
    return r.stdout if binary else r.stdout.decode("utf-8", "replace")


def sh(cmd, **k):
    return adb("shell", cmd, **k)


def log(since=0):
    return sh("logcat -d -v brief -s FDTEST:I AndroidRuntime:E").splitlines()[since:]


class Log:
    """What the app said from now on"""
    def __init__(self):
        self.at = len(log())

    def lines(self):
        return log(self.at)

    def wait(self, pattern, seconds=20):
        end = time.time() + seconds
        while True:
            for l in self.lines():
                m = re.search(pattern, l)
                if m:
                    return m
            if time.time() > end:
                return None
            time.sleep(0.5)


kept = []


def picture(title):
    kept.append((title, adb("exec-out", "screencap", "-p", binary=True)))
    print("picture:", title, flush=True)


def show_pictures():
    """All screenshots on one sheet, in annotations. GitHub cuts one after 4096 bytes and keeps ten of each kind."""
    with tempfile.TemporaryDirectory() as d:
        names = []
        for i, (title, png) in enumerate(kept[:14]):
            names.append("%s/%02d.png" % (d, i))
            open(names[-1], "wb").write(png)
        for size, quality in ((110000, 40), (80000, 35), (60000, 30), (45000, 25), (35000, 20), (25000, 15), (16000, 10)):
            subprocess.run(["montage", *names, "-resize", "%d@" % size, "-tile", "5x", "-geometry", "+3+3", "-background", "gray", "-quality", str(quality), d + "/all.webp"],
                           check=True, timeout=90)
            text = base64.b64encode(open(d + "/all.webp", "rb").read()).decode()
            if len(text) < 17 * 3900:
                break
    for i in range(0, len(text), 3900):
        annotate("notice" if i < 8 * 3900 else "warning", "SHEET %02d %s" % (i // 3900, text[i:i + 3900]))
    print("sheet:", ", ".join("%d %s" % (i + 1, t) for i, (t, _) in enumerate(kept)))


def nodes():
    """[text, description, enabled, left, top, right, bottom] of all that can be seen"""
    m = re.search(r"INSTRUMENTATION_RESULT: screen=(.*)", sh("am instrument -w app.fdtest.eyes/fdtest.Eyes"))
    try:
        return json.loads(m.group(1)) if m else []
    except ValueError:
        return []


def find(pattern):
    for n in nodes():
        if n[2] and (re.fullmatch(pattern, n[0], re.I) or re.fullmatch(pattern, n[1], re.I)):
            return n
    return None


def tap(pattern, seconds=20, scroll=False):
    """Taps what carries this text. False if it never appears."""
    end = time.time() + seconds
    turn = 0
    while time.time() < end:
        n = find(pattern)
        if n:
            sh("input tap %d %d" % ((n[3] + n[5]) // 2, (n[4] + n[6]) // 2))
            time.sleep(0.7)
            return True
        if scroll:
            turn += 1
            sh("input swipe 210 %d 210 %d 300" % ((720, 360) if turn % 6 < 4 else (360, 720)))
        time.sleep(0.6)
    print("not found:", pattern, [n[0] for n in nodes() if n[0]][:40])
    return False


def seen(pattern, seconds=10):
    end = time.time() + seconds
    while time.time() < end:
        for n in nodes():
            if re.search(pattern, n[0], re.I):
                return True
        time.sleep(0.5)
    return False


def open_app():
    sh("am start -W -n %s/.MainActivity" % APP)
    time.sleep(1)


def door(args):
    return sh("am broadcast -n %s/.TestDoor %s" % (APP, args))


def test_session():
    sh("appops set %s PROJECT_MEDIA allow" % APP)      # Android then answers "the whole screen" by itself
    open_app()
    picture("start screen")
    l = Log()
    tap("Start")
    ok("whole screen is noticed", l.wait(r"end WHOLE_SCREEN", 15) is not None)
    open_app()
    ok("and explained", seen("whole screen was chosen"))
    sh("appops set %s PROJECT_MEDIA default" % APP)

    l = Log()
    tap("Start")
    time.sleep(1)
    picture("Android's question")
    if not find("(Share )?(one|a single) app"):         # another choice is set: open the list and take ours
        tap("(Share )?(your )?entire screen", 5)
        tap("(Share )?(one|a single) app", 5)
        picture("Android's question, one app")
    if not tap(r"Start( now)?|Next|Share screen|Continue", 15):
        return ok("Android's question can be answered", False)
    if not ok("the game can be picked", tap("Test Game", 40, scroll=True)):
        return False
    if not ok("capture starts", l.wait(r"surface \d+x\d+", 20) is not None, "; ".join(x[-90:] for x in l.lines()[-4:])):
        return False
    m = l.wait(r"fps (\d+) -> ([1-9]\d*) analysis (\d+)", 40)
    ok("generated pictures come", m is not None, m.group(0) if m else "; ".join(x[-120:] for x in l.lines()[-6:]))
    ok("and are shown above the game", l.wait(r"overlay shown", 15) is not None)
    time.sleep(6)
    rates = [tuple(map(int, x)) for x in re.findall(r"fps (\d+) -> (\d+)", "\n".join(l.lines()))][-4:]
    more = [b > a * 1.3 for a, b in rates if a]
    results.append("info  FPS " + ", ".join("%d -> %d" % r for r in rates))
    ok("more pictures than the game makes", any(more)) if m and rates and 6 <= rates[-1][0] <= 25 else results.append("skip  more pictures than the game: the emulator's own speed decides here")
    picture("game with the overlay")

    t = Log()
    door("--es picture 100,60,30,60")
    ok("the picture page works while the game runs", t.wait("picture 100 60 30 60", 8) is not None and t.wait(r"fps \d+ -> [1-9]", 8) is not None)
    time.sleep(2)
    picture("game, enhanced")
    t = Log()
    door("--ei multiplier 1")
    time.sleep(3)
    rates = [tuple(map(int, x)) for x in re.findall(r"fps (\d+) -> (\d+)", "\n".join(t.lines()))][-3:]
    ok("Off shows every picture of the game once", any(a and abs(a - b) <= max(3, a * 0.2) for a, b in rates), ", ".join("%d -> %d" % r for r in rates))
    door("--ei multiplier 2 --es picture 0,0,0,0")

    t = Log()
    sh("input tap 400 250")
    g = t.wait(r"game touched (\d+) (\d+)", 20)
    ok("touches reach the game", g is not None and abs(int(g.group(1)) - 400) < 80, g.group(0) if g else "")

    t = Log()
    sh("cmd statusbar expand-notifications")
    ok("steps aside for the notification shade", t.wait("overlay hidden", 15) is not None)
    picture("notification shade")
    t2 = Log()
    sh("cmd statusbar collapse")
    ok("comes back after it", t2.wait("overlay shown", 14) is not None)
    results.append("info  window messages: " + " | ".join(re.sub(r".*?: ", "", x, count=1) for x in t.lines() if "window:" in x or "insets:" in x)[:900])

    t = Log()
    sh("input keyevent HOME")
    ok("hides when the game is left", t.wait("overlay hidden", 15) is not None)
    t = Log()
    sh("am start -n app.fdtest.game/fdtest.Game")
    ok("comes back with the game", t.wait("overlay shown", 12) is not None)

    t = Log()
    sh("input keyevent SLEEP")
    ok("hides when the display goes off", t.wait("overlay hidden|end", 15) is not None)
    sh("input keyevent WAKEUP; wm dismiss-keyguard")
    time.sleep(2)

    t = Log()
    open_app()
    if tap("Stop", 10):
        ok("stops", t.wait("end null", 6) is not None)
    else:
        results.append("info  the session had already ended with the display: " + " ".join(x[-60:] for x in t.lines()[-3:]))
    return True


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a):
        pass


def bars():
    """The four sliders, top to bottom"""
    return [n for n in nodes() if n[1] in ("Sharpening", "Vibrance", "Contrast", "Brighten dark areas") and n[5] - n[3] > 150]


def test_picture():
    """The second page, before anything runs"""
    open_app()
    ok("the picture page opens", tap("Picture", 10) and seen("Picture Enhancement"))
    picture("picture page, off")
    for name, values in (("Sharp", "60 0 0 0"), ("Vivid", "40 45 20 0"), ("Dark scenes", "30 0 0 60")):
        ok("preset " + name, tap(name, 10) and saved() == values, saved())
    b = bars()
    if ok("four sliders", len(b) == 4, str(len(b))):
        sh("input swipe %d %d %d %d 400" % ((b[2][3] + b[2][5]) // 2 - 80, (b[2][4] + b[2][6]) // 2, b[2][5] - 30, (b[2][4] + b[2][6]) // 2))
        time.sleep(1)
        v = saved().split()
        ok("a slider changes only its own value", v[0] == "30" and v[1] == "0" and int(v[2]) > 50 and v[3] == "60", " ".join(v))
        ok("and makes it Custom", seen("Custom", 5))
    picture("picture page, custom")
    tap("Off", 10)
    ok("back to Off", saved() == "0 0 0 0", saved())
    tap("Frame Generation", 10)
    ok("back on the first page", seen("MULTIPLIER", 5))


def saved():
    text = sh("run-as %s cat shared_prefs/settings.xml" % APP)
    return " ".join((re.findall(r'name="%s" value="(\d+)"' % k, text) or ["0"])[0] for k in ("sharpness", "vibrance", "contrast", "shadows"))


def test_updates():
    www = tempfile.mkdtemp()
    base = "http://10.0.2.2:%d" % PORT

    def release(name, apk, digest=None, tag="v9.9"):
        data = open(os.path.join(HERE, apk), "rb").read()
        open("%s/%s.apk" % (www, name), "wb").write(data)
        json.dump({"tag_name": tag, "assets": [{"name": "FrameDuplicate-Android.apk", "size": len(data),
                   "digest": "sha256:" + (digest or hashlib.sha256(data).hexdigest()), "browser_download_url": "%s/%s.apk" % (base, name)}]},
                  open("%s/%s" % (www, name), "w"))
    release("good", "out/FrameDuplicate-Test-9.9.apk")
    release("damaged", "out/FrameDuplicate-Test-9.9.apk", "0" * 64)
    release("stranger", "build/stranger.apk")
    release("wrongversion", "out/FrameDuplicate-Test-9.9.apk", tag="v9.8")
    server = http.server.ThreadingHTTPServer(("0.0.0.0", PORT), functools.partial(Quiet, directory=www))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    sh("appops set %s REQUEST_INSTALL_PACKAGES allow" % APP)

    for kind in ("missing", "damaged", "stranger", "wrongversion"):
        open_app()
        l = Log()
        door("--es api %s/%s --ez check true" % (base, kind))
        if kind != "missing":
            l.wait("update state AVAILABLE", 15)
            door("--ez install true")
        ok("update %s is refused" % kind, l.wait("update state FAILED", 20) is not None,
           " ".join(re.sub(r".*?: ", "", x, count=1) for x in l.lines() if "update: " in x or "check: " in x))
    open_app()
    l = Log()
    door("--es api %s/good --ez check true" % base)
    l.wait("update state AVAILABLE", 15)
    picture("update is ready")
    tap("Update now", 10, scroll=True)
    ok("Android's installer asks", l.wait("installer: -1 ", 30) is not None, " ".join(x[-80:] for x in l.lines()[-3:]))
    time.sleep(2)
    picture("installer")
    tap("Update|Install", 20)
    end = time.time() + 40
    version = ""
    while time.time() < end and version != "9.9":
        version = (re.findall(r"versionName=(\S+)", sh("dumpsys package " + APP)) or [""])[0]
        time.sleep(1)
    ok("the app is now the new version", version == "9.9", version)
    ok("old update files are gone", sh("run-as %s ls cache/update 2>/dev/null" % APP).strip() == "")
    ok("the overlay permission is still there", APP in sh("settings get secure enabled_accessibility_services"))


def test_old():
    adb("install", "-r", os.path.join(HERE, "build/old/app.apk"))
    open_app()
    if not ok("an old version is found", tap("Uninstall", 25, scroll=True)):
        return
    tap("OK|Uninstall", 15)
    end = time.time() + 15
    while time.time() < end and "app.frameboost.old" in sh("pm list packages"):
        time.sleep(1)
    ok("and removed", "app.frameboost.old" not in sh("pm list packages"))


def main():
    adb("wait-for-device", timeout=300)
    end = time.time() + 240
    while sh("getprop sys.boot_completed").strip() != "1" and time.time() < end:
        time.sleep(2)
    gl = sh("dumpsys SurfaceFlinger | grep GLES").strip()
    results.append("info  %s | ES %s | Android %s" % (gl[:200], hex(int(sh("getprop ro.opengles.version").strip() or 0)), sh("getprop ro.build.version.release").strip()))
    sh("logcat -G 4M; logcat -c")
    sh("wm size 432x960; wm density 170; settings put global hide_error_dialogs 1; settings put secure immersive_mode_confirmations confirmed")          # there is no real GPU: a small display keeps it fluent enough to judge
    time.sleep(3)
    test = [f for f in os.listdir(os.path.join(HERE, "out")) if f.startswith("FrameDuplicate-Test-") and "9.9" not in f][0]
    ok("install", "Success" in adb("install", "-r", os.path.join(HERE, "out", test), timeout=120))
    ok("install the reader", "Success" in adb("install", "-r", os.path.join(HERE, "build/eyes/app.apk"), timeout=120))
    ok("install the game", "Success" in adb("install", "-r", os.path.join(HERE, "build/game/app.apk"), timeout=120))
    sh("pm grant %s android.permission.POST_NOTIFICATIONS" % APP)
    sh("settings put system screen_off_timeout 1800000; settings put global window_animation_scale 0; settings put global transition_animation_scale 0")
    sh("settings put secure enabled_accessibility_services %s/%s.OverlayService; settings put secure accessibility_enabled 1" % (APP, APP))
    time.sleep(2)
    for part in (test_picture, test_session, test_updates, test_old):
        try:
            part()
        except Exception as e:
            ok(part.__name__, False, repr(e))
        sh("cmd statusbar collapse")
        sh("input keyevent HOME")
    crashes = [l for l in log() if "AndroidRuntime" in l]
    ok("no crash", not any(APP in l for l in crashes), "\n".join(crashes)[:1500])
    show_pictures()
    if failed:
        annotate("error", "LOG\n" + "\n".join(l.split("): ", 1)[-1] for l in log() if not re.search(r"fps \d|LOADING|beginning of", l))[-3900:])
    annotate("error" if failed else "notice", "\n".join(results))
    return 1 if failed else 0


sys.exit(main())
