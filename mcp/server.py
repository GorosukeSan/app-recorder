"""MCP server for AppRecorder: JSON-RPC 2.0 over stdio, standard library only. Every tool runs AppRecorder.exe."""
import base64
import functools
import json
import os
import pathlib
import subprocess
import sys
import tempfile

from tools import TOOLS

ROOT = pathlib.Path(__file__).resolve().parent.parent
VERSION = (ROOT / "VERSION").read_text("utf-8").strip()
PROTOCOLS = ("2025-06-18", "2025-03-26", "2024-11-05")
INSTRUCTIONS = ("Records or takes screenshots of the windows of one application, with only that application's sound. list_windows, then start_recording, then stop_recording "
                "with the session id. A recording goes on between tool calls until it is stopped.")
TYPES = {"string": str, "integer": int, "number": (int, float), "boolean": bool, "array": list}


class ToolError(Exception):
    """A problem that the client can fix."""


def setup_command():
    data = os.environ.get("CLAUDE_PLUGIN_DATA")
    target = pathlib.Path(data) / "bin" if data else ROOT / "bin"
    return f'powershell -ExecutionPolicy Bypass -File "{ROOT / "scripts" / "setup.ps1"}" -Dest "{target}"'


@functools.lru_cache
def read_version(program, _changed):
    done = subprocess.run([program, "version"], stdin=subprocess.DEVNULL, capture_output=True, timeout=30, creationflags=subprocess.CREATE_NO_WINDOW)
    try:
        return json.loads(done.stdout)["version"]
    except (ValueError, KeyError, TypeError):
        return "unknown"


def find_program(name, any_version=False):
    """The folder is chosen by the version of AppRecorder.exe in it: an update of the plugin does not update the programs."""
    override = os.environ.get("APP_RECORDER_EXE")
    if override:
        folders = [pathlib.Path(override).parent]
    else:
        folders = [ROOT / "bin"]
        if os.environ.get("CLAUDE_PLUGIN_DATA"):
            folders.append(pathlib.Path(os.environ["CLAUDE_PLUGIN_DATA"]) / "bin")
    outdated = []
    for folder in folders:
        engine = folder / "AppRecorder.exe"
        if not engine.is_file() or not (folder / name).is_file():
            continue
        if override or any_version:
            return str(folder / name)
        version = read_version(str(engine), engine.stat().st_mtime_ns)
        if version == VERSION:
            return str(folder / name)
        outdated.append(f"{engine} has version {version}, but this plugin needs {VERSION}")
    if outdated:
        raise ToolError(f"AppRecorder is outdated: {'; '.join(outdated)}. stop_recording and recording_status still work; stop running recordings first. "
                        f"Then ask the user whether to run this command, which downloads the matching release from GitHub: {setup_command()}")
    raise ToolError(f"{name} was not found in {' or '.join(map(str, folders))}. Ask the user whether to run this command, which downloads it from the project's "
                    f"GitHub release: {setup_command()} . Building it with {ROOT / 'build.bat'} works too.")


def convert(value, kind):
    """The value in the form of a JSON schema type, or None when it does not fit."""
    if isinstance(value, bool):  # an int in Python, but not in JSON
        return value if kind == "boolean" else None
    if kind == "integer" and isinstance(value, float) and value.is_integer():
        return int(value)  # JSON knows only numbers, and some clients write 30 as 30.0
    return value if isinstance(value, TYPES[kind]) else None


def check_arguments(tool, arguments):
    if not isinstance(arguments, dict):
        raise ToolError("arguments must be an object")
    checked = {}
    for name, value in arguments.items():
        if name not in tool.params:
            raise ToolError(f"unknown parameter {name}")
        if value is None:
            continue
        schema = tool.params[name].schema
        kinds = schema["type"] if isinstance(schema["type"], list) else [schema["type"]]
        fitting = [v for v in (convert(value, kind) for kind in kinds) if v is not None]
        if not fitting:
            raise ToolError(f"{name} must be of type {' or '.join(kinds)}")
        checked[name] = fitting[0]
        if isinstance(value, list):
            checked[name] = [convert(item, schema["items"]["type"]) for item in value]
            if None in checked[name]:
                raise ToolError(f"{name} must be a list of type {schema['items']['type']}")
        if "\0" in str(checked[name]):
            raise ToolError(f"{name} must not contain a NUL character")
    for name, param in tool.params.items():
        if param.required and not checked.get(name):
            raise ToolError(f"{name} is required")
    return checked


