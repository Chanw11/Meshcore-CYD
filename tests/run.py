"""Run on a development host with requirements-dev.txt, no connected device needed."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def run(*args):
    print(">", *args, flush=True)
    subprocess.run(args, cwd=ROOT, check=True)


if __name__ == "__main__":
    for suite in ("ha_test", "storage_recovery", "updater_test"):
        run(sys.executable, "tests/" + suite + ".py", "-v")
    with tempfile.TemporaryDirectory() as work:
        for name in ("bridge", "controller", "storage"):
            binary = Path(work) / (name + (".exe" if os.name == "nt" else ""))
            run(sys.executable, "-m", "ziglang", "c++", "-std=c++17", "-Wall", "-Wextra",
                "-Werror", "tests/" + name + ".cpp", "-o", binary)
            fixture = [Path(work) / "scratch.mc1"] if name == "storage" else []
            run(binary, *fixture)
    print("Host suites passed. No device was contacted.")
