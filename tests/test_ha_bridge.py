# SPDX-License-Identifier: MPL-2.0
"""The desktop build as NBT Manager starts it: the health check without a
window; the background service with car data and its phone page; a user
launch under Xvfb with the iDrive controller's socket; the signed package's
declaration; the notices being current."""

import os
from pathlib import Path
import re
import select
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
APP = Path(os.environ.get("NBT_HA_BRIDGE_APP", ROOT / "build/nbt-ha-bridge-host"))
MGR_DIR = Path(os.environ.get("NBT_MGR_DIR", ROOT.parent / "manager"))
SDK_DIR = Path(os.environ.get("NBT_SDK_DIR", ROOT.parent / "sdk"))
FORM = os.environ.get("NBT_APP_FORM", "module")  # the Makefile's FORM
# NBT Manager's package verifier (make -C ../manager build/nbt-verify).
VERIFY = Path(os.environ.get("NBT_VERIFY", MGR_DIR / "build" / "nbt-verify"))

BACK = 1 << 2  # the SDK's nbt/controller_wire.h
MARKER = "nbt-ha=1"  # src/phone_page.cpp: the rows the phone app reads follow it

# A made-up car, as NBT Manager publishes iDrive's car data: one file per
# name, "<sequence> <json>". The electric range and the oil temperature are
# not available (iDrive gives the field's largest value).
CAR = {
    "sensors.fuel": '{"fuel":{"range":420,"reserve":0,"tanklevel":38}}',
    "driving.displayRangeElectricVehicle": '{"displayRangeElectricVehicle":65535}',
    "driving.odometer": '{"odometer":123456}',
    "sensors.battery": '{"battery":82}',
    "sensors.temperatureExterior": '{"temperatureExterior":7.5}',
    "sensors.temperatureInterior": '{"temperatureInterior":21.04}',
    "engine.temperature": '{"temperature":{"engine":90,"oil":255}}',
    "driving.speedActual": '{"speedActual":0}',
    "navigation.GPSPosition": '{"GPSPosition":{"latitude":48.137154,"longitude":11.576124}}',
    "sensors.doors": '{"doors":{"driver":0,"passenger":1,"driverRear":0,"passengerRear":0}}',
}
ROWS = ["fuel_level=38", "fuel_range=420", "odometer=123456", "battery=82",
        "outside_temperature=7.5", "inside_temperature=21.0", "coolant_temperature=90",
        "speed=0", "latitude=48.137154", "longitude=11.576124", "doors_open=1"]


def read_page(path):
    """The phone page, as NBT Manager's worker reads it: until two reads agree. The
    application rewrites it in place, so one read may catch it halfway."""
    last = None
    while True:
        now = path.read_bytes()
        if now == last:
            return now.decode()
        last = now


def write_car(folder, car):
    folder.mkdir(exist_ok=True)
    for name, value in car.items():
        (folder / f"nbt-bridge1-cds-{name}").write_text(f"1 {value}\n")


def page_texts(page):
    """The text widgets of a phone page file, in order."""
    return [line.split("\t", 1)[1] for line in read_page(page).splitlines()
            if line.startswith("text\t")]


def wait_page(page, check, timeout=10.0):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        texts = page_texts(page) if page.exists() else []
        if check(texts):
            return texts
        time.sleep(0.1)
    raise AssertionError(read_page(page) if page.exists() else "no page")


def controller_state(sequence, keys=0, rotation=0):
    return struct.pack("<BBBBIIi", 0x43, 1, 1, 0, sequence, keys, rotation)