def build_options(tool, arguments):
    options = []
    for name, value in (tool.defaults | arguments).items():
        option = tool.params[name].option
        if not option:
            continue
        if isinstance(value, bool):
            value = str(value).lower()
        elif isinstance(value, list):
            value = ",".join(map(str, value))
        elif value == "":
            if tool.command != "settings":
                continue
            value = "default"
        elif option == "sheet":
            value = {"on": "true", "off": "false"}.get(value, value)
        options.append(f"--{option}={value}")  # one word, so that a value cannot be taken for an option
    return options


def run_program(tool, options):
    command, timeout = tool.command, tool.timeout
    try:
        done = subprocess.run([find_program("AppRecorder.exe", tool.any_version), command, *options], stdin=subprocess.DEVNULL, capture_output=True, timeout=timeout, creationflags=subprocess.CREATE_NO_WINDOW)
    except subprocess.TimeoutExpired:
        raise ToolError(f"AppRecorder.exe {command} did not finish within {timeout} seconds") from None
    output = done.stdout.decode("utf-8", "replace").strip()
    try:
        return json.loads(output.splitlines()[-1])
    except (IndexError, ValueError):
        raise ToolError(f"AppRecorder.exe ended with code {done.returncode}: {(output or done.stderr.decode('utf-8', 'replace'))[-1000:]}") from None


def open_gui(options):
    subprocess.Popen([find_program("AppRecorderGui.exe"), *options], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                     creationflags=subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP)
    return {"ok": True}


def call_tool(name, arguments):
    """Returns the result of the program and a PNG or None."""
    tool = TOOLS.get(name) if isinstance(name, str) else None
    if not tool:
        raise ToolError(f"unknown tool {name}")
    arguments = check_arguments(tool, arguments)
    options = build_options(tool, arguments)
    if not tool.command:
        return open_gui(options), None
    wants_frame = arguments.get("frame_at") is not None
    wants_preview = tool.preview and arguments.get("return_image") is not False
    if not wants_frame and not wants_preview:
        return run_program(tool, options), None
    with tempfile.TemporaryDirectory(prefix="apprecorder_") as folder:
        picture = pathlib.Path(folder) / "picture.png"
        result = run_program(tool, [*options, f"--{tool.preview or 'frame-png'}={picture}"])
        # The file is gone after this call, so its path would only mislead.
        result.pop("preview", None)
        if isinstance(result.get("frame"), dict):
            result["frame"].pop("png", None)
        return result, picture.read_bytes() if picture.is_file() else None


def reply_to_call(params):
    try:
        result, picture = call_tool(params.get("name"), params.get("arguments") or {})
    except (ToolError, OSError, subprocess.SubprocessError) as error:
        result, picture = {"ok": False, "error": str(error)}, None
    content = [{"type": "text", "text": json.dumps(result)}]
    if picture:
        content.append({"type": "image", "data": base64.b64encode(picture).decode("ascii"), "mimeType": "image/png"})
    return {"content": content, "isError": not result.get("ok", False)}


def initialize(params):
    asked = params.get("protocolVersion")
    return {"protocolVersion": asked if asked in PROTOCOLS else PROTOCOLS[0], "capabilities": {"tools": {}},
            "serverInfo": {"name": "app-recorder", "version": VERSION}, "instructions": INSTRUCTIONS}


def list_tools(_):
    return {"tools": [{"name": name, "description": tool.description, "inputSchema": tool.input_schema()} for name, tool in TOOLS.items()]}


METHODS = {"initialize": initialize, "ping": lambda _: {}, "tools/list": list_tools, "tools/call": reply_to_call}


def failure(message_id, code, text):
    return {"jsonrpc": "2.0", "id": message_id, "error": {"code": code, "message": text}}


def handle(message):
    """Returns the reply, or None for a notification."""
    if not isinstance(message, dict) or not isinstance(message.get("method"), str):
        return failure(None, -32600, "invalid request")
    if "id" not in message:
        return None
    method = METHODS.get(message["method"])
    if not method:
        return failure(message["id"], -32601, f"method not found: {message['method']}")
    params = message.get("params") or {}
    if not isinstance(params, dict):
        return failure(message["id"], -32602, "params must be an object")
    return {"jsonrpc": "2.0", "id": message["id"], "result": method(params)}


def reply_to(line):
    try:
        message = json.loads(line)
    except (ValueError, RecursionError):
        return failure(None, -32700, "parse error")
    try:
        return handle(message)
    except Exception as error:  # one bad message must not end the server and with it every later call
        return failure(message.get("id"), -32603, f"internal error: {type(error).__name__}: {error}")


def main():
    for line in sys.stdin.buffer:
        reply = reply_to(line) if line.strip() else None
        if reply:
            # ASCII only: text from a client may hold characters that UTF-8 cannot encode.
            sys.stdout.buffer.write(json.dumps(reply).encode("ascii") + b"\n")
            sys.stdout.buffer.flush()


if __name__ == "__main__":
    main()
