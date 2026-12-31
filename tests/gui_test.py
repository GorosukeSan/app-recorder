"""Drives the GUI with window messages. Usage: python tests/gui_test.py [BIN_FOLDER] [--keep]

Records test windows only. The real mouse and keyboard are not used and no window takes the focus.
"""
import ctypes
import ctypes.wintypes as w
import json
import os
import stat
import subprocess
import time

from harness import Tests, wait_for

FILTER, MODE, MARGIN, FPS, SMALL_COPY, FOLDER, LIMIT = 1003, 1012, 1016, 1018, 1038, 1032, 1035
LIST, PREVIEW_SIZE, START, STOP, STATE, DETAIL, STATUS_BAR = 1001, 1006, 1050, 1051, 1052, 1053, 1060
WM_GETTEXT, WM_CLOSE, WM_QUERYENDSESSION, WM_COMMAND, BM_SETCHECK, EM_SETSEL, EM_REPLACESEL = 0x0D, 0x10, 0x11, 0x111, 0xF1, 0xB1, 0xC2
LVM_GETITEMCOUNT, LVM_GETSELECTEDCOUNT = 0x1004, 0x1032
CB_SETCURSEL, CBN_SELCHANGE = 0x14E, 1

user32 = ctypes.WinDLL("user32")
user32.SendMessageW.argtypes = user32.PostMessageW.argtypes = [w.HWND, w.UINT, ctypes.c_size_t, ctypes.c_ssize_t]
user32.SendMessageW.restype = ctypes.c_ssize_t
user32.GetDlgItem.argtypes, user32.GetDlgItem.restype = [w.HWND, ctypes.c_int], w.HWND
user32.FindWindowExW.argtypes, user32.FindWindowExW.restype = [w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR], w.HWND
user32.GetWindowThreadProcessId.argtypes = [w.HWND, ctypes.POINTER(w.DWORD)]
user32.GetForegroundWindow.restype = w.HWND
user32.IsWindowEnabled.argtypes = [w.HWND]


class Gui:
    def __init__(self, tests, *arguments):
        startup = subprocess.STARTUPINFO(dwFlags=subprocess.STARTF_USESHOWWINDOW, wShowWindow=4)  # shown, not activated
        self.process = subprocess.Popen([str(tests.bin / "AppRecorderGui.exe"), "--no-dialogs", *arguments], env=tests.env, startupinfo=startup)
        tests.processes.append(self.process)
        self.window = wait_for(self._find, 10)
        time.sleep(0.8)

    came_to_front = False

    def _find(self):
        window, pid = None, w.DWORD()
        while window := user32.FindWindowExW(None, window, "AppRecorderOpen.Main", None):
            user32.GetWindowThreadProcessId(window, ctypes.byref(pid))
            if pid.value == self.process.pid:
                return window

    def send(self, item, message, wparam=0, lparam=0):
        return user32.SendMessageW(user32.GetDlgItem(self.window, item), message, wparam, lparam)

    def command(self, item, notification=0):
        user32.SendMessageW(self.window, WM_COMMAND, notification << 16 | item, user32.GetDlgItem(self.window, item))
        Gui.came_to_front |= user32.GetForegroundWindow() == self.window

    def click(self, item):  # BM_CLICK would activate the window
        if self.enabled(item):
            self.command(item)

    def tick(self, item, on):
        self.send(item, BM_SETCHECK, on)
        self.command(item)

    def text(self, item):
        buffer = ctypes.create_unicode_buffer(2048)
        self.send(item, WM_GETTEXT, 2048, ctypes.addressof(buffer))  # for the status bar: its first part
        return buffer.value

    def put(self, item, text):
        buffer = ctypes.create_unicode_buffer(text)
        field = user32.GetDlgItem(self.window, item)
        # A combo box reports only what is typed into its edit control.
        field = user32.FindWindowExW(field, None, "Edit", None) or field
        user32.SendMessageW(field, EM_SETSEL, 0, -1)
        user32.SendMessageW(field, EM_REPLACESEL, 1, ctypes.addressof(buffer))

    def choose(self, item, index):
        self.send(item, CB_SETCURSEL, index)
        self.command(item, CBN_SELCHANGE)

    def enabled(self, item):
        return bool(user32.IsWindowEnabled(user32.GetDlgItem(self.window, item)))

    def close(self):
        user32.PostMessageW(self.window, WM_CLOSE, 0, 0)
        return wait_for(lambda: self.process.poll() is not None, 20)

    def recording(self):
        return self.text(STATE).startswith("Recording")

    def saved(self, start="Saved"):
        return self.text(STATUS_BAR).startswith(start)