def xvfb():
    r, w = os.pipe()
    proc = subprocess.Popen(
        ["Xvfb", "-displayfd", str(w), "-screen", "0", "1280x480x24", "-nolisten", "tcp"],
        pass_fds=(w,), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.close(w)
    number = b""
    while not number.endswith(b"\n"):
        ready, _, _ = select.select([r], [], [], 10)
        chunk = os.read(r, 1) if ready else b""
        if not chunk:
            break
        number += chunk
    os.close(r)
    return proc, ":" + number.decode().strip()


class App:
    """The application, its log (standard error) read by line."""

    def __init__(self, env, args=(), pass_fds=(), page=None):
        full = {k: v for k, v in os.environ.items() if not k.startswith("NBT_")}
        full.update(env)
        command = [str(APP), *args]
        if page is not None:  # the phone page's file as descriptor 11
            full["NBT_TEST_PAGE"] = str(page)
            command = ["bash", "-c", 'exec "$0" "$@" 11<>"$NBT_TEST_PAGE"', *command]
        self.proc = subprocess.Popen(command, stdout=subprocess.DEVNULL,
                                     stderr=subprocess.PIPE, env=full, pass_fds=pass_fds)
        self.lines, self.seen, self.buf = [], [], b""

    def wait(self, pattern, timeout=20.0):
        regex, deadline = re.compile(pattern), time.monotonic() + timeout
        while True:
            while b"\n" in self.buf:
                raw, self.buf = self.buf.split(b"\n", 1)
                line = raw.decode(errors="replace")
                self.lines.append(line)
                self.seen.append(line)
            for i, line in enumerate(self.lines):
                if regex.search(line):
                    del self.lines[: i + 1]
                    return line
            fd = self.proc.stderr.fileno()
            left = deadline - time.monotonic()
            ready, _, _ = select.select([fd], [], [], max(0.0, left)) if left > 0 else ([], [], [])
            chunk = os.read(fd, 4096) if ready else b""
            if not chunk:
                raise AssertionError(f"no line matching {pattern!r}; saw {self.seen[-30:]!r}")
            self.buf += chunk

    def stop(self, sig=signal.SIGTERM):
        """Sends `sig` (None: only waits for the end) and returns the status."""
        if sig is not None and self.proc.poll() is None:
            self.proc.send_signal(sig)
        _, err = self.proc.communicate(timeout=20)
        self.buf += err
        return self.proc.returncode


@unittest.skipUnless(os.access(APP, os.X_OK), f"{APP} not built")
class CheckLaunchTest(unittest.TestCase):
    def test_reports_ready_without_a_window(self):
        """As NBT Manager runs it after an install or an update: no display,
        ready on --ready-fd, heartbeats, then SIGTERM ends it with status 0."""
        with tempfile.TemporaryDirectory() as data:
            lease_fd = os.open(Path(data) / "lease", os.O_CREAT | os.O_RDWR, 0o600)
            rfd, wfd = os.pipe()
            env = {"NBT_LAUNCH": "check", "NBT_DATA_DIR": data}
            app = App(env, ["--ready-fd", str(wfd), "--lease-fd", str(lease_fd)], (wfd, lease_fd))
            os.close(wfd)
            try:
                app.wait(r"page waiting [0-9a-f]{8}")
                app.wait(r"page values [0-9a-f]{8}")
                app.wait(r"ready, 1280x480")
                for _ in range(2):  # ready, then a heartbeat
                    readable, _, _ = select.select([rfd], [], [], 5.0)
                    self.assertEqual(os.read(rfd, 1) if readable else b"", b"R")
                self.assertEqual(app.stop(), 0, app.seen[-20:])
            finally:
                if app.proc.poll() is None:
                    app.proc.kill()
                os.close(rfd)
                os.close(lease_fd)


@unittest.skipUnless(os.access(APP, os.X_OK), f"{APP} not built")
class ServiceTest(unittest.TestCase):
    """The service as NBT Manager starts it beside the application, or alone
    with the car: no screen, car data, the phone page on descriptor 11."""

    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="nbt-ha-bridge-"))
        self.page = self.tmp / "page"
        self.page.write_bytes(b"")

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def start(self, car=None, language="en"):
        env = {"NBT_LAUNCH": "user", "NBT_ROLE": "service", "NBT_DATA_DIR": str(self.tmp),
               "NBT_NO_AUDIO": "1", "NBT_LANGUAGE": language,
               "NBT_BRIDGE_CAPS": "car-data,service,companion", "NBT_COMPANION_FD": "11",
               "NBT_COMPANION_EVENTS": str(self.tmp / "events")}
        if car is not None:
            write_car(self.tmp / "cds", car)
            env["NBT_CDS_DIR"] = str(self.tmp / "cds")
        app = App(env, page=self.page)
        self.addCleanup(lambda: app.proc.poll() is None and app.proc.kill())
        app.wait(r"ready, service, caps car-data,service,companion")
        return app

    def test_the_page_carries_the_car_values(self):
        app = self.start(CAR)
        app.wait(r"car data: 11 values")
        app.wait(r"phone page written")
        texts = wait_page(self.page, lambda t: MARKER in t and len(t) > t.index(MARKER) + 1)
        self.assertEqual(texts[0], "Sent to Home Assistant by the phone app: More > Home Assistant.")
        self.assertEqual(texts[texts.index(MARKER) + 1:], ROWS)
        self.assertIn("title\tHA Bridge", read_page(self.page))
        self.assertEqual(app.stop(), 0, app.seen[-20:])

    def test_new_values_replace_the_old_ones(self):
        app = self.start({"sensors.battery": '{"battery":82}'})
        wait_page(self.page, lambda t: "battery=82" in t)
        write_car(self.tmp / "cds", {"sensors.battery": '{"battery":64}'})
        texts = wait_page(self.page, lambda t: "battery=64" in t)
        self.assertEqual(texts[texts.index(MARKER) + 1:], ["battery=64"])
        self.assertEqual(app.stop(), 0, app.seen[-20:])

    def test_without_values_it_says_it_waits(self):
        app = self.start({"sensors.battery": '{"battery":255}'}, language="ja")
        app.wait(r"car data: 0 values")
        texts = wait_page(self.page, lambda t: MARKER in t)
        self.assertEqual(texts, ["スマートフォンアプリが Home Assistant に送信：その他 > Home Assistant。",
                                 "車両データを待っています。", MARKER])
        self.assertEqual(app.stop(), 0, app.seen[-20:])

    def test_without_car_data_it_still_runs(self):
        env = {"NBT_LAUNCH": "user", "NBT_ROLE": "service", "NBT_DATA_DIR": str(self.tmp),
               "NBT_BRIDGE_CAPS": "service,companion", "NBT_COMPANION_FD": "11",
               "NBT_COMPANION_EVENTS": str(self.tmp / "events")}
        app = App(env, page=self.page)
        self.addCleanup(lambda: app.proc.poll() is None and app.proc.kill())
        app.wait(r"no car data")
        app.wait(r"ready, service")
        self.assertEqual(wait_page(self.page, lambda t: MARKER in t)[-1], MARKER)
        self.assertEqual(app.stop(), 0, app.seen[-20:])


