"""
Builds and runs the C++ tests in tests/native on this computer. No bridge needed.

Requires a C++17 compiler and ArduinoJson, which `pio run` downloads.
"""

import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
MODULES = ["bridge_config", "color_convert", "light_inbox", "log_ring",
           "matter_pairing", "pin_guard", "websocket_frames", "wled_protocol"]


def test_native_modules(tmp_path):
    compiler = shutil.which("c++") or shutil.which("g++")
    json_headers = next(ROOT.glob(".pio/libdeps/*/ArduinoJson/src"), None)
    if not compiler or not json_headers:
        pytest.skip("needs a C++ compiler and ArduinoJson (run `pio run` first)")

    program = tmp_path / "native_tests"
    sources = [ROOT / "src" / f"{name}.cpp" for name in MODULES]
    sources += sorted((ROOT / "tests" / "native").glob("*.cpp"))
    subprocess.run(
        [compiler, "-std=c++17", "-Wall", "-Wextra", "-fsanitize=address,undefined",
         f"-I{ROOT / 'include'}", f"-isystem{json_headers}",
         *map(str, sources), "-o", str(program)],
        check=True)
    result = subprocess.run([str(program)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr
