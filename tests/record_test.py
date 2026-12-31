"""Records test windows and checks picture and sound. Needs a desktop, a sound device and about a minute.

Usage: python tests/record_test.py [BIN_FOLDER] [--keep]

A red window with a 440 Hz tone is recorded. A blue one with a 1000 Hz tone lies on top of it and must not appear in the
picture or the sound. The windows do not take the focus.
"""
import ctypes
import ctypes.wintypes as w
import os
import pathlib
import sys
import time

from harness import Tests, wait_for
from png import count_color

t = Tests("record")
RED, BLUE, GREEN, YELLOW, MAGENTA, MENU = (200, 40, 40), (40, 40, 200), (30, 200, 60), (220, 200, 30), (255, 0, 255), (249, 249, 249)


def color(rgb):
    return ",".join(map(str, rgb))


def frame(video, seconds, name):
    png = t.home / name
    result = t.run("analyze", video, "--no-audio", "--frame-at", seconds, "--frame-png", png)
    return png, result.get("frame", {}).get("mean_rgb", [0, 0, 0])


def is_red(rgb):
    return rgb[0] > 120 and rgb[2] < 110


def check_isolation():
    target = t.test_window("AR target", "--color", color(RED), "--tone", 440, "--x", 100, "--y", 100, "--resize-at", 5, "--minimize-at", 8, seconds=30)
    other = t.test_window("AR other", "--color", color(BLUE), "--tone", 1000, "--pattern", "continuous", "--x", 250, "--y", 180, "--topmost", seconds=30)
    time.sleep(1)
    video = t.home / "isolation video.mp4"
    started = t.run("start", "--title", "AR target", "--out", video, "--max-seconds", 60, "--compressed", "--compressed-max-mb", 0.5, "--compressed-height", 240,
                    "--sheet", "1-2:every=10:cols=2")
    t.check("start", started.get("ok"), started)
    time.sleep(12)
    stopped = t.run("stop")
    status = (stopped.get("stopped") or [{}])[0]
    t.check("stop completes the file", stopped.get("ok") and status.get("state") == "finished" and status.get("stop_reason") == "stopped", stopped)
    shot = t.run("screenshot", "--title", "AR target", "--client", "--out", t.home / "shot.png", "--preview", t.home / "small.png", "--preview-max", 200)
    t.check("screenshot with preview", shot.get("ok") and (t.home / "small.png").exists() and count_color(t.home / "shot.png", BLUE) == 0, shot)
    t.end(target)
    t.end(other)

    t.check("sound is recorded", status.get("audio") is True and "audio_error" not in status, status.get("audio_error"))
    result = t.run("analyze", video, "--freqs", "440,1000", "--frame-at", 3)
    streams = {s["type"]: s for s in result["streams"]}
    t.check("H.264 and AAC", streams["video"]["codec"] == "h264" and streams["audio"]["codec"] == "aac", streams)
    t.check("about 12 seconds", 10.5 < result["duration"] < 14, result["duration"])
    windows = result["audio"]["windows"]
    loud, quiet = sum(w["440hz_db"] > -30 for w in windows), sum(w["rms_db"] < -60 for w in windows)
    t.check("the target's tone with its pauses", loud >= 6 and quiet >= 4, (loud, quiet))
    other_tone = max(w["1000hz_db"] for w in windows)
    t.check("no sound of the other app", other_tone < -60, f"{other_tone} dB")
    t.check("no picture of the other app", is_red(result["frame"]["mean_rgb"]) and count_color(frame(video, 3, "covered.png")[0], BLUE) == 0, result["frame"])
    for seconds, what in ((6.5, "resizing"), (11, "minimizing and restoring")):
        t.check(f"picture goes on after {what}", is_red(frame(video, seconds, f"at{seconds}.png")[1]))

    small = status.get("compressed_output", "")
    t.check("smaller copy next to the original", small.lower() == str(t.home / "isolation video.small.mp4").lower() and os.path.isfile(small), small)
    if os.path.isfile(small):
        copy = t.run("analyze", small, "--freqs", "440", "--frame-at", 3)
        streams = {s["type"]: s for s in copy["streams"]}
        t.check("smaller copy is within its limits", os.path.getsize(small) <= 5e5 and streams["video"]["height"] <= 240, (os.path.getsize(small), streams))
        t.check("smaller copy has picture and sound", is_red(copy["frame"]["mean_rgb"]) and sum(w["440hz_db"] > -30 for w in copy["audio"]["windows"]) >= 6)
    t.check("the original is unchanged", os.path.getsize(video) == status.get("file_size"))
    t.check("contact sheet is written", status.get("sheet_output") and os.path.isfile(status["sheet_output"]), status.get("sheet_error"))