@unittest.skipUnless(os.access(APP, os.X_OK), f"{APP} not built")
@unittest.skipUnless(shutil.which("Xvfb"), "Xvfb not installed")
class UserLaunchTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="nbt-ha-bridge-"))
        self.x, self.display = xvfb()
        self.controller_app, self.controller = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)

    def tearDown(self):
        self.controller_app.close()
        self.controller.close()
        self.x.terminate()
        self.x.wait(timeout=5)
        shutil.rmtree(self.tmp, ignore_errors=True)

    def start(self, caps="show,controller", page=None, **settings):
        env = {
            "NBT_LAUNCH": "user", "DISPLAY": self.display, "LIBGL_ALWAYS_SOFTWARE": "1",
            "NBT_NO_AUDIO": "1", "NBT_DATA_DIR": str(self.tmp),
            "NBT_BRIDGE_CAPS": caps,
            "NBT_CONTROLLER_FD": str(self.controller_app.fileno()),
        }
        if "car-data" in caps:
            write_car(self.tmp / "cds", CAR)
            env["NBT_CDS_DIR"] = str(self.tmp / "cds")
        if page is not None:
            env.update({"NBT_COMPANION_FD": "11", "NBT_COMPANION_EVENTS": str(self.tmp / "events")})
        env.update({"NBT_SETTING_" + k.upper(): v for k, v in settings.items()})
        app = App(env, pass_fds=(self.controller_app.fileno(),), page=page)
        self.addCleanup(lambda: app.proc.poll() is None and app.proc.kill())
        app.wait(r"ready, 1280x480, caps " + re.escape(caps))
        return app

    def test_it_runs_and_stops_when_asked(self):
        app = self.start(debug_log="on")
        time.sleep(0.5)
        self.assertIsNone(app.proc.poll())
        self.assertEqual(app.stop(), 0, app.seen[-20:])

    def test_it_shows_the_car_values(self):
        app = self.start("show,controller,car-data")
        app.wait(r"car data: 11 values")
        self.assertEqual(app.stop(), 0, app.seen[-20:])

    def test_without_a_service_it_keeps_the_phone_page(self):
        """An NBT Manager without services gives the page to the application."""
        page = self.tmp / "page"
        page.write_bytes(b"")
        app = self.start("show,controller,car-data,companion", page=page)
        texts = wait_page(page, lambda t: "doors_open=1" in t)
        self.assertEqual(texts[texts.index(MARKER) + 1:], ROWS)
        self.assertEqual(app.stop(), 0, app.seen[-20:])

    def test_a_long_back_hold_quits(self):
        app = self.start()
        self.controller.send(controller_state(1))  # keys count once all were seen up
        self.controller.send(controller_state(2, BACK))
        app.wait(r"BACK held: closing", timeout=3)
        self.assertEqual(app.stop(None), 0, app.seen[-20:])


