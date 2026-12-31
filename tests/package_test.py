"""Checks scripts/package.ps1 and scripts/setup.ps1 with a local zip; needs no desktop and no network."""
import subprocess

from harness import ROOT, Tests

t = Tests("package", ROOT / "bin")


def script(name, *arguments):
    done = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(ROOT / "scripts" / name), *map(str, arguments)],
                          capture_output=True, text=True, errors="replace", env=t.env)
    return done.returncode, " ".join((done.stdout + done.stderr).split())


code, text = script("package.ps1", "-OutDir", t.home / "dist")
t.check("package: 64-bit programs without local paths", code == 0, text)
package = next((t.home / "dist").glob("*.zip"))
target = t.home / "installed"
code, text = script("setup.ps1", "-ZipPath", package, "-Dest", target)
t.check("setup installs both programs", code == 0 and (target / "AppRecorder.exe").exists() and (target / "AppRecorderGui.exe").exists(), text)

(target / "AppRecorder.exe").write_bytes(b"old")
with open(target / "AppRecorderGui.exe", "rb"):  # like a running program
    code, text = script("setup.ps1", "-ZipPath", package, "-Dest", target)
t.check("a program in use stops setup before anything is copied", code != 0 and "close AppRecorder" in text and (target / "AppRecorder.exe").read_bytes() == b"old", text)

(package.parent / (package.name + ".sha256")).write_text("0" * 64)
code, text = script("setup.ps1", "-ZipPath", package, "-Dest", t.home / "other")
t.check("a wrong hash installs nothing", code != 0 and not (t.home / "other").exists(), text)
t.finish()
