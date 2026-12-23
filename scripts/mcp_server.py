#!/usr/bin/env python3
"""An MCP server for the running game: the command channel (KF_SHELL) as typed tools.

An MCP host starts it and talks JSON-RPC to it over stdin and stdout, one message a line. It passes
each tool call to the game as one command and hands back the game's reply. Start the game first:
    KF_SHELL=1 scripts/run-linux.sh --disc "<image>.cue"
KF2_MCP_ENDPOINT is HOST:PORT when the game listens somewhere other than 127.0.0.1:27900.

The tools are main's (mcp/Program.cs). Needs only Python's standard library.
"""
import json
import os
import socket
import sys
import time

DEFAULT_ENDPOINT = "127.0.0.1:27900"
DEFAULT_PROTOCOL = "2024-11-05"
CONNECT_TIMEOUT_S = 5
LOAD_TIMEOUT_S = 5  # an area load, between two updates of the game
REPLY_TIMEOUT_S = 10  # the game answers within 5 s, if only to say it is not polling
BUTTONS = ["Select", "Start", "Cross", "Circle", "Square", "Triangle",
           "L1", "R1", "L2", "R2", "Up", "Down", "Left", "Right"]

INVALID_REQUEST, METHOD_NOT_FOUND, INVALID_PARAMS, PARSE_ERROR = -32600, -32601, -32602, -32700