def main():
    t = Tests("gui")
    title, videos, settings_file = f"AR sample {os.getpid()}", t.home / "videos \u9332\u753b", t.home / "settings.json"

    def settings():
        while True:
            try:
                return json.loads(settings_file.read_text("utf-8"))
            except PermissionError:  # the program is replacing the file
                time.sleep(0.01)

    settings_file.write_text(json.dumps({"mode": "window", "fps": "24", "audio": "false", "out_dir": str(videos), "compressed_height": "720"}))
    sample = t.test_window(title, "--x", 60, "--y", 60, seconds=150)
    gui = Gui(t, "--title", title, "--filter", title)
    t.check("reads the settings", gui.text(FPS) == "24" and gui.text(FOLDER) == str(videos), (gui.text(FPS), gui.text(FOLDER)))
    t.check("the filter leaves the test window, chosen", gui.send(LIST, LVM_GETITEMCOUNT) == 1 and gui.send(LIST, LVM_GETSELECTEDCOUNT) == 1)
    t.check("shows a preview", wait_for(lambda: "pixels" in gui.text(PREVIEW_SIZE), 5), gui.text(PREVIEW_SIZE))
    gui.put(FPS, "20")
    time.sleep(1)
    t.check("saves an edit and keeps the rest", settings() == {"mode": "window", "fps": "20", "audio": "false", "out_dir": str(videos), "compressed_height": "720"}, settings())
    t.run("settings", "--margin", "12")
    gui.put(FPS, "15")
    time.sleep(0.8)
    t.check("keeps a change of the CLI", (settings()["margin"], settings()["fps"]) == ("12", "15"), settings())
    t.check("shows a change of the CLI", wait_for(lambda: gui.text(MARGIN) == "12", 4), gui.text(MARGIN))
    gui.choose(MODE, 1)
    time.sleep(0.8)
    t.check("mode is saved", settings()["mode"] == "foreground", settings())
    gui.choose(MODE, 0)
    gui.put(FPS, "many")
    time.sleep(0.8)
    t.check("does not save a value that cannot be used", settings()["fps"] == "15" and gui.text(STATUS_BAR).startswith("Frame rate:"), gui.text(STATUS_BAR))
    gui.click(START)
    t.check("does not start with it", gui.text(STATE) == "Ready" and gui.enabled(START))
    gui.put(FPS, "15")

    gui.click(START)
    t.check("starts recording", wait_for(gui.recording, 15), gui.text(STATUS_BAR))
    t.check("locks the options while recording", not any(map(gui.enabled, (START, LIST, FPS, FOLDER))) and gui.enabled(STOP))
    time.sleep(2.2)
    t.check("shows the time", gui.text(STATE) >= "Recording  0:00:01", gui.text(STATE))
    gui.click(STOP)
    t.check("stops and saves", wait_for(gui.saved, 20), gui.text(STATUS_BAR))
    files = list(videos.glob("*.mp4"))
    t.check("the video opens", len(files) == 1 and t.run("analyze", files[0]).get("ok"), files)
    t.check("unlocks the options", gui.enabled(START) and gui.enabled(LIST) and not gui.enabled(STOP))

    gui.put(LIMIT, "1")
    gui.tick(SMALL_COPY, True)
    gui.click(START)
    t.check("reports the time limit and the smaller copy", wait_for(lambda: gui.saved("Time limit reached") and "smaller copy" in gui.text(STATUS_BAR), 30), gui.text(STATUS_BAR))
    gui.tick(SMALL_COPY, False)
    gui.put(LIMIT, "0")
    time.sleep(0.8)

    t.run("start", "--title", title, "--no-audio")
    t.check("shows a recording of the CLI", wait_for(lambda: gui.recording() and gui.enabled(STOP), 6), gui.text(STATE))
    t.end(gui.process)  # the GUI dies, the recording goes on
    gui = Gui(t, "--title", title, "--filter", title)
    t.check("a new GUI finds the recording", wait_for(gui.recording, 6), gui.text(STATE))
    gui.click(STOP)
    t.check("and stops it", wait_for(gui.saved, 20) and not t.run("status", "--active")["sessions"], gui.text(STATUS_BAR))

    gui.click(START)
    wait_for(gui.recording, 15)
    time.sleep(1)
    user32.SendMessageW(gui.window, WM_QUERYENDSESSION, 0, 0)  # what Windows sends before it shuts down
    newest = max(videos.glob("*.mp4"), key=os.path.getmtime)
    t.check("completes the file before a shutdown", not t.run("status", "--active")["sessions"] and t.run("analyze", newest).get("ok"), newest)
    wait_for(lambda: gui.enabled(START), 6)

    before = set(videos.glob("*.mp4"))
    gui.put(FOLDER, str(t.exe / "sub"))
    gui.click(START)
    t.check("does not start with a folder it cannot write to", gui.text(STATUS_BAR).startswith("Cannot write") and gui.text(STATE) == "Ready", gui.text(STATUS_BAR))
    gui.put(FOLDER, str(videos))
    time.sleep(0.8)

    os.chmod(settings_file, stat.S_IREAD)
    gui.put(FPS, "31")
    t.check("says when the settings cannot be saved", wait_for(lambda: gui.saved("Cannot save"), 3), gui.text(STATUS_BAR))
    os.chmod(settings_file, stat.S_IWRITE)
    gui.put(FPS, "32")
    t.check("saves them later", wait_for(lambda: settings()["fps"] == "32", 3), settings())

    gui.click(START)
    wait_for(gui.recording, 15)
    t.check("closing the window saves the recording first", gui.close() and not t.run("status", "--active")["sessions"])
    before = set(videos.glob("*.mp4"))
    gui = Gui(t, "--title", title, "--filter", title)
    t.end(sample)
    t.check("a closed window leaves the list", wait_for(lambda: gui.send(LIST, LVM_GETITEMCOUNT) == 0, 6))
    gui.click(START)
    t.check("does not start without a window", gui.text(STATUS_BAR).startswith("Choose the window") and set(videos.glob("*.mp4")) == before, gui.text(STATUS_BAR))
    t.check("closes", gui.close())

    settings_file.write_text('{"fps": "48", "mode": "win')
    gui = Gui(t, "--filter", title)
    t.check("reports damaged settings", "damaged" in gui.text(STATUS_BAR) and gui.text(FPS) == "48", gui.text(STATUS_BAR))
    gui.put(FPS, "50")
    time.sleep(0.8)
    kept = list(t.home.glob("settings.broken-*.json"))
    t.check("keeps the damaged file", len(kept) == 1 and settings()["fps"] == "50", kept)
    t.check("closes again", gui.close())
    t.check("never comes to the front by itself", not Gui.came_to_front)
    t.finish()


if __name__ == "__main__":
    main()
