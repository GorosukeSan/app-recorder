"""Shared by the tests: runs the programs with their own data folder, and opens and closes test windows."""
import atexit
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
NO_WINDOW = subprocess.CREATE_NO_WINDOW
KEEP = "--keep" in sys.argv


class Tests:
    """Settings, sessions and videos go to a temporary folder, so the user's own are never touched."""

    def __init__(self, name, bin_folder=None):
        arguments = [a for a in sys.argv[1:] if not a.startswith("--")]
        self.bin = pathlib.Path(bin_folder or (arguments[0] if arguments else ROOT / "bin"))
        self.exe = self.bin / "AppRecorder.exe"
        self.home = pathlib.Path(tempfile.mkdtemp(prefix=f"apprecorder_{name}_")).resolve()  # without short names
        self.env = dict(os.environ, APP_RECORDER_HOME=str(self.home), APP_RECORDER_EXE=str(self.exe))
        self.failed = self.passed = 0
        self.processes = []
        atexit.register(self.clean_up)

    def check(self, name, ok, detail=""):
        self.passed += bool(ok)
        self.failed += not ok
        print(("PASS  " if ok else "FAIL  ") + name + (f"  ({detail})" if detail and not ok else ""), flush=True)
        return bool(ok)

    def run(self, *arguments, timeout=120):
        done = subprocess.run([str(self.exe), *map(str, arguments)], env=self.env, capture_output=True, creationflags=NO_WINDOW, timeout=timeout)
        lines = done.stdout.decode("utf-8").strip().splitlines()
        self.exit_code, self.output_lines = done.returncode, lines
        return json.loads(lines[-1]) if lines else {}

    def test_window(self, title, *arguments, seconds=60):
        process = subprocess.Popen([str(self.exe), "testwindow", "--title", title, "--seconds", str(seconds), *map(str, arguments)],
                                   env=self.env, stdout=subprocess.PIPE, creationflags=NO_WINDOW)
        self.processes.append(process)
        process.window = json.loads(process.stdout.readline())["hwnd"]
        time.sleep(0.5)  # until it has painted
        return process

    def end(self, process):
        if process.poll() is None:
            process.kill()
        process.wait()

    def clean_up(self):
        if self.run("status", "--active").get("sessions"):
            self.run("stop")
        for process in self.processes:
            self.end(process)
        if not KEEP:
            shutil.rmtree(self.home, ignore_errors=True)

    def finish(self):
        if KEEP:
            print("Files are in", self.home)
        print(f"{self.passed} passed, {self.failed} failed")
        sys.exit(bool(self.failed))


def wait_for(condition, seconds):
    end = time.time() + seconds
    while True:
        value = condition()
        if value or time.time() >= end:
            return value
        time.sleep(0.1)
