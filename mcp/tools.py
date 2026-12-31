"""The MCP tools: names, descriptions, parameters, and the AppRecorder.exe option that each parameter becomes."""
from dataclasses import dataclass, field


@dataclass(frozen=True)
class Param:
    schema: dict
    option: str = ""        # command-line option; empty: the server handles the parameter itself
    required: bool = False


@dataclass(frozen=True)
class Tool:
    description: str
    command: str            # AppRecorder.exe command; empty: no command
    params: dict = field(default_factory=dict)
    timeout: int = 120      # seconds
    preview: str = ""       # option that writes a PNG for the reply
    any_version: bool = False  # works with programs of another version too
    defaults: dict = field(default_factory=dict)  # values the tool uses instead of the ones of the program

    def input_schema(self):
        schema = {"type": "object", "properties": {name: p.schema for name, p in self.params.items()}, "additionalProperties": False}
        required = [name for name, p in self.params.items() if p.required]
        return schema | ({"required": required} if required else {})


def text(option, description, **more):
    return Param({"type": "string", "description": description, **more}, option)


def integer(option, description, minimum=1, **more):
    return Param({"type": "integer", "description": description, "minimum": minimum, **more}, option)


def number(option, description, minimum=0):
    return Param({"type": "number", "description": description, "minimum": minimum}, option)


def flag(option, description):
    return Param({"type": "boolean", "description": description}, option)


FILE = Param({"type": "string", "description": "Path of the MP4."}, "file", required=True)
RETURN_IMAGE = flag("", "Add a downscaled picture to the reply. Default true.")

TARGET = {
    "hwnd": text("hwnd", 'Window handle such as "0x1A2B3C", from list_windows. The most exact way; the other target parameters are then ignored.'),
    "pid": integer("pid", "Process id."),
    "process": text("process", 'Executable name, for example "notepad" or "notepad.exe".'),
    "title": text("title", "Part of the window title; upper and lower case are the same."),
}

SCENE = {
    "mode": text("mode", "window = only the chosen window. foreground = the window with the app's menus, dropdowns and tooltips at their place on the screen. "
                         "composite = every visible window of the app. Default: the shared setting, else window.", enum=["window", "foreground", "composite"]),
    "canvas": text("canvas", 'Picture size: "auto" (the window, or all windows in composite mode) or "WIDTHxHEIGHT", at most 4096 per side and no more area than 4096x2304. A width that is not divisible by 16 is rounded up; status.width and status.height give the real size.'),
    "layout": text("layout", "fixed = 1:1 by screen position (default for foreground and composite). fit = scaled to the canvas with bars (default for window).", enum=["fixed", "fit"]),
    "margin": integer("margin", "Pixels of room around an automatic canvas in fixed layout, for menus that stick out of the window.", 0),
    "background": text("background", "Color where no window is: #RRGGBB, r,g,b or a name. Default black."),
    "follow_front": flag("follow-front", "Foreground mode: follow the app's frontmost main window."),
    "client_only": flag("client", "Show only the client area of the main window."),
    "crop": text("crop", 'Show only this part of the main window: "x,y,width,height" in pixels.'),
    "cursor": flag("cursor", "Include the mouse cursor."),
}

SHEET_SPEC = '"FROM-TO[:every=N|:step=S|:count=N][:cols=C][:rows=R][:width=W][:nolabels]", for example "2-3:every=5:cols=5" or "all:count=20"'

SETTINGS = {
    "mode": "", "canvas": "", "layout": "", "margin": "", "background": "", "follow_front": "true or false", "cursor": "true or false",
    "audio": "true or false", "fps": "", "max_seconds": "0 = no limit. start_recording uses its own default of 600.", "out_dir": "Folder for recordings.",
    "compressed": "true or false: write a smaller copy after every recording.", "compressed_max_mb": "", "compressed_height": "",
    "sheet": "true or false: write a contact sheet after every recording.", "sheet_spec": f"What that sheet shows: {SHEET_SPEC}.",
}

