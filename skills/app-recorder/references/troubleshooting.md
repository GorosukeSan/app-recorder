# Troubleshooting

| What you see | What to do |
|---|---|
| `no visible window matches the target` | Look at the real title and process with `list_windows`. Windows on another virtual desktop are not listed. |
| `audio: false` or `audio_error` | Read `audio_error`. When another process makes the sound, pass its id as `audio_pid`. |
| Silence, although the app plays sound | The sound may come from a process that is not a child of the window's process: find it with `list_windows` and use `audio_pid`. |
| `the window is minimized` | Ask the user to restore it, or use `composite` for the other windows of the app. |
| Sound of another app is in the recording | The app was started by the recorded one and counts as part of it. Record the window with `audio_pid` of the process that makes the wanted sound, or `audio: false`. |
| Menus are missing | The mode is `window`, perhaps from the shared settings. Use `foreground`. |
| Menus are cut off | Raise `margin`. |
| Picture stands still | The window was minimized. Ask the user to restore it. |
| Black picture | Protected video (DRM), or a game in exclusive full screen. Borderless windowed mode works. |
| `dropped_frames` is not small | The PC was too slow. Lower `fps`, use `canvas: auto` for a smaller window, or a smaller canvas. |
| `cannot replace FILE` | At the start, a player has the old file open, or it is write-protected. Close it or choose another name. |
| `compressed_fits: false` | The video is too long for the size target. Lower `compressed_height` or raise the target. |
| `sheet_error` | The range starts after the end of the video, or there are too many frames. Make the sheet again with `make_contact_sheet`. |
| State `dead` | The recorder ended without finishing. With `partial_file` in the status, that file does not play: record again. Without it the recording was already complete: check `output` with `analyze_recording`; only the smaller copy or the contact sheet is missing. |
| `warning` in the status | The wanted name was taken or in use when the recording ended, or an error made this recording unsafe to put in its place. Nothing was replaced; `output` is the real file. |
| `warning` from `analyze_recording` | The sound is shorter than the picture. The file plays; tell the user when sound was expected until the end. |
| `cannot decode the sound`, `the file is incomplete` | The file is damaged or was cut off. |
| `settings.json, --NAME: expected ...` | The shared settings hold a value that cannot be used. Tell the user, and offer to reset it with `recorder_settings`. |

## Limits

- Sound is separated by process, not by window or browser tab.
- The canvas is chosen at the start. In the fixed layout, what grows out of it is cut off.
- A menu appears one to three frames after it opened.
- Pictures are combined on the CPU. On a PC with 16 processor threads, a 1600x900 window that changes 30 times per second was scaled to 1920x1080, 2560x1440 and 3840x2160 at 30 and 60 frames per second for 4 seconds each without a dropped frame. A slower PC shows its limit in `dropped_frames`.
- The smaller copy is written after stopping, so `stop_recording` takes longer.
