"""Checks the command line without a desktop. Usage: python tests/cli_test.py [BIN_FOLDER]"""
import json

from harness import Tests

t = Tests("cli")


def fails(name, *arguments, contains=""):
    result = t.run(*arguments)
    t.check(name, result.get("ok") is False and t.exit_code == 1 and len(t.output_lines) == 1 and contains in result.get("error", ""), result)


version = t.run("version")
t.check("version", version == {"ok": True, "version": version.get("version")} and t.exit_code == 0, version)
fails("unknown command", "recrod", contains="unknown command")
fails("unknown option", "start", "--titel", "x", contains="--titel")
fails("misplaced option", "list", "--fps", "30", contains="--fps")
fails("missing value", "start", "--title", contains="--title")
fails("text instead of a number", "start", "--title", "x", "--max-seconds", "abc", contains="--max-seconds")
fails("number out of range", "start", "--title", "x", "--fps", "0", contains="--fps")
fails("canvas too large for the encoder", "start", "--title", "x", "--canvas", "8192x8192", contains="4096")
fails("canvas area too large for the encoder", "start", "--title", "x", "--canvas", "3840x3840", contains="4096x2304")
fails("broken canvas", "screenshot", "--title", "x", "--canvas", "1920", contains="--canvas")
video = t.home / "recording.mp4"
video.write_bytes(b"recording")
for command in (("screenshot", "--title", "x", "--out"), ("screenshot", "--title", "x", "--preview"), ("sheet", video, "--out"), ("sheet", video, "--preview"),
                ("analyze", video, "--frame-at", "0", "--frame-png")):
    fails(f"{command[0]} {command[-1]} writes only .png", *command, video, contains=f"{command[-1]}: expected a file name that ends with .png")
t.check("the recording is untouched", video.read_bytes() == b"recording")
fails("extra argument", "status", "extra")
fails("no such window", "start", "--title", "no window has this title 7f3a", contains="window")
fails("no target", "start")
fails("missing file", "analyze", t.home / "missing.mp4")
fails("file argument is required", "compress", contains="file")
fails("not a video", "sheet", __file__)
fails("unknown session", "stop", "--session", "20200101-000000-00000-1", contains="no session")
fails("session id with a path", "status", "--session", "..\\settings", contains="session id")
fails("nothing to stop", "stop", contains="no active recording")
t.check("no sessions", t.run("status") == {"ok": True, "sessions": []})

result = t.run("settings", "--fps", "24", "--mode=foreground", "--sheet-spec", "1-2:every=5")
t.check("settings are stored", result.get("settings") == {"fps": "24", "mode": "foreground", "sheet_spec": "1-2:every=5"}, result)
t.check("settings are printed", t.run("settings").get("settings") == result.get("settings"))
t.check("default removes a setting", t.run("settings", "--mode", "default", "--sheet-spec=default").get("settings") == {"fps": "24"})
fails("invalid setting", "settings", "--fps", "fast", contains="--fps")
t.check("an invalid setting changes nothing", t.run("settings").get("settings") == {"fps": "24"})
(t.home / "settings.json").write_text('{"fps": "48", "mode": "win', encoding="utf-8")
t.check("a damaged file gives what is readable", t.run("settings").get("settings") == {"fps": "48"})
t.run("settings", "--fps", "50")
kept = list(t.home.glob("settings.broken-*.json"))
t.check("a damaged file is kept", len(kept) == 1 and json.loads((t.home / "settings.json").read_text("utf-8")) == {"fps": "50"}, kept)

# A session file whose process is gone, with a process id that is in use again.
sessions = t.home / "sessions"
sessions.mkdir(exist_ok=True)
(sessions / "20200101-000000-00000-4.json").write_text(json.dumps({"session": "20200101-000000-00000-4", "state": "recording", "recorder_pid": 4, "recorder_started": "1"}))
t.check("a dead recorder is not active", t.run("status", "--active").get("sessions") == [] and t.run("status")["sessions"][0]["state"] == "dead")
fails("a dead session cannot be stopped", "stop", "--session", "20200101-000000-00000-4", contains="dead")
t.finish()