class RequestError(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


class Unreachable(Exception):
    pass


def integer(low, high, description):
    return {"type": "integer", "minimum": low, "maximum": high, "description": description}


# name: (description, properties, required, the command for its checked arguments)
TOOLS = {
    "kf2_state": (
        "Snapshot of the running game: inArea, clockMs, region, hp, maxHp, mp, maxMp, pos, yaw, pitch. "
        "inArea false means the title, a movie or a menu before an area is loaded.",
        {}, [], lambda a: "state"),
    "kf2_nearby": (
        "What is within radius units of the player on the floor plan (default 8192, four tiles), the nearest first, "
        "16 of each at most: objects (doors, chests, items), entities (creatures and people), effects and sprites.",
        {"radius": integer(1, 65536, "How far from the player to look.")}, [],
        lambda a: f"nearby {a.get('radius', 8192)}"),
    "kf2_load_save": (
        "Loads save slot 1..3 from the memory card as the menu's load does; needs a loaded area.",
        {"slot": integer(1, 3, "The save slot to load.")}, ["slot"], lambda a: f"load {a['slot']}"),
    "kf2_warp": (
        "Loads area 0..7 as the menu's load does; needs a loaded area. It lands a moment later: read kf2_state.",
        {"area": integer(0, 7, "The area to load.")}, ["area"], lambda a: f"warp {a['area']}"),
    "kf2_press_button": (
        "Presses a pad button for holdMs (default 150), in areas and menus alike. One press at a time: the "
        "next replaces it.",
        {"button": {"type": "string", "enum": BUTTONS, "description": "The button to press."},
         "holdMs": integer(1, 5000, "How long to hold it, in milliseconds.")}, ["button"],
        lambda a: f"press {a['button'].lower()} {a.get('holdMs', 150)}"),
    "kf2_kill": (
        "Kills the player as a hit taking the last HP does; read the result with kf2_state.",
        {}, [], lambda a: "kill"),
}


def tool_list():
    return [{"name": name, "description": description,
             "inputSchema": {"type": "object", "properties": properties, "required": required,
                             "additionalProperties": False}}
            for name, (description, properties, required, _) in TOOLS.items()]


def checked_arguments(name, arguments):
    """The arguments, or RequestError: they end up in a command line, so nothing unknown passes."""
    _, properties, required, _ = TOOLS[name]
    if not isinstance(arguments, dict):
        raise RequestError(INVALID_PARAMS, "Invalid params: arguments must be an object")
    for key in required:
        if key not in arguments:
            raise RequestError(INVALID_PARAMS, f"Invalid params: missing required argument '{key}'")
    for key, value in arguments.items():
        rule = properties.get(key)
        if rule is None:
            raise RequestError(INVALID_PARAMS, f"Invalid params: {name} has no argument '{key}'")
        if rule["type"] == "integer":
            if type(value) is not int or not rule["minimum"] <= value <= rule["maximum"]:
                raise RequestError(INVALID_PARAMS, f"Invalid params: '{key}' must be an integer, "
                                                   f"{rule['minimum']}..{rule['maximum']}")
        elif value not in rule["enum"]:
            raise RequestError(INVALID_PARAMS, f"Invalid params: '{key}' must be one of {', '.join(rule['enum'])}")
    return arguments


class Game:
    """The command channel. Connects when first asked, and again after the game has gone."""

    def __init__(self, endpoint):
        host, separator, port = endpoint.rpartition(":")
        if not separator or not host or not port.isdigit() or not 0 < int(port) < 65536:
            raise ValueError(f"KF2_MCP_ENDPOINT must be HOST:PORT, not {endpoint!r}")
        self.endpoint = endpoint
        self._address = (host, int(port))
        self._socket = None
        self._replies = None

    def _connect(self):
        try:
            self._socket = socket.create_connection(self._address, timeout=CONNECT_TIMEOUT_S)
        except OSError as error:
            raise Unreachable(f"cannot reach the game on {self.endpoint} ({error}): start it with KF_SHELL=1") from None
        self._socket.settimeout(REPLY_TIMEOUT_S)
        self._replies = self._socket.makefile("r", encoding="utf-8", newline="\n")

    def _close(self):
        if self._socket:
            self._replies.close()
            self._socket.close()
        self._socket = self._replies = None

    def _connection_is_dead(self):
        """A game that quit since the last command leaves an end-of-file waiting."""
        self._socket.setblocking(False)
        try:
            return self._socket.recv(1, socket.MSG_PEEK) == b""
        except BlockingIOError:
            return False
        except OSError:
            return True
        finally:
            self._socket.settimeout(REPLY_TIMEOUT_S)

    def call(self, command):
        """The game's one-line reply. A command is sent once: a repeated press or kill is not the same."""
        if self._socket and self._connection_is_dead():
            self._close()
        if not self._socket:
            self._connect()
        try:
            self._socket.sendall(command.encode() + b"\n")
            reply = self._replies.readline()
        except (OSError, UnicodeDecodeError) as error:
            self._close()
            raise Unreachable(f"no reply from the game on {self.endpoint} ({error}); the command may have run") from None
        if not reply:
            self._close()
            raise Unreachable(f"the game on {self.endpoint} closed the channel; the command may have run")
        return reply.strip()


def text_result(text, is_error):
    return {"content": [{"type": "text", "text": text}], "isError": is_error}


def fields(reply):
    try:
        answer = json.loads(reply)
    except ValueError:
        return {}
    return answer if isinstance(answer, dict) else {}


def settled(reply, game):
    """The reply, or for a load only asked for, how it went: "load" alone says."""
    until = time.monotonic() + LOAD_TIMEOUT_S
    while fields(reply).get("pending") and time.monotonic() < until:
        time.sleep(0.05)
        reply = game.call("load")
    return reply


def call_tool(params, game):
    name = params.get("name")
    if not isinstance(name, str) or name not in TOOLS:
        raise RequestError(INVALID_PARAMS, f"Unknown tool: {name}")
    arguments = checked_arguments(name, params.get("arguments") or {})
    try:
        reply = settled(game.call(TOOLS[name][3](arguments)), game)
    except Unreachable as error:
        return text_result(str(error), True)
    answer_fields = fields(reply)
    return text_result(reply, answer_fields.get("ok") is False or "pending" in answer_fields)


def initialize(params):
    version = params.get("protocolVersion")
    return {
        "protocolVersion": version if isinstance(version, str) and version else DEFAULT_PROTOCOL,
        "capabilities": {"tools": {}},
        "serverInfo": {"name": "kf2-mcp", "version": "1.0.0"},
        "instructions": "Controls the running King's Field port through its command channel. Start the game first with "
                        "KF_SHELL=1; until then every tool returns a connection error.",
    }


def answer(request, game):
    if not isinstance(request, dict) or not isinstance(request.get("method"), str):
        raise RequestError(INVALID_REQUEST, "Invalid Request")
    params = request.get("params")
    params = params if isinstance(params, dict) else {}
    match request["method"]:
        case "initialize":
            return initialize(params)
        case "ping":
            return {}
        case "tools/list":
            return {"tools": tool_list()}
        case "tools/call":
            return call_tool(params, game)
    raise RequestError(METHOD_NOT_FOUND, f"Method not found: {request['method']}")


def response_to(line, game):
    """The message to send back, or None for a notification."""
    try:
        request = json.loads(line)
    except ValueError:
        return {"jsonrpc": "2.0", "id": None, "error": {"code": PARSE_ERROR, "message": "Parse error"}}
    if isinstance(request, dict) and "method" in request and "id" not in request:
        return None
    response = {"jsonrpc": "2.0", "id": request.get("id") if isinstance(request, dict) else None}
    try:
        response["result"] = answer(request, game)
    except RequestError as error:
        response["error"] = {"code": error.code, "message": str(error)}
    return response


def main():
    try:
        game = Game(os.environ.get("KF2_MCP_ENDPOINT") or DEFAULT_ENDPOINT)
    except ValueError as error:
        print(f"[kf2-mcp] {error}", file=sys.stderr)
        return 2
    for line in sys.stdin:
        if not line.strip():
            continue
        response = response_to(line, game)
        if response is not None:
            print(json.dumps(response), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
