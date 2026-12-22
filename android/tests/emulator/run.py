"""Drives the test build in an emulator the way a person would, and reports what happened as GitHub annotations."""
import base64, functools, hashlib, http.server, json, os, re, subprocess, sys, tempfile, threading, time
import xml.etree.ElementTree as ET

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


shots = 0


def picture(title):
    """A small screenshot inside an annotation"""
    global shots
    shots += 1
    if shots > 8:
        return
    try:
        png = adb("exec-out", "screencap", "-p", binary=True)
        with tempfile.TemporaryDirectory() as d:
            p, j = d + "/a.png", d + "/a.jpg"
            open(p, "wb").write(png)
            subprocess.run(["convert", p, "-resize", "520x520", "-quality", "45", j], check=True, timeout=30)
            annotate("notice", "PICTURE %s\n%s" % (title, base64.b64encode(open(j, "rb").read()).decode()))
    except Exception as e:
        print("no picture:", e)


def nodes():
    sh("uiautomator dump /sdcard/w.xml >/dev/null 2>&1")
    text = sh("cat /sdcard/w.xml")
    i = text.find("<?xml")
    try:
        return list(ET.fromstring(text[i:]).iter("node")) if i >= 0 else []
    except ET.ParseError:
        return []


def centre(n):
    a = list(map(int, re.findall(r"-?\d+", n.get("bounds"))))
    return (a[0] + a[2]) // 2, (a[1] + a[3]) // 2


def tap(pattern, seconds=20, scroll=False):
    """Taps what carries this text. False if it never appears."""
    end = time.time() + seconds
    turn = 0
    while time.time() < end:
        for n in nodes():
            if re.fullmatch(pattern, n.get("text", "") or "", re.I) or re.fullmatch(pattern, n.get("content-desc", "") or "", re.I):
                if n.get("enabled") == "false":
                    continue
                x, y = centre(n)
                sh("input tap %d %d" % (x, y))
                time.sleep(0.7)
                return True
        if scroll:
            turn += 1
            sh("input swipe 500 %d 500 %d 300" % ((1500, 700) if turn % 6 < 4 else (700, 1500)))
        time.sleep(0.6)
    print("not found:", pattern, [n.get("text") for n in nodes() if n.get("text")][:40])
    return False


def seen(pattern, seconds=10):
    end = time.time() + seconds
    while time.time() < end:
        for n in nodes():
            if re.search(pattern, n.get("text", "") or "", re.I):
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
    if not tap(r"Start( now)?|Next|Share screen|Continue", 15):
        return ok("Android's question can be answered", False)
    if not ok("the game can be picked", tap("Test Game", 25)):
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
    ok("more pictures than the game makes", any(more)) if m and int(rates[-1][0]) <= 25 else results.append("skip  more pictures than the game: too close to the emulator's speed")
    picture("game with the overlay")

    t = Log()
    sh("input tap 600 400")
    g = t.wait(r"game touched (\d+) (\d+)", 8)
    ok("touches reach the game", g is not None and abs(int(g.group(1)) - 600) < 200, g.group(0) if g else "")

    t = Log()
    sh("cmd statusbar expand-notifications")
    ok("steps aside for the notification shade", t.wait("overlay hidden", 6) is not None)
    picture("notification shade")
    t2 = Log()
    sh("cmd statusbar collapse")
    ok("comes back after it", t2.wait("overlay shown", 14) is not None)
    results.append("info  window messages: " + " | ".join(re.sub(r".*?: ", "", x, count=1) for x in t.lines() if "window:" in x or "insets:" in x)[:900])

    t = Log()
    sh("input keyevent HOME")
    ok("hides when the game is left", t.wait("overlay hidden", 6) is not None)
    t = Log()
    sh("am start -n app.fdtest.game/fdtest.Game")
    ok("comes back with the game", t.wait("overlay shown", 12) is not None)

    t = Log()
    sh("input keyevent SLEEP")
    ok("hides when the display goes off", t.wait("overlay hidden|end", 6) is not None)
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
    test = [f for f in os.listdir(os.path.join(HERE, "out")) if f.startswith("FrameDuplicate-Test-") and "9.9" not in f][0]
    ok("install", "Success" in adb("install", "-r", os.path.join(HERE, "out", test), timeout=120))
    ok("install the game", "Success" in adb("install", "-r", os.path.join(HERE, "build/game/app.apk"), timeout=120))
    sh("pm grant %s android.permission.POST_NOTIFICATIONS" % APP)
    sh("settings put system screen_off_timeout 1800000; settings put global window_animation_scale 0; settings put global transition_animation_scale 0")
    sh("settings put secure enabled_accessibility_services %s/%s.OverlayService; settings put secure accessibility_enabled 1" % (APP, APP))
    time.sleep(2)
    for part in (test_session, test_updates, test_old):
        try:
            part()
        except Exception as e:
            ok(part.__name__, False, repr(e))
        sh("cmd statusbar collapse")
        sh("input keyevent HOME")
    crashes = [l for l in log() if "AndroidRuntime" in l]
    ok("no crash", not any(APP in l for l in crashes), "\n".join(crashes)[:1500])
    if failed:
        annotate("error", "LOG\n" + "\n".join(l for l in log() if not re.search(r"fps \d", l))[-6000:])
    annotate("error" if failed else "notice", "\n".join(results))
    return 1 if failed else 0


sys.exit(main())