TOOLS = {
    "list_windows": Tool(
        "List the windows that can be recorded: hwnd, pid, process, title, size, minimized.", "list",
        {"filter": text("filter", "Only windows whose title or process name contains this.")}),
    "start_recording": Tool(
        "Start recording one application's window to an MP4 file in the background. Windows of other apps that lie on top do not appear, and only the sound "
        "of the target's process and its child processes is recorded; File Explorer is recorded without sound. The window must not be minimized, except in composite mode. "
        "The recording ends when the window is closed. All given target parameters must match. Returns a session id. Always call "
        "stop_recording to complete the file.", "start",
        TARGET | SCENE | {
            "output": text("out", "Path of the .mp4 file; an existing file is replaced. Default: <process>_<time>.mp4 in the Videos\\AppRecorder folder of the user."),
            "fps": integer("fps", "Frames per second. Default 30. The encoder takes at most about 64 at 3840x2160.", maximum=120),
            "audio": flag("audio", "Record the app's sound. Default true."),
            "audio_pid": integer("audio-pid", "Record the sound of this process and its children instead."),
            "also_pids": Param({"type": "array", "items": {"type": "integer"}, "description": "Process ids of more apps: their sound is mixed in, and in composite mode their windows are drawn too."}, "also-pid"),
            "include_popups": flag("secondary-windows", "Let Windows add the window's own pop-ups (Windows 11 24H2 and later). mode=foreground works everywhere."),
            "max_seconds": number("max-seconds", "Stop by itself after this time, in case nobody stops it. Default 600; 0 = no limit."),
            "bitrate_mbps": number("bitrate", "Video bitrate in Mbit/s. Default: from size and frame rate."),
            "compressed": flag("compressed", "After stopping, also write a smaller copy <name>.small.mp4. The original is kept."),
            "compressed_max_mb": number("compressed-max-mb", "Size target of the smaller copy. Default 25."),
            "compressed_height": integer("compressed-height", "Greatest height of the smaller copy. Default 1080.", 64),
            "sheet": Param({"type": ["string", "boolean"], "description": f"After stopping, also write a contact sheet <name>.sheet.png: true (the shared default), false or {SHEET_SPEC}. Several are separated by a semicolon."}, "sheet"),
            "sheet_from": number("sheet-from", "One more contact sheet, by single values: start in seconds."),
            "sheet_to": number("sheet-to", "End in seconds."),
            "sheet_every": integer("sheet-every", "Every Nth frame."),
            "sheet_step_seconds": number("sheet-step", "One frame every S seconds."),
            "sheet_columns": integer("sheet-columns", "Frames per row. Default 5."),
        }, defaults={"max_seconds": 600}),
    "stop_recording": Tool(
        "Stop a recording and complete its MP4. Without session this stops ALL active recordings, including ones the user started in the GUI or elsewhere, so "
        "pass the session id from start_recording. Returns output (with a warning when the wanted name was taken) and, when they were asked for, compressed_output and sheet_output (or compressed_error "
        "and sheet_error). Writing a smaller copy of a long recording can take minutes.", "stop",
        {"session": text("session", "Session id. Leave it out only to stop every active recording.")}, timeout=1800, any_version=True),
    "recording_status": Tool(
        "Show recording sessions, newest first: state, elapsed seconds, frames, dropped frames, seconds of sound, output, errors.", "status",
        {"session": text("session", "Only this session."),
         "active_only": flag("active", "Only recordings that are still running."),
         "limit": integer("limit", "Greatest number of sessions. Default 10.")}, any_version=True),
    "screenshot_window": Tool(
        "Save a PNG of one application's window without the windows on top of it, and return a downscaled picture.", "screenshot",
        TARGET | SCENE | {
            "output": text("out", "Path of the file, ending with .png; an existing file is replaced. Default: <process>_<time>.png in the Pictures\\AppRecorder folder of the user."),
            "return_image": RETURN_IMAGE,
            "preview_max": integer("preview-max", "Longest side of the returned picture. Default 1280.", 16)}, preview="preview", defaults={"preview_max": 1280}),
    "analyze_recording": Tool(
        "Check an MP4: streams, length, sound level in total and per time window, and optionally one frame as a picture. A warning says that the sound ends before the picture. Use it before saying that a recording worked.", "analyze",
        {"file": FILE,
         "window_seconds": Param({"type": "number", "description": "Length of one sound level window. Default 1.", "exclusiveMinimum": 0}, "window"),
         "freqs": text("freqs", 'Also measure these tones, in Hz: "440,1000".'),
         "frame_at": number("frame-at", "Return the frame at this time, in seconds.")}, timeout=300, defaults={"window_seconds": 1}),
    "compress_recording": Tool(
        "Write a smaller copy of an MP4: scaled down with the same aspect and with a bitrate that fits the size target. The original is not changed.", "compress",
        {"file": FILE,
         "output": text("out", "Path of the copy; an existing file is replaced. Default <name>.small.mp4, or a free name when that exists; compressed_output is the real path."),
         "max_mb": number("max-mb", "Size target in MB. Default 25."),
         "height": integer("height", "Greatest height. Default 1080.", 16)}, timeout=1800),
    "make_contact_sheet": Tool(
        "Lay out the frames of a time range of an MP4 in one PNG, in reading order and with their times. Choose frames with one of every, step_seconds or count. "
        "Returns the times and a downscaled picture. The video is not changed.", "sheet",
        {"file": FILE,
         "from_seconds": number("from", "Start of the range. Default 0."),
         "to_seconds": number("to", "End of the range, inclusive. Default the end of the video."),
         "every": integer("every", "Every Nth frame of the video."),
         "step_seconds": number("step-seconds", "One frame every S seconds."),
         "count": integer("count", "N frames spread over the range. Default 20."),
         "columns": integer("columns", "Frames per row. Default 5."),
         "rows": integer("rows", "Fixed number of rows; frames that do not fit are left out. Default as many as needed."),
         "thumb_width": integer("thumb-width", "Width of one frame in pixels. Default the video's width, at most 480."),
         "labels": flag("labels", "Write the time on each frame. Default true."),
         "output": text("out", "Path of the file, ending with .png; an existing file is replaced. Default <name>.sheet.png, or a free name when that exists."),
         "spec": text("spec", f"Everything in one text: {SHEET_SPEC}. The other parameters override it."),
         "return_image": RETURN_IMAGE,
         "preview_max": integer("preview-max", "Longest side of the returned picture. Default 1600.", 16)}, timeout=900, preview="preview", defaults={"preview_max": 1600}),
    "recorder_settings": Tool(
        "Read or change the defaults that the GUI, the command line and these tools share. Changing them also changes what the user sees in the GUI, so do it only "
        "when asked. Without parameters it only reads. An empty text removes a setting.", "settings",
        {name: Param({"type": "string"} | ({"description": description} if description else {}), name.replace("_", "-")) for name, description in SETTINGS.items()}),
    "open_gui": Tool("Open the AppRecorder window for the user, optionally with a window already chosen.", "", TARGET),
}
