"""Build and run the firmware's host-side C++ tests (firmware/test/host) so `uv run pytest` covers them.

Skipped when cmake is not installed. The first run downloads GoogleTest and takes about a minute;
later runs reuse firmware/test/host/build.
"""
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "firmware" / "test" / "host"
BUILD = SRC / "build"

pytestmark = pytest.mark.skipif(shutil.which("cmake") is None, reason="cmake not installed")


def run(*cmd: str) -> None:
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode:
        pytest.fail(f"{' '.join(cmd)} failed:\n{proc.stdout}\n{proc.stderr}", pytrace=False)


def test_firmware_host_tests():
    run("cmake", "-S", str(SRC), "-B", str(BUILD))
    run("cmake", "--build", str(BUILD), "--parallel")
    run("ctest", "--test-dir", str(BUILD), "--output-on-failure")
