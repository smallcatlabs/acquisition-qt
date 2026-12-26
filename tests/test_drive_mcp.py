#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of `acq_drive --mcp` (tests/acq_drive.cpp). ctest runs them as
`drive_mcp`:

    python3 -I tests/test_drive_mcp.py <acq_drive> [<acq_tests>]

The server is started as an agent's client starts it, in a process of its
own, and spoken to over its standard input and output as the Model Context
Protocol's revision 2026-07-28 says: a JSON-RPC message a line, each request
with the protocol version and the client's capabilities in its `_meta`. One
test opens it as a client of the revision before does, with `initialize`.

Every line the server writes is read as a message here, so a line on its
standard output that is not one fails the test that reads it.

With <acq_tests>, the transcript a session leaves is run as a scenario.
"""

import base64
import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

ACQ_DRIVE = None
ACQ_TESTS = None

MODERN = "2026-07-28"
META = {
    "io.modelcontextprotocol/protocolVersion": MODERN,
    "io.modelcontextprotocol/clientInfo": {"name": "test_drive_mcp", "version": "1"},
    "io.modelcontextprotocol/clientCapabilities": {},
}
TOOLS = [
    "acquisition_do",
    "acquisition_look",
    "acquisition_screenshot",
    "acquisition_words",
    "acquisition_reset",
]


class Server:
    """The server's process, and the requests made of it."""

    def __init__(self):
        self.process = subprocess.Popen(
            [ACQ_DRIVE, "--mcp"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            encoding="utf-8",
        )
        self.ids = 0

    def write(self, message):
        text = message if isinstance(message, str) else json.dumps(message)
        self.process.stdin.write(text + "\n")
        self.process.stdin.flush()

    def read(self):
        line = self.process.stdout.readline()
        if not line:
            raise AssertionError("the server ended instead of answering")
        return json.loads(line)

    def ask(self, method, params=None, meta=META):
        """A request, and the message that answers it."""
        self.ids += 1
        request = {"jsonrpc": "2.0", "id": self.ids, "method": method}
        if params is not None or meta is not None:
            request["params"] = dict(params or {})
            if meta is not None:
                request["params"]["_meta"] = meta
        self.write(request)
        answer = self.read()
        if answer.get("id") != self.ids or answer.get("jsonrpc") != "2.0":
            raise AssertionError(f"not the answer to request {self.ids}: {answer}")
        return answer

    def call(self, tool, meta=META, **arguments):
        """A tool call: its result, which must be a result."""
        answer = self.ask("tools/call", {"name": tool, "arguments": arguments}, meta)
        if "result" not in answer:
            raise AssertionError(f"{tool} was answered with an error: {answer}")
        return answer["result"]

    def close(self):
        """Ends the input, as a client does: the server leaves by itself."""
        self.process.stdin.close()
        rest = self.process.stdout.read()
        code = self.process.wait(timeout=60)
        self.process.stdout.close()
        return code, rest


def text_of(result):
    blocks = result["content"]
    if len(blocks) != 1 or blocks[0]["type"] != "text":
        raise AssertionError(f"not one text: {blocks}")
    return blocks[0]["text"]


class DriveMcp(unittest.TestCase):
    def setUp(self):
        self.server = Server()
        self.addCleanup(self.end)

    def end(self):
        if self.server.process.poll() is None:
            code, rest = self.server.close()
            self.assertEqual((code, rest), (0, ""))

    def test_an_agent_drives_the_application(self):
        server = self.server

        found = server.ask("server/discover")["result"]
        self.assertEqual(found["resultType"], "complete")
        self.assertIn(MODERN, found["supportedVersions"])
        self.assertEqual(found["capabilities"], {"tools": {}})
        self.assertGreaterEqual(found["ttlMs"], 0)
        self.assertEqual(found["cacheScope"], "public")
        self.assertEqual(
            found["_meta"]["io.modelcontextprotocol/serverInfo"]["name"], "acq_drive"
        )
        self.assertIn("sandbox", found["instructions"])

        listed = server.ask("tools/list")["result"]
        self.assertEqual(listed["resultType"], "complete")
        self.assertGreaterEqual(listed["ttlMs"], 0)
        self.assertEqual(listed["cacheScope"], "public")
        self.assertEqual([tool["name"] for tool in listed["tools"]], TOOLS)
        for tool in listed["tools"]:
            # Enough for an agent that has never seen the repository: what
            # the tool does, and for all but the list of words an example.
            self.assertGreater(len(tool["description"]), 200, tool["name"])
            schema = tool["inputSchema"]
            self.assertEqual(schema["type"], "object")
            self.assertEqual(
                sorted(schema.get("required", [])), sorted(schema.get("properties", {}))
            )
            if tool["name"] != "acquisition_words":
                self.assertIn("Example", tool["description"])
                self.assertIn("sandbox", schema["properties"])

        words = server.call("acquisition_words")
        self.assertFalse(words["isError"])
        self.assertIn("check <what> - ", text_of(words))
        self.assertIn("refresh <menu item> - ", text_of(words))
        self.assertIn("rows - ", text_of(words))

        done = server.call(
            "acquisition_do",
            sandbox="a",
            lines="empty store\nstart\nlogin\nrefresh Refresh all tabs",
        )
        self.assertEqual(done["resultType"], "complete")
        self.assertFalse(done["isError"])
        self.assertEqual(
            text_of(done), "empty store\nstart\nlogin\nrefresh Refresh all tabs"
        )

        # A tab arrives closed: the rows show the three tabs the refresh
        # fetched, and after `expand all` their items.
        rows = server.call("acquisition_look", sandbox="a", what="rows")
        self.assertFalse(rows["isError"])
        self.assertEqual(len(text_of(rows).split("\n")), 3)
        opened = server.call(
            "acquisition_do", sandbox="a", lines="expand all\ncheck row Viper Suit"
        )
        self.assertFalse(opened["isError"])
        self.assertEqual(
            text_of(opened),
            "expand all\ncheck row Viper Suit\n  | Viper Suit Loricated Ringmail",
        )
        rows = server.call("acquisition_look", sandbox="a", what="rows")
        self.assertIn("Viper Suit Loricated Ringmail", text_of(rows).split("\n")[1])

        picture = server.call("acquisition_screenshot", sandbox="a")
        self.assertFalse(picture["isError"])
        (block,) = picture["content"]
        self.assertEqual((block["type"], block["mimeType"]), ("image", "image/png"))
        png = base64.b64decode(block["data"], validate=True)
        self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
        self.assertGreater(len(png), 2000)

        # What cannot be done is said, as an error of the tool, and the
        # lines after it are done.
        wrong = server.call(
            "acquisition_do", sandbox="a", lines="select Vyper Suit\ncheck status"
        )
        self.assertTrue(wrong["isError"])
        self.assertTrue(
            text_of(wrong).startswith(
                "# not done: select Vyper Suit\n# ! the tree shows no such row\ncheck status\n  | "
            ),
            text_of(wrong),
        )
        unknown = server.call("acquisition_look", sandbox="a", what="the weather")
        self.assertTrue(unknown["isError"])
        self.assertIn("! ", text_of(unknown))

        # No line names a file of the machine the server runs on.
        with tempfile.TemporaryDirectory() as directory:
            file = pathlib.Path(directory, "window.png")
            written = server.call("acquisition_do", sandbox="a", lines=f"picture {file}")
            self.assertTrue(written["isError"])
            self.assertIn("acquisition_screenshot", text_of(written))
            self.assertFalse(file.exists())

        # An argument the tool does not have: nothing is done.
        extra = server.call("acquisition_reset", sandbox="a", really="yes")
        self.assertTrue(extra["isError"])
        self.assertIn("no argument `really`", text_of(extra))

        # The log is for reading: the transcript holds it as comments, since
        # it is not the same at every run.
        log = server.call("acquisition_look", sandbox="a", what="log")
        self.assertFalse(log["isError"])
        self.assertIn("RePoE: the game data is loaded", text_of(log).split("\n"))

        # A second sandbox beside the first is another application.
        other = server.call("acquisition_do", sandbox="b", lines="start\ncheck session")
        self.assertFalse(other["isError"])
        self.assertIn("  | (no session)", text_of(other))
        self.assertFalse(server.call("acquisition_reset", sandbox="b")["isError"])

        # The transcript is the session as a scenario file.
        transcript = text_of(server.call("acquisition_look", sandbox="a", what="transcript"))
        self.assertTrue(transcript.startswith("empty store\nstart\nlogin\n"), transcript)
        self.assertIn("check row Viper Suit\n  | Viper Suit Loricated Ringmail", transcript)
        self.assertIn("# not done: select Vyper Suit", transcript)
        self.assertIn("# check log\n#   | ", transcript)
        if ACQ_TESTS:
            with tempfile.TemporaryDirectory() as directory:
                file = pathlib.Path(directory, "session.scenario")
                file.write_text(transcript + "\n", encoding="utf-8")
                ran = subprocess.run(
                    [ACQ_TESTS, "scenario", str(file)],
                    stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT,
                    encoding="utf-8",
                    check=False,
                )
                self.assertEqual(ran.returncode, 0, ran.stdout)

        ended = server.call("acquisition_reset", sandbox="a")
        self.assertFalse(ended["isError"])
        gone = server.call("acquisition_look", sandbox="a", what="rows")
        self.assertTrue(gone["isError"])
        self.assertIn("no sandbox is named `a`", text_of(gone))
        fresh = server.call("acquisition_do", sandbox="a", lines="check session")
        self.assertTrue(fresh["isError"])
        self.assertIn("`start` comes first", text_of(fresh))

    def test_what_is_wrong_with_a_message_is_an_error_of_the_protocol(self):
        server = self.server

        def code(answer):
            self.assertNotIn("result", answer)
            return answer["error"]["code"]

        old = dict(META, **{"io.modelcontextprotocol/protocolVersion": "1900-01-01"})
        answer = server.ask("tools/list", meta=old)
        self.assertEqual(code(answer), -32022)
        self.assertEqual(answer["error"]["data"]["requested"], "1900-01-01")
        self.assertIn(MODERN, answer["error"]["data"]["supported"])

        # Without the version, and with no `initialize` before it.
        self.assertEqual(code(server.ask("tools/list", meta=None)), -32602)
        bare = {"io.modelcontextprotocol/protocolVersion": MODERN}
        self.assertEqual(code(server.ask("tools/list", meta=bare)), -32602)

        self.assertEqual(code(server.ask("resources/list")), -32601)
        self.assertEqual(code(server.ask("ping")), -32601)
        self.assertEqual(code(server.ask("tools/call", {"name": "acquisition_fly"})), -32602)
        self.assertEqual(code(server.ask("tools/call", {})), -32602)
        self.assertEqual(code(server.ask("tools/list", {"cursor": "x"})), -32602)

        server.write("this is not JSON")
        answer = server.read()
        self.assertEqual(answer["error"]["code"], -32700)
        self.assertNotIn("id", answer)
        server.write("[]")
        self.assertEqual(server.read()["error"]["code"], -32600)

        # What a tool is given wrongly is the tool's to say, for the model.
        nameless = server.call("acquisition_do", lines="start")
        self.assertTrue(nameless["isError"])
        self.assertIn("`sandbox` is needed", text_of(nameless))

        # A notification is not answered: the next answer is the next
        # request's.
        server.write({"jsonrpc": "2.0", "method": "notifications/cancelled",
                      "params": {"requestId": 1, "reason": "a test"}})
        self.assertIn("result", server.ask("tools/list"))

    def test_a_client_of_the_revision_before_opens_with_initialize(self):
        server = self.server
        opened = server.ask(
            "initialize",
            {
                "protocolVersion": "2025-11-25",
                "capabilities": {},
                "clientInfo": {"name": "test_drive_mcp", "version": "1"},
            },
            meta=None,
        )["result"]
        self.assertEqual(opened["protocolVersion"], "2025-11-25")
        self.assertEqual(opened["capabilities"], {"tools": {}})
        self.assertEqual(opened["serverInfo"]["name"], "acq_drive")
        server.write({"jsonrpc": "2.0", "method": "notifications/initialized"})

        self.assertEqual(server.ask("ping", meta=None)["result"], {})
        listed = server.ask("tools/list", meta=None)["result"]
        self.assertEqual([tool["name"] for tool in listed["tools"]], TOOLS)
        self.assertNotIn("resultType", listed)
        words = server.call("acquisition_words", meta=None)
        self.assertIn("check <what> - ", text_of(words))
        self.assertNotIn("resultType", words)

        # A request that says its revision is answered as that one says.
        self.assertEqual(server.ask("tools/list")["result"]["resultType"], "complete")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("usage: test_drive_mcp.py <acq_drive> [<acq_tests>]")
    ACQ_DRIVE = sys.argv[1]
    ACQ_TESTS = sys.argv[2] if len(sys.argv) > 2 else None
    unittest.main(argv=sys.argv[:1])
