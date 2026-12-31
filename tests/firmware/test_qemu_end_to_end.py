"""End to end with no hardware: the real firmware, in QEMU, sends to the real receiver on this laptop.

The firmware runs its simulated CAN bus through the translator, LIVE stream, packetizer and UDP link
(QEMU's emulated Ethernet; see firmware/sdkconfig.qemu), and tools/receiver decodes what arrives.

Opt-in, because it needs ESP-IDF with qemu-xtensa and takes about a minute:
    HERMES_QEMU=1 uv run pytest tests/firmware/test_qemu_end_to_end.py
ESP-IDF is found through IDF_PATH, or at ~/esp/esp-idf-v6.0.3. UDP port 5005 must be free.
"""
import os
import signal
import socket
import subprocess
import time
from pathlib import Path

import pytest

from receiver import Receiver
from registry_store import RegistryStore

ROOT = Path(__file__).resolve().parents[2]
FIRMWARE = ROOT / "firmware"
IDF = Path(os.environ.get("IDF_PATH", Path.home() / "esp" / "esp-idf-v6.0.3"))
QEMU_ARGS = '-B build-qemu -DSDKCONFIG=build-qemu/sdkconfig -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.qemu"'
LISTEN_S = 15          # how long to collect packets once the first one arrives
DEMO_CHANNELS = {"engine.speed_rpm", "coolant.temp_c", "ecu.battery_v", "intake.manifold_kpa",
                 "throttle.position_pct", "wheel.speed_fl_kmh"}

pytestmark = pytest.mark.skipif(not os.environ.get("HERMES_QEMU"), reason="set HERMES_QEMU=1 to run (needs ESP-IDF + QEMU)")


def idf(command: str, **kw):
    """Runs an idf.py command in firmware/ with the ESP-IDF environment loaded."""
    script = f". '{IDF}/export.sh' > /dev/null 2>&1 && idf.py {QEMU_ARGS} {command}"
    return subprocess.Popen(["bash", "-c", script], cwd=FIRMWARE, stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, **kw)


def test_firmware_in_qemu_reaches_the_receiver():
    build = idf("build")
    out, _ = build.communicate(timeout=900)
    assert build.returncode == 0, out[-3000:]

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("0.0.0.0", 5005))
    sock.settimeout(1.0)
    names = set()
    rx = Receiver(RegistryStore.load(), on_value=lambda v: names.add(v.name))
    qemu = idf("qemu", start_new_session=True)          # own process group, so it can all be stopped
    try:
        deadline, first = time.time() + 120, None
        while time.time() < deadline and (first is None or time.time() - first < LISTEN_S):
            try:
                data, _ = sock.recvfrom(65535)
            except socket.timeout:
                continue
            first = first or time.time()
            rx.feed(data)
    finally:
        os.killpg(qemu.pid, signal.SIGTERM)
        qemu.wait(timeout=30)
        sock.close()

    s = rx.stats
    assert s["delivered"] >= LISTEN_S * 10 * 0.8, f"too few packets: {dict(s)}"   # one per 100 ms window
    assert s["lost"] == 0 and not rx.corrupt and s["rejected_type"] == 0, f"{dict(s)} {dict(rx.corrupt)}"
    assert names == DEMO_CHANNELS
