"""Talks to the MCP server without a desktop. Usage: python tests/mcp_test.py [BIN_FOLDER]"""
import json
import shutil
import subprocess
import sys

from harness import ROOT, Tests

t = Tests("mcp")


class Server:
    def __init__(self, program=ROOT / "mcp" / "server.py", **environment):
        self.process = subprocess.Popen([sys.executable, str(program)], env=t.env | environment, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.last_id = 0

    def raw(self, line):
        self.process.stdin.write(line.encode("utf-8") + b"\n")
        self.process.stdin.flush()
        return json.loads(self.process.stdout.readline())

    def ask(self, method, **params):
        self.last_id += 1
        return self.raw(json.dumps({"jsonrpc": "2.0", "id": self.last_id, "method": method, "params": params}))

    def call(self, tool, **arguments):
        result = self.ask("tools/call", name=tool, arguments=arguments)["result"]
        reply = json.loads(result["content"][0]["text"])
        assert result["isError"] == (not reply["ok"])
        return reply

    def close(self):
        self.process.stdin.close()
        self.process.stdout.close()
        self.process.wait(10)


server = Server()
hello = server.ask("initialize", protocolVersion="2025-03-26")["result"]
t.check("initialize", hello["protocolVersion"] == "2025-03-26" and hello["serverInfo"]["version"] == (ROOT / "VERSION").read_text().strip(), hello)
t.check("unknown protocol version", server.ask("initialize", protocolVersion="1999-01-01")["result"]["protocolVersion"] == "2025-06-18")
t.check("a notification gets no reply", server.raw('{"jsonrpc":"2.0","method":"notifications/initialized"}\n{"jsonrpc":"2.0","id":"p","method":"ping"}') == {"jsonrpc": "2.0", "id": "p", "result": {}})
t.check("damaged JSON", server.raw("{oops")["error"]["code"] == -32700)
t.check("deeply nested JSON", server.raw("[" * 100000)["error"]["code"] == -32700)
t.check("invalid request", server.raw("[]")["error"]["code"] == -32600)
t.check("unknown method", server.ask("nope")["error"]["code"] == -32601)
tools = {tool["name"]: tool for tool in server.ask("tools/list")["result"]["tools"]}
t.check("ten tools", sorted(tools) == ["analyze_recording", "compress_recording", "list_windows", "make_contact_sheet", "open_gui", "recorder_settings", "recording_status",
                                       "screenshot_window", "start_recording", "stop_recording"], sorted(tools))
t.check("stop_recording warns about all sessions", "ALL active recordings" in tools["stop_recording"]["description"])
t.check("unknown tool", "unknown tool" in server.call("nope")["error"])
t.check("unknown parameter", "unknown parameter" in server.call("list_windows", filtre="x")["error"])
t.check("missing parameter", "file is required" in server.call("analyze_recording")["error"])
t.check("wrong type", "must be of type" in server.call("start_recording", title="x", fps=True)["error"])
t.check("a whole number may be written as 30.0", "must be" not in server.call("start_recording", title="no window 7f3a", fps=30.0, also_pids=[4.0])["error"])
t.check("a fraction is not a whole number", "fps must be" in server.call("start_recording", title="x", fps=30.5)["error"] and "also_pids" in server.call("start_recording", title="x", also_pids=["4"])["error"])
t.check("a NUL in a path", "NUL" in server.call("analyze_recording", file="a\0b.mp4")["error"])
t.check("a lone surrogate", all(not r["ok"] for r in (server.call("\ud800"), server.call("list_windows", **{"\ud800": 1}), server.call("analyze_recording", file="\ud800.mp4"))))
t.check("a tool name that is a list", "unknown tool" in server.call(["list_windows"])["error"])
t.check("a value that looks like an option stays a value", "--settings" not in server.call("start_recording", title="--no-audio 7f3a")["error"])
t.check("settings", server.call("recorder_settings", fps="24", cursor="true")["settings"] == {"cursor": "true", "fps": "24"})
t.check("an empty text removes a setting", server.call("recorder_settings", cursor="")["settings"] == {"fps": "24"})
t.check("status", server.call("recording_status", active_only=True) == {"ok": True, "sessions": []})
t.check("nothing to stop", server.call("stop_recording")["error"] == "no active recording")
# Every parameter must be an option that the program knows: the first problem it reports has to be the missing window or file.
SAMPLES = {"string": "1", "integer": 100, "number": 1, "boolean": False, "array": [4]}
VALUES = {"mode": "window", "layout": "fit", "canvas": "auto", "background": "red", "crop": "0,0,9,9", "sheet": "all:count=2", "spec": "all:count=2", "output": "x.mp4", "session": "0"}
for name in ("start_recording", "screenshot_window", "compress_recording", "make_contact_sheet", "analyze_recording", "recording_status"):
    properties = tools[name]["inputSchema"]["properties"]
    arguments = {key: VALUES.get(key, SAMPLES[p["type"] if isinstance(p["type"], str) else p["type"][0]]) for key, p in properties.items() if key != "hwnd"}
    if name in ("screenshot_window", "make_contact_sheet"):
        t.check(f"{name}: a picture does not replace a video", "ends with .png" in server.call(name, **arguments)["error"])
        arguments["output"] = "x.png"
    error = server.call(name, **arguments)["error"]
    t.check(f"{name}: all parameters are accepted", "option" not in error and "expected" not in error, error)
server.close()

# Programs that an update of the plugin left behind.
data = t.home / "plugin data" / "bin"
data.mkdir(parents=True)
shutil.copy(t.exe, data / "AppRecorder.exe")
server_file = t.home / "plugin" / "mcp"
shutil.copytree(ROOT / "mcp", server_file, ignore=shutil.ignore_patterns("__pycache__"))
(t.home / "plugin" / "VERSION").write_text("99.0.0")
del t.env["APP_RECORDER_EXE"]
server = Server(server_file / "server.py", CLAUDE_PLUGIN_DATA=str(data.parent))
error = server.call("list_windows")["error"]
t.check("an outdated program names the whole setup command", "outdated" in error and f'-Dest "{data}"' in error and str(t.home / "plugin" / "scripts" / "setup.ps1") in error, error)
t.check("a running recording can still be stopped", server.call("recording_status")["ok"] and server.call("stop_recording")["error"] == "no active recording")
server.close()

server = Server(APP_RECORDER_EXE=str(t.home / "missing.exe"))
t.check("a missing program names the setup script", "setup.ps1" in server.call("list_windows")["error"])
server.close()
t.finish()
