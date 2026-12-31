# Options

`AppRecorder help COMMAND` prints the complete list. MCP parameters use the same names with `_` instead of `-`; other names are in the second column.

## Target (`start`, `record`, `screenshot`)

`--hwnd` is exact and overrides the others. `--pid`, `--process` (with or without .exe) and `--title` (part of the title) must all match; the topmost matching window is taken.

## Picture (`start`, `record`, `screenshot`)

| Option | MCP | Meaning |
|---|---|---|
| `--mode window\|foreground\|composite` | | which windows; default `window` |
| `--canvas auto\|WxH` | | picture size; at most 4096 pixels per side and no more area than 4096x2304, so 3072x3072 works and 3840x3840 does not. `auto` is at most 3840x2160 (`--max-width`, `--max-height`). The width is rounded up to a multiple of 16, the height to an even number; when that changes the size, the status has `requested_canvas` next to the real `width` and `height` |
| `--layout fixed\|fit` | | 1:1 by screen position, or scaled to the canvas |
| `--margin PIXELS` | | room around an automatic canvas in the fixed layout |
| `--background COLOR` | | `#RRGGBB`, `r,g,b` or a name; default black |
| `--follow-front` | | foreground mode: switch to the app's frontmost main window |
| `--client` | `client_only` | only the client area; no effect for apps that draw their own title bar |
| `--crop X,Y,W,H` | | part of the main window |
| `--cursor` | | include the mouse cursor |
| `--also-pid ID[,ID]` | `also_pids` | more apps. Only the chosen window ends the recording |

In every mode the recording ends when the chosen window is closed, or hidden for two seconds as by apps that stay in the notification area.

## Recording (`start`, `record`)

| Option | MCP | Meaning |
|---|---|---|
| `--out FILE`, `--out-dir FOLDER` | `output` | where to write. Until it is complete the file has another name, `partial_file` in the status; an older file of the same name stays until then. When the name was taken during the recording, for example by a second session, the file becomes `<name>-2.mp4`: read `output` |
| `--fps N` | | default 30, at most 120. Encoders take fewer at the largest sizes: about 64 at 3840x2160, 56 at 4096x2304 |
| `--max-seconds N` | | 0 = no limit; default 0, over MCP 600 |
| `--bitrate MBPS` | `bitrate_mbps` | default from size and frame rate |
| `--no-audio` | `audio: false` | no sound |
| `--audio-pid ID` | | sound of another process and its children |
| `--compressed`, `--compressed-max-mb`, `--compressed-height` | | also write `<name>.small.mp4`; default 25 MB, 1080 pixels high. When that name is taken, `<name>.small-2.mp4`: read `compressed_output` |
| `--sheet [TEXT]` | | also write `<name>.sheet.png`, or `<name>.sheet-2.png` when that is taken: read `sheet_output` |
| `--sheet-from`, `--sheet-to`, `--sheet-every`, `--sheet-step`, `--sheet-columns` | `sheet_step_seconds` | one more sheet from single values |
| `--no-settings` | | ignore the shared settings |

Switches can be turned off with `--no-NAME`.

## Contact sheets

Text form: `FROM-TO[:every=N|:step=S|:count=N][:cols=C][:rows=R|auto][:width=W][:gap=G][:bg=COLOR][:max-frames=N][:nolabels]`

- `2-3:every=5:cols=5` - every 5th frame from 2 to 3 seconds, 5 per row
- `all:count=20` - 20 frames spread over the whole video (the default)
- `0-2:step=0.5;8-10:step=0.5` - two sheets, `<name>.sheet1.png` and `<name>.sheet2.png`

Both ends of the range are included. At most 400 frames; choose fewer, or set `rows`, which leaves out what does not fit. The result lists `timestamps`, the time of each frame.

## Shared settings

`AppRecorder settings` or `recorder_settings`: `mode`, `canvas`, `layout`, `margin`, `background`, `follow_front`, `cursor`, `audio`, `fps`, `max_seconds`, `out_dir`, `compressed`, `compressed_max_mb`, `compressed_height`, `sheet`, `sheet_spec`. They are the defaults of the options with the same names. The value `default` (over MCP an empty text) removes one.
