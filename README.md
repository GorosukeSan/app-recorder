# AppRecorder

Records **one Windows application** to MP4: only its windows and only its own sound. Windows of other apps that lie on top do not appear, and music or notifications of other apps are not heard.

It is a GUI, a command line tool, and a [Claude Code](https://code.claude.com) plugin (MCP server and skill) in one.

<img src="docs/gui.png" width="720" alt="The AppRecorder window: a list of windows, a live preview, options for capture and output, and buttons to start and stop">

- **Three modes**: one window, the window with its menus and pop-ups, or all windows of the app.
- **Runs in the background**: covered windows are recorded too, and the recording outlives the program that started it.
- **Smaller copy**: an extra MP4 that fits a size target.
- **Contact sheet**: frames of a time range in one PNG, each with its time.
- **Screenshots** of a single window, and **analysis** of a video: streams, sound levels, one frame.

Record only what you have permission to record: the content, and the people who can be seen or heard.

## Requirements

- Windows 11, 64-bit (x64); the N editions also need the Media Feature Pack from Windows' optional features
- For the MCP server: Python 3.10 or later on the `PATH` as `python`; standard library only
- For building: Visual Studio 2022 or later (or its Build Tools) with the C++ workload, which includes CMake and Ninja

## Install

### As a Claude Code plugin

```
/plugin marketplace add GorosukeSan/app-recorder
/plugin install app-recorder@app-recorder
```

The programs are not part of the repository. The skill asks before it runs `scripts/setup.ps1`, which downloads the matching release, checks its SHA-256 and unpacks it into the data folder of the plugin. After an update of the plugin it asks again when the programs are outdated.

To use the GUI, ask Claude to open it: "Open the AppRecorder window".

### The programs alone

```powershell
git clone https://github.com/GorosukeSan/app-recorder
cd app-recorder
powershell -ExecutionPolicy Bypass -File scripts\setup.ps1     # download into bin\
```

or build them, also into `bin\`:

```bat
build.bat
```

`setup.ps1 -Dest FOLDER` installs somewhere else, and `-ZipPath FILE.zip` uses a zip that is already there.

## GUI

Start `bin\AppRecorderGui.exe` (plugin users: ask Claude to open it), choose a window, press **Start recording**, then **Stop**. The status bar shows the elapsed time and the free space. **Advanced** holds the layout, the background color, the limits of the smaller copy and the frames of the contact sheet. F5 refreshes the list. Recordings that the command line or Claude started appear here as well and can be stopped.

Options: `--filter TEXT`, and `--hwnd`, `--pid`, `--process`, `--title` to choose a window at the start.

## Command line

```bat
bin\AppRecorder list --filter notepad
bin\AppRecorder start --process notepad --mode foreground --margin 150 --max-seconds 120
bin\AppRecorder status --active
bin\AppRecorder stop --session ID
bin\AppRecorder analyze video.mp4 --frame-at 3 --frame-png frame.png
```

| Command | What it does |
|---|---|
| `list` | list the windows that can be recorded |
| `start` | start recording in the background; prints a session id |
| `stop` | stop one session, or **every** active session when no id is given, and complete the files |
| `status` | show sessions, newest first |
| `record` | record in this console until Ctrl+C or `--max-seconds` |
| `screenshot` | save a PNG of the target |
| `compress FILE` | write a smaller copy |
| `sheet FILE` | write a contact sheet |
| `analyze FILE` | show streams, sound levels and one frame |
| `settings` | print or change the shared defaults |
| `testwindow` | open a colored window with a tone, for tests |

`bin\AppRecorder help COMMAND` prints all options; [references/options.md](skills/app-recorder/references/options.md) explains the important ones. Every command prints one line of JSON with `ok`, and `error` when something went wrong; the exit code is 0 or 1. Unknown options and values that cannot be used are errors.

## Modes

| `--mode` | Picture | Layout |
|---|---|---|
| `window` (default) | only the chosen window | scaled to the canvas |
| `foreground` | the window with the app's menus, dropdowns and tooltips where they are on the screen | 1:1 |
| `composite` | every visible window of the app | 1:1 |

The canvas is chosen when the recording starts. `--margin` adds room for menus that stick out of the window, `--canvas 1920x1080` sets a fixed size, at most 4096 pixels per side and no more area than 4096x2304, the limit of H.264 encoders; at 3840x2160 they take about 64 frames per second, at 4096x2304 about 56. The width is rounded up to a multiple of 16 and the height to an even number, so 1366x768 becomes 1376x768; the status shows both.

Every mode ends the recording when the chosen window is closed or stays hidden for two seconds.

## MCP server

`mcp/server.py` speaks MCP over stdio. The plugin registers it; for another client, run it with `python`.

Tools: `list_windows`, `start_recording`, `stop_recording`, `recording_status`, `screenshot_window`, `analyze_recording`, `compress_recording`, `make_contact_sheet`, `recorder_settings`, `open_gui`.

`stop_recording` without a session id stops every active recording, including ones you started yourself in the GUI.

## Files and settings

| What | Where |
|---|---|
| Videos | `%USERPROFILE%\Videos\AppRecorder` |
| Screenshots | `%USERPROFILE%\Pictures\AppRecorder` |
| Settings and session states | `%LOCALAPPDATA%\AppRecorderOpen` |

`settings.json` holds the defaults that the GUI, the command line and the MCP server share. `--no-settings` ignores it.

| Environment variable | Meaning |
|---|---|
| `APP_RECORDER_HOME` | one folder for settings, sessions and the default output |
| `APP_RECORDER_EXE` | full path of the `AppRecorder.exe` that the MCP server uses |

Nothing is sent over the network, except that `setup.ps1` downloads the release from GitHub.

## Limits

- Sound is separated by process, not by window: two tabs of one browser cannot be told apart.
- An app here is a process with all its child processes. A program that starts others, such as a launcher or a terminal, therefore brings along their sound, and in `composite` mode their windows.
- File Explorer is the parent of everything started from the taskbar or the desktop. Its windows are recorded without those apps and without sound.
- A minimized window can only be chosen in `composite` mode.
- While a window is minimized Windows sends no pictures: `window` and `foreground` repeat the last one, `composite` leaves the window out.
- The canvas does not grow during a recording. In the 1:1 layout, what grows out of it is cut off.
- Video protected by DRM is black.
- Pictures are combined on the CPU. Frames that a slow PC leaves out are counted as `dropped_frames` in the status.
- A recording is written as `<name>.<process id>.partial.mp4` (`partial_file` in the status) and gets its name when it is complete; only then is an older file of that name replaced. Ending the recorder process instead of stopping it leaves the partial file, which does not play.
- Only the file that existed at the start is replaced. When two sessions record to one name, the later one to finish is saved as `<name>-2.mp4`; `output` and `warning` in its status say so.
- When the user signs out or Windows shuts down, the recording is completed first; the smaller copy and the contact sheet are left out.

## Development

| Folder | Contents |
|---|---|
| `src/core` | text, JSON, options, settings, processes, windows |
| `src/capture`, `src/audio`, `src/encode` | picture, sound, Media Foundation |
| `src/session` | the recorder process, its options and session files |
| `src/tools` | contact sheet, analysis, screenshot, test window |
| `src/cli`, `src/gui` | the two programs |

```bat
ctest --test-dir build
python tests\record_test.py
python tests\gui_test.py
```

`ctest` needs no desktop; it also packs and installs the programs into a temporary folder. The other two open their own test windows, play a quiet tone for less than 30 seconds, and leave other windows, the mouse and your settings alone.

`python scripts\make_icon.py` draws `assets/icon.ico` from `assets/icon.svg`.

## License

[MIT](LICENSE)