class PackageTest(unittest.TestCase):
    def test_the_package_declares_its_bridge_and_settings(self):
        """The Makefile's FORM, signed with a throw-away key: with the runner
        (module, guest) `runner`; native, without. The car-data names are the
        ones src/readings.cpp reads."""
        if not (MGR_DIR / "tools/package.py").exists() or not VERIFY.exists():
            self.skipTest("the manager's tools/package.py or build/nbt-verify is missing")
        if not shutil.which("openssl"):
            self.skipTest("openssl is missing")
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            key, public = tmp / "app.key", tmp / "app.pub"
            subprocess.run(["openssl", "genrsa", "-out", key, "3072"], check=True, capture_output=True)
            subprocess.run(["openssl", "rsa", "-in", key, "-pubout", "-out", public], check=True,
                           capture_output=True)
            # A stand-in for the payload: an ARM ELF header; with the runner it
            # carries the SDK's NBT ABI note, as the packer wants with `runner`.
            elf = bytearray(52)
            elf[:7] = b"\x7fELF\x01\x01\x01"
            if FORM == "native":
                elf[16:20] = b"\x02\x00\x28\x00"
                binary, payload = tmp / "stand-in", bytes(elf)
            else:
                note = struct.pack("<III", 4, 12, 1) + b"NBT\0" + struct.pack("<III", 1, 1, 1)
                struct.pack_into("<HHI", elf, 16, 3, 40, 1)
                struct.pack_into("<I", elf, 28, 52)
                struct.pack_into("<HHH", elf, 40, 52, 32, 1)
                phdr = struct.pack("<IIIIIIII", 4, 84, 0, 0, len(note), len(note), 4, 4)
                binary, payload = tmp / "stand-in.so", bytes(elf) + phdr + note
            binary.write_bytes(payload)
            # NBT Evo's package, then the original NBT's from the same
            # package.args (QNX_CPU=x86: an i386 stand-in, platform qnx6.5-x86).
            usage = subprocess.run([str(VERIFY)], capture_output=True, text=True).stderr
            for cpu in ("armle-v7", "x86"):
                with self.subTest(cpu=cpu):
                    if cpu == "x86" and "--platform" not in usage:
                        self.skipTest(f"{VERIFY} predates --platform: build it again")
                    self.check_package(tmp, key, public, binary, payload, cpu)

    def check_package(self, tmp, key, public, binary, payload, cpu):
        x86 = cpu == "x86"
        if x86:
            payload = bytearray(payload)
            struct.pack_into("<H", payload, 18, 3)  # EM_386
            binary = binary.with_name("x86-" + binary.name)
            binary.write_bytes(bytes(payload))
        subprocess.run(["make", "-s", "-C", str(ROOT), "package", f"FORM={FORM}", f"BUILD_DIR={tmp}",
                        f"QNX_CPU={cpu}", f"PACKAGE_INPUT={binary}", f"APP_KEY={key}",
                        f"NBT_MGR_DIR={MGR_DIR}", f"NBT_SDK_DIR={SDK_DIR}", "APP_VERSION=0.1.0",
                        "APP_SEQ=1000"],
                       check=True, capture_output=True)
        package = tmp / ("ha-bridge-0.1.0-x86.nbt" if x86 else "ha-bridge-0.1.0.nbt")
        out = subprocess.run([str(VERIFY), *(["--platform", "qnx6.5-x86"] if x86 else []), str(package),
                              str(public), "ha-bridge", "nbt_6.5_armv7"],
                             check=True, capture_output=True, text=True).stdout
        self.assertIn("app=ha-bridge\n", out)
        if FORM == "native":
            self.assertIn("bridge=1.10\n", out)
            self.assertIn("bridge-uses=show,controller,car-data,service,companion\n", out)
        else:
            self.assertIn("bridge=1.11\n", out)
            self.assertIn("bridge-uses=show,controller,runner,car-data,service,companion\n", out)
        self.assertIn("bridge-optional=status,live-settings,touch\n", out)
        self.assertNotIn("bridge-net", out)  # no network rules: the phone page only
        source = (ROOT / "src/readings.cpp").read_text()
        names = re.findall(r'^    "([a-zA-Z.]+)",', source.split("kCarDataNames[]")[1].split("};")[0],
                           re.M)
        self.assertEqual(len(names), 10)
        self.assertIn("bridge-cds=" + ",".join(names) + "\n", out)


class NoticeTest(unittest.TestCase):
    def test_the_notices_are_current(self):
        if not (SDK_DIR / "tools/third_party_notices.py").exists():
            self.skipTest("no SDK checkout for its notices")
        check = subprocess.run([sys.executable, str(ROOT / "tools/make_notice.py"), "--check"],
                               env=dict(os.environ, NBT_SDK_DIR=str(SDK_DIR)),
                               capture_output=True, text=True)
        if check.returncode and "no picolibc notices" in check.stderr:
            self.skipTest("no NBT toolchain for its notices")
        self.assertEqual(check.returncode, 0, check.stderr)


if __name__ == "__main__":
    unittest.main()
