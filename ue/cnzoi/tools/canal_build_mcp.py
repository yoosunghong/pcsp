"""Standalone stdio MCP server for the cnzoi worktree. No editor or pip dependencies."""
import json
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
ENGINE = Path(os.environ.get("CNZOI_UE_ROOT", "E:/UE/UE_5.9")) / "Engine"
PROJECT = str(ROOT / "cnzoi.uproject")
OPERATIONS = ["build_editor", "bake_cast", "bake_weather", "bake_audio", "verify_cast", "status"]
TOOL = dict(name="ue_build_pipeline", description=(
    "Start a cnzoi Win64 Development editor build, regenerate Canal artwork or audio (overwrites "
    "generated assets), verify them in a new UE process, or poll status and log tail."),
    inputSchema=dict(type="object", properties={"operation": dict(type="string", enum=OPERATIONS)},
                     required=["operation"], additionalProperties=False))


def command(op):
    if op == "build_editor":
        return [str(ENGINE / "Build/BatchFiles/Build.bat"), "cnzoiEditor", "Win64",
                "Development", "-Project=" + PROJECT, "-WaitMutex", "-NoHotReloadFromIDE",
                "-NoUBA", "-ForceUnity", "-DisableAdaptiveUnity", "-MaxParallelActions=3"]
    script = {"bake_audio": "bake_canal_audio.py", "bake_cast": "bake_canal.py", "bake_weather": "bake_weather.py",
              "verify_cast": "verify_canal.py"}[op]
    return [str(ENGINE / "Binaries/Win64/UnrealEditor-Cmd.exe"), PROJECT, "-unattended",
            "-nop4", "-nullrhi", "-nosound", "-stdout", "-FullStdOutLogOutput",
            "-run=pythonscript", "-script=" + str(ROOT / "tools" / script)]


class Pipeline:
    process = None

    def call(self, operation):
        if operation not in OPERATIONS:
            raise ValueError("Unsupported operation")
        if operation != "status":
            if self.process is not None and self.process.poll() is None:
                raise ValueError("Job already running. Poll status before starting another.")
            self.log = ROOT / "Saved" / "Logs" / f"pipeline_{operation}.log"
            self.log.parent.mkdir(parents=True, exist_ok=True)
            with self.log.open("wb") as out:
                self.process = subprocess.Popen(command(operation), cwd=ROOT, stdin=subprocess.DEVNULL,
                    stdout=out, stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW)
            self.operation = operation
        if self.process is None:
            return dict(state="idle")
        rc = self.process.poll()
        with self.log.open("rb") as log:
            log.seek(max(0, self.log.stat().st_size - 4000))
            tail = log.read().decode("utf-8", "replace")
        if rc:
            # UE prints hundreds of shutdown lines after a failed Python import.
            with self.log.open(encoding="utf-8", errors="replace") as stream:
                errors = [line.strip() for line in stream if "Error:" in line or "error C" in line
                          or "error LNK" in line or "Fatal error" in line]
            if errors:
                tail = "\n".join(errors[:16])[:4000]
        return dict(operation=self.operation, pid=self.process.pid, log=str(self.log),
                    state="running" if rc is None else "failed" if rc else "succeeded",
                    exitCode=rc, tail=tail)


def respond(job, req):
    method = req.get("method")
    params = req.get("params", {})
    if method == "initialize":
        version = params.get("protocolVersion")
        return dict(protocolVersion=version if version in ("2024-11-05", "2025-03-26", "2025-06-18",
                    "2025-11-25") else "2025-11-25", capabilities={"tools": {}},
                    serverInfo={"name": "cnzoi-build", "version": "1.0.0"})
    if method == "ping":
        return {}
    if method == "tools/list":
        return {"tools": [TOOL]}
    if method == "tools/call":
        if params.get("name") != TOOL["name"] or set(params.get("arguments", {})) != {"operation"}:
            raise ValueError("Expected ue_build_pipeline and operation")
        try:
            state = job.call(**params["arguments"])
            return dict(content=[dict(type="text", text=json.dumps(state))], isError=state["state"] == "failed")
        except (OSError, ValueError) as error:
            return dict(content=[dict(type="text", text=str(error))], isError=True)
    raise LookupError("Method not found")


def serve():
    job = Pipeline()
    for line in sys.stdin:
        reply = {"jsonrpc": "2.0", "id": None}
        try:
            req = json.loads(line)
            if not isinstance(req, dict) or req.get("jsonrpc") != "2.0":
                raise ValueError("Invalid JSON-RPC request")
            if "id" not in req:
                continue
            reply["id"] = req["id"]
            reply["result"] = respond(job, req)
        except (LookupError, ValueError, TypeError, AttributeError) as error:
            code = -32700 if isinstance(error, json.JSONDecodeError) else -32601 if isinstance(error, LookupError) else -32602
            reply["error"] = dict(code=code, message=str(error))
        print(json.dumps(reply), flush=True)


def run_client(op):
    """Exercise the same stdio protocol from a shell or CI and propagate failure."""
    with subprocess.Popen([sys.executable, __file__], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True) as server:
        def rpc(i, method, **params):
            print(json.dumps(dict(jsonrpc="2.0", id=i, method=method, params=params)),
                  file=server.stdin, flush=True)
            return json.loads(server.stdout.readline())["result"]
        rpc(1, "initialize", protocolVersion="2025-06-18", capabilities={},
            clientInfo=dict(name="canal-cli", version="1"))
        print('{"jsonrpc":"2.0","method":"notifications/initialized"}', file=server.stdin, flush=True)
        name = rpc(2, "tools/list")["tools"][0]["name"]
        i = 3
        while True:
            result = rpc(i, "tools/call", name=name, arguments={"operation": op})
            message = result["content"][0]["text"]
            if result["isError"]:
                try:
                    print(json.loads(message)["tail"])
                except (ValueError, KeyError):
                    print(message)
                return 1
            status = json.loads(message)
            if i == 3:
                print(message, flush=True)
            if status["state"] != "running":
                print(status.get("tail", ""))
                return 0
            time.sleep(2)
            op, i = "status", i + 1


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    if len(sys.argv) == 2:
        sys.exit(run_client(sys.argv[1]))
    serve()