def check_modes():
    target = t.test_window("AR popups", "--x", 200, "--y", 160, "--popup-at", 2, "--menu-at", 5, "--second-window", seconds=40)
    other = t.test_window("AR other", "--color", color(BLUE), "--x", 120, "--y", 420, "--topmost", seconds=40)
    videos = {"foreground": t.home / "foreground.mp4", "composite": t.home / "composite.mp4"}
    common = ("start", "--title", "AR popups", "--no-audio")
    first = t.run(*common, "--mode", "foreground", "--margin", 150, "--background", "#202020", "--out", videos["foreground"])
    second = t.run(*common, "--mode", "composite", "--background", "#FF00FF", "--out", videos["composite"])
    t.check("two recordings at once", first.get("ok") and second.get("ok"), (first, second))
    time.sleep(8)
    t.check("stop without a session stops both", len(t.run("stop").get("stopped", [])) == 2)
    t.end(target)
    t.end(other)
    for mode, video in videos.items():
        most = dict.fromkeys((GREEN, MENU, BLUE, YELLOW, MAGENTA), 0)
        for i in range(14):
            png, _ = frame(video, 0.5 * i + 0.3, f"{mode}{i}.png")
            if png.exists():
                for rgb in most:
                    most[rgb] = max(most[rgb], count_color(png, rgb, 6 if rgb in (MENU, MAGENTA) else 30))
        t.check(f"{mode}: pop-up window", most[GREEN] > 2000, most[GREEN])
        t.check(f"{mode}: context menu", most[MENU] > 2000, most[MENU])
        t.check(f"{mode}: no other app", most[BLUE] < 50, most[BLUE])
        if mode == "composite":
            t.check("composite: second window and background", most[YELLOW] > 5000 and most[MAGENTA] > 1000, most)
        else:
            t.check("foreground: no second window", most[YELLOW] < 50, most[YELLOW])


def recorder_window(pid):
    user32 = ctypes.WinDLL("user32")
    user32.FindWindowExW.argtypes, user32.FindWindowExW.restype = [w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR], w.HWND
    user32.SendMessageW.argtypes = [w.HWND, w.UINT, ctypes.c_size_t, ctypes.c_ssize_t]
    window, owner = None, w.DWORD()
    while window := user32.FindWindowExW(None, window, "AppRecorderOpen.Recorder", None):
        user32.GetWindowThreadProcessId(w.HWND(window), ctypes.byref(owner))
        if owner.value == pid:
            return lambda message, wparam: user32.SendMessageW(window, message, wparam, 0)


def lock_end(path):
    """Makes the next writes to the file fail, as a full disk would. Returns a function that ends it."""
    kernel32 = ctypes.WinDLL("kernel32")
    kernel32.CreateFileW.argtypes, kernel32.CreateFileW.restype = [w.LPCWSTR, w.DWORD, w.DWORD, w.LPVOID, w.DWORD, w.DWORD, w.HANDLE], w.HANDLE
    kernel32.LockFile.argtypes, kernel32.CloseHandle.argtypes = [w.HANDLE, w.DWORD, w.DWORD, w.DWORD, w.DWORD], [w.HANDLE]
    file = kernel32.CreateFileW(path, 0x80000000, 7, None, 3, 0, None)  # GENERIC_READ, all sharing, OPEN_EXISTING
    kernel32.LockFile(file, os.path.getsize(path), 0, 4096, 0)
    return lambda: kernel32.CloseHandle(file)


