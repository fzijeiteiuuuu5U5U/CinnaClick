"""Run in a dedicated Bedrock installation. Keep results and control files local."""
import sys
import time
import json
import subprocess
import threading
import os
from compare import render
from bridge import start_bridge
from pathlib import Path

root = Path(sys.argv[1]).resolve()
control = root / "bench-command.txt"
control.unlink(missing_ok=True)
log = root / "bench-console.log"
bridge = start_bridge(Path(os.environ["LOCALAPPDATA"]))
server = subprocess.Popen([str(root / "bedrock_server.exe")], cwd=root,
    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
    text=True, encoding="utf-8", errors="replace", creationflags=subprocess.CREATE_NO_WINDOW)

input_lock = threading.Lock()


def command(line):
    with input_lock:
        if server.poll() is None:
            server.stdin.write(line + "\n")
            server.stdin.flush()


def commands():
    while server.poll() is None:
        if control.exists():
            line = control.read_text(encoding="utf-8-sig").strip()
            control.unlink()
            if line in ("stop", "list", "scriptevent cc:smoke"):
                command(line)
        time.sleep(0.25)

threading.Thread(target=commands, daemon=True).start()
def refresh_report():
    try:
        render(root,Path(os.environ["LOCALAPPDATA"])/"CinnaClick"/"Combats")
    except (OSError,ValueError,KeyError,TypeError) as err:
        with (root/"bench-report-errors.log").open("a",encoding="utf-8") as errors:
            errors.write(str(err)+"\n")

with log.open("a", encoding="utf-8", buffering=1) as output:
    for line in server.stdout:
        output.write(line)
        if line.rstrip().endswith("[Scripting] CCBENCH_LINK synced30_v5"):
            command(f"scriptevent cc:link {bridge.server_port}")
        marker = next((tag for tag in ("CCBENCH ", "CCTRADE ") if "[Scripting] "+tag in line), None)
        if marker:
            payload = line.split(marker, 1)[1].strip()
            try:
                entry = json.loads(payload)
            except ValueError:
                continue
            journal = "trades.jsonl" if marker == "CCTRADE " else "rounds.jsonl"
            with (root / journal).open("a", encoding="utf-8") as results:
                results.write(json.dumps(entry) + "\n")
            if marker == "CCBENCH " or entry.get("type") == "end":
                threading.Timer(1.0, refresh_report).start()
bridge.shutdown()
bridge.server_close()
sys.exit(server.wait())
