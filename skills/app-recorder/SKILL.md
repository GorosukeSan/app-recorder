---
name: app-recorder
description: Records or takes screenshots of ONE application on this Windows PC - only its windows, without other apps on top, and only its own sound - with the app-recorder MCP tools or the AppRecorder command line. Use when asked to record, film or capture an app window, a demo or a bug, to record menus and dropdowns too, to save a clean PNG of a window, to check that a recording has picture and sound, to shrink a recording to a file size, to lay out frames of a video in one image (contact sheet), or to open the recorder's GUI or change its defaults.
---

# App recorder

## Rules

- **Always stop what you start.** Pass the session id to `stop_recording`; it completes the file. Never end the recorder process: the MP4 would not play. Keep `max_seconds` as a safety net (600 by default over MCP).
- `stop_recording` without a session stops **every** active recording, including the user's own. Leave the id out only when that is what the user wants.
- **Check before you report.** Run `analyze_recording` with `frame_at`, look at the frame, and check length and sound. Only then say that it recorded.
- **Know what belongs to the app.** The recording holds the process of the window and its child processes: the sound of all of them, and their windows in `composite` mode. A launcher or a terminal brings along what it started. File Explorer is recorded without sound and without the apps started from the taskbar.
- **Do not operate the target app.** Recording only reads. Do not click, open menus, or close windows; when the video needs an action, ask the user to do it while you record.
- **Do not change shared settings unasked.** `recorder_settings` also changes the user's GUI. Use the parameters of a single call instead.
- Record only what the user asked for. Say so when other people or private content would be in the picture or the sound.

## Steps

1. `list_windows` with `filter`; take the `hwnd` of the right window.
2. `start_recording` with that `hwnd` and a mode. Remember `session`. A minimized window is refused except in `composite`; ask the user to restore it.
3. `stop_recording` with `session`. It returns `output`, which has another name than you asked for when that was taken (`warning` says so), and `compressed_output` or `sheet_output` when asked for.
4. `analyze_recording` with `file` and `frame_at`.

| Wanted in the picture | Parameters |
|---|---|
| one window | `mode: window` |
| the window with menus, dropdowns, tooltips | `mode: foreground`, `margin: 150` to `250` so that menus sticking out are not cut |
| all windows of the app | `mode: composite` |
| a part of the window | `crop: "x,y,width,height"` |
| two apps together | `mode: composite`, `also_pids: [PID]` |

- For a file that has to be small: `compressed: true` with `compressed_max_mb`, or `compress_recording` later. The original stays.
- To see movement in one image: `make_contact_sheet` with a time range, for example `from_seconds: 2, to_seconds: 3, every: 5`. It is quicker than many single frames.
- For a still picture: `screenshot_window`.

## Check the result

- Frames: `dropped_frames` in the status is 0 or small. Otherwise the picture stutters: lower `fps` or the canvas, and say so.
- Picture: the frame shows the right window, not black or an old state. For a menu, take the frame from a time when it was open.
- Sound: `audio.peak_db` above -60 means that there is sound; about -90 is silence. `audio_error` in the status says why it is missing.
- `warning` in the answer of `analyze_recording`: the sound ends before the picture. The file is valid and the frame was still taken; say so when sound was expected until the end.
- `compressed_error` and `sheet_error` concern only the extra files; the recording itself is complete.

## When the program is missing or outdated

The programs are looked for in this order: `APP_RECORDER_EXE`, `${CLAUDE_PLUGIN_ROOT}/bin`, `${CLAUDE_PLUGIN_DATA}/bin`. The error names the exact command. **Ask the user first**, then run it; it downloads the release from GitHub and checks its SHA-256:

```
powershell -ExecutionPolicy Bypass -File "${CLAUDE_PLUGIN_ROOT}/scripts/setup.ps1" -Dest "${CLAUDE_PLUGIN_DATA}/bin"
```

"AppRecorder is outdated" appears after an update of the plugin. Only `stop_recording` and `recording_status` work then. Stop the recordings you started, ask the user to stop theirs and to close the AppRecorder window, then run the same command.

Without the MCP tools, call `AppRecorder.exe` directly: `list`, `start`, `status`, `stop --session ID`, `analyze FILE`. Every command prints one line of JSON.

## References

- [references/options.md](references/options.md): all options of the command line and their MCP names, contact sheet texts, settings. Read it for anything beyond the table above.
- [references/troubleshooting.md](references/troubleshooting.md): limits, and what to do about missing sound, menus or files. Read it when a result looks wrong.