def index_first(data):
    """The same video with its index in front, as in files for the web: such a file opens even when its end is missing."""
    boxes, at = {}, 0
    while at < len(data):
        size = int.from_bytes(data[at:at + 4], "big")
        size = int.from_bytes(data[at + 8:at + 16], "big") if size == 1 else size
        boxes[data[at + 4:at + 8]] = (at, at + size)
        at += size
    (start, end), first = boxes[b"moov"], boxes[b"mdat"][0]
    index, at = bytearray(data[start:end]), 0
    while (at := index.find(b"stco", at)) >= 0:
        for entry in range(at + 12, at + 12 + 4 * int.from_bytes(index[at + 8:at + 12], "big"), 4):
            index[entry:entry + 4] = (int.from_bytes(index[entry:entry + 4], "big") + len(index)).to_bytes(4, "big")
        at += 4
    return data[:first] + bytes(index) + data[first:start]


def check_safety():
    window = t.test_window("AR safety", "--width", 1600, "--height", 900, seconds=60)
    record = ("record", "--hwnd", window.window, "--no-audio", "--no-settings")
    line = t.run(*record, "--canvas", "1920x1080", "--max-seconds", 3, "--out", t.home / "scaled.mp4")
    status = line.get("status", {})
    t.check("no frame is dropped when scaling", status.get("video_frames") == 90 and status.get("dropped_frames") == 0, status)
    line = t.run(*record, "--canvas", "1366x768", "--max-seconds", 0.5, "--out", t.home / "rounded.mp4")
    t.check("a rounded canvas is reported", (line["status"]["width"], line["status"]["requested_canvas"]) == (1376, "1366x768"), line)

    kept = t.home / "kept.mp4"
    kept.write_bytes(b"older recording")
    line = t.run(*record, "--crop", "5000,5000,10,10", "--out", kept)
    t.check("a failed start keeps the old file", not line["ok"] and kept.read_bytes() == b"older recording" and not list(t.home.glob("*.partial.mp4")), line)
    with open(kept, "rb"):
        line = t.run(*record, "--max-seconds", 1, "--out", kept)
    t.check("a file in use is refused at the start", "in use" in line.get("error", ""), line)
    line = t.run(*record, "--max-seconds", 1, "--out", kept)
    t.check("a good recording replaces the old file", line["ok"] and t.run("analyze", kept)["ok"] and not list(t.home.glob("*.partial.mp4")), line)

    kept.write_bytes(b"older recording")
    started = t.run("start", *record[1:], "--bitrate", 20, "--out", kept)
    time.sleep(1)
    unlock = lock_end(started["status"]["partial_file"])
    status = wait_for(lambda: next((s for s in t.run("status", "--session", started["session"])["sessions"] if s["state"] == "error"), None), 8) or {}
    unlock()
    saved = status.get("partial_file") or status.get("output", "")
    t.check("a write error keeps the old file", "writing the picture" in status.get("error", "") and kept.read_bytes() == b"older recording"
            and saved != str(kept) and os.path.isfile(saved), status)
    if os.path.isfile(saved) and saved != str(kept):
        os.remove(saved)

    # Two sessions with one target, and the partial file of an earlier, interrupted recording.
    same, rescued = t.home / "same.mp4", t.home / "same.partial.mp4"
    rescued.write_bytes(b"rescued recording")
    first = t.run("start", *record[1:], "--out", same)
    failed = t.run(*record, "--crop", "5000,5000,10,10", "--out", same)
    # Level 5.2 has no 120 frames per second at this size, so creating the video file fails. An encoder that takes it anyway
    # makes a third recording, which has to survive too.
    third = t.run(*record, "--canvas", "4096x2304", "--fps", 120, "--max-seconds", 0.5, "--out", same)
    second = t.run("start", *record[1:], "--out", same)
    t.check("a failed start leaves the other session alone", first["ok"] and not failed["ok"] and "partial_file" not in third["status"] and os.path.isfile(first["status"].get("partial_file", "")), (first, failed, third))
    time.sleep(1.5)
    ended = [t.run("stop", "--session", s["session"])["stopped"][0] for s in (first, second)] + ([third["status"]] if third["ok"] else [])
    outputs = {s["output"] for s in ended}
    t.check("sessions with one target keep every recording", len(outputs) == len(ended) and str(same) in outputs and all(os.path.isfile(o) and t.run("analyze", o)["ok"] for o in outputs), ended)
    t.check("the changed name is reported", all(("warning" in s and s["output"] in s["warning"]) == (s["output"] != str(same)) for s in ended), ended)
    t.check("an older partial file is kept", rescued.read_bytes() == b"rescued recording" and list(t.home.glob("same*.partial.mp4")) == [rescued])

    # The source of a smaller copy has the name that a temporary file could have.
    video = same.read_bytes()
    rescued.write_bytes(video)
    line = t.run("compress", rescued, "--out", t.home / "copy.partial.mp4")
    t.check("compress works on a partial name", line["ok"] and rescued.read_bytes() == video, line)
    line = t.run("compress", rescued, "--out", same)
    t.check("compress keeps its source", line["ok"] and rescued.read_bytes() == video and t.run("analyze", same)["ok"], line)
    # Names that are chosen automatically are taken by other recordings.
    others = [t.home / "named.small.mp4", t.home / "named.sheet.png"]
    for other in others:
        other.write_bytes(b"other file")
    status = t.run(*record, "--max-seconds", 1, "--compressed", "--sheet", "all:count=2", "--out", t.home / "named.mp4")["status"]
    again = [t.run("compress", t.home / "named.mp4").get("compressed_output"), t.run("sheet", t.home / "named.mp4").get("output")]
    t.check("extra files take free names", [status.get("compressed_output"), status.get("sheet_output")] == [str(t.home / "named.small-2.mp4"), str(t.home / "named.sheet-2.png")]
            and again == [str(t.home / "named.small-3.mp4"), str(t.home / "named.sheet-3.png")] and all(map(os.path.isfile, again)), (status, again))
    t.check("and keep the other files", all(other.read_bytes() == b"other file" for other in others))
    broken = t.home / "broken.partial.mp4"
    broken.write_bytes(video[:len(video) // 2])
    line = t.run("compress", broken, "--out", t.home / "broken.mp4")
    t.check("a failed copy keeps its source", not line["ok"] and broken.exists() and not (t.home / "broken.mp4").exists(), line)
    link = t.home / "link.mp4"
    os.link(rescued, link)
    refused = [t.run("compress", rescued, "--out", link), t.run("sheet", rescued, "--out", link), t.run("sheet", rescued, "--preview", rescued),
               t.run("analyze", rescued, "--frame-at", 0, "--frame-png", rescued)]
    t.check("an output that is the source is refused", not any(r["ok"] for r in refused) and rescued.read_bytes() == video, refused)
    t.check("no temporary file is left", not [p for p in t.home.glob("*.partial.*") if p.name.split(".")[1].split("-")[0].isdigit()])

    for size in ("4096x2304", "2304x4096", "3072x3072"):
        line = t.run(*record, "--canvas", size, "--max-seconds", 0.5, "--out", t.home / f"{size}.mp4")
        t.check(f"largest canvas {size}", line["ok"], line)

    started = t.run("start", *record[1:], "--compressed", "--out", t.home / "shutdown.mp4")
    time.sleep(1.5)
    send = recorder_window(started["status"]["recorder_pid"])
    answer = send(0x11, 0)  # WM_QUERYENDSESSION, only to the recorder of this test
    status = t.run("status", "--session", started["session"])["sessions"][0]
    t.check("signing out completes the recording", answer == 1 and status["state"] == "finished" and t.run("analyze", status["output"])["ok"], status)
    t.check("and leaves out the smaller copy", "shutting down" in status.get("compressed_error", ""), status)

    slow = t.run("start", *record[1:], "--compressed", "--canvas", "2560x1440", "--out", t.home / "first.mp4")
    time.sleep(6)
    newer = time.time()
    t.run("start", *record[1:], "--compressed", "--canvas", "2560x1440", "--out", t.home / "second.mp4")
    begun = time.time()
    time.sleep(6)
    stopped = {s["session"]: s for s in t.run("stop")["stopped"]}
    first = stopped.pop(slow["session"])["elapsed_seconds"]
    second = stopped.popitem()[1]["elapsed_seconds"]
    t.check("stop asks all sessions at once", first - second < 6 + (begun - newer) + 0.8, (first, second, begun - newer))
    t.end(window)

    window = t.test_window("AR minimized", "--minimized", seconds=20)
    for mode in ("window", "foreground"):
        line = t.run("start", "--hwnd", window.window, "--mode", mode, "--no-audio", "--out", t.home / "minimized.mp4")
        t.check(f"{mode}: a minimized window is refused", "minimized" in line.get("error", ""), line)
    t.end(window)

    # The index stays whole, the samples are lost.
    data = (t.home / "isolation video.mp4").read_bytes()
    samples = data.index(b"mdat") + 12
    size = int.from_bytes(data[samples - 16:samples - 12], "big")
    (t.home / "damaged.mp4").write_bytes(data[:samples] + bytes(size - 16) + data[samples + size - 16:])
    line = t.run("analyze", t.home / "damaged.mp4")
    t.check("a damaged file is an error", not line["ok"] and "damaged" in line["error"], line)
    (t.home / "cut.mp4").write_bytes(index_first(data)[:len(data) // 2])
    line = t.run("analyze", t.home / "cut.mp4")
    t.check("a file that was cut off is an error", not line["ok"] and "warning" not in line, line)


def check_ends():
    window = t.test_window("AR hides", "--second-window", "--hide-at", 2, seconds=20)  # like an app that goes to the notification area
    line = t.run("record", "--hwnd", window.window, "--mode", "composite", "--no-audio", "--max-seconds", 12, "--out", t.home / "hidden.mp4")
    t.check("composite ends when the chosen window is hidden", line.get("ok") and line["status"]["stop_reason"] == "window_closed", line)
    t.end(window)
    window = t.test_window("AR ends", seconds=4)
    started = t.run("start", "--hwnd", window.window, "--no-audio", "--out-dir", t.home)
    t.check("automatic file name in the folder", started.get("ok") and started["status"]["output"].startswith(str(t.home)), started)
    session = started.get("session", "")
    final = wait_for(lambda: next((s for s in t.run("status", "--session", session)["sessions"] if s["state"] == "finished"), None), 15)
    t.check("closing the window ends the recording", final and final["stop_reason"] == "window_closed", final)
    window = t.test_window("AR ends", seconds=20)
    line = t.run("record", "--hwnd", window.window, "--no-audio", "--max-seconds", 1, "--out", t.home / "limit.mp4")
    t.check("record stops at the time limit", line.get("ok") and line["status"]["stop_reason"] == "max_seconds" and 0.9 < line["status"]["elapsed_seconds"] < 1.2, line)
    t.run("settings", "--compressed", "true", "--max-seconds", "1")
    line = t.run("record", "--hwnd", window.window, "--no-audio", "--no-compressed", "--out", t.home / "settings.mp4")
    t.check("settings apply and options override them", line.get("ok") and line["status"]["max_seconds"] == 1 and "compressed" not in line["status"], line)


check_isolation()
check_modes()
check_ends()
check_safety()
t.finish()
