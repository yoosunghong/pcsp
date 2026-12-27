"""Offline MCP protocol and command routing tests. Never starts UE."""
import json
from pathlib import Path
import subprocess
import sys
import unittest

from canal_build_mcp import Pipeline, command, respond, ROOT


class BuildServerTests(unittest.TestCase):
    def test_stdio(self):
        methods = ["initialize", "notifications/initialized", "tools/list", "tools/call", "ping"]
        requests = []
        for i, method in enumerate(methods):
            request = dict(jsonrpc="2.0", method=method)
            if i != 1:
                request["id"] = i
            if i == 3:
                request["params"] = dict(name="ue_build_pipeline", arguments=dict(operation="status"))
            requests.append(json.dumps(request))
        process = subprocess.run([sys.executable, str(Path(__file__).with_name("canal_build_mcp.py"))],
            input="\n".join(requests)+"\n", text=True, capture_output=True, check=True)
        messages = [json.loads(line) for line in process.stdout.splitlines()]
        self.assertEqual([m["id"] for m in messages], [0,2,3,4])
        self.assertEqual(messages[1]["result"]["tools"][0]["name"], "ue_build_pipeline")
        schema = messages[1]["result"]["tools"][0]["inputSchema"]
        self.assertIn("bake_weather", schema["properties"]["operation"]["enum"])
        self.assertEqual(json.loads(messages[2]["result"]["content"][0]["text"]), {"state":"idle"})

    def test_allowlist(self):
        job = Pipeline()
        with self.assertRaises(ValueError):
            job.call("unknown")
        with self.assertRaises(ValueError):
            respond(job, {"method":"tools/call", "params":{"name":"ue_build_pipeline",
                    "arguments":{"operation":"build_editor","script":"other.py"}}})
        self.assertIsNone(job.process)

    def test_worktree(self):
        self.assertIn("-Project="+str(ROOT/"cnzoi.uproject"),command("build_editor"))
        for op in ("bake_cast","bake_weather","bake_audio","verify_cast"):
            self.assertEqual(command(op)[1],str(ROOT/"cnzoi.uproject"))
            self.assertTrue(Path(command(op)[-1].removeprefix("-script=")).is_file())


if __name__ == "__main__":
    unittest.main()
