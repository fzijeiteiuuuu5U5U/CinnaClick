"""Short local requests between this benchmark pack and the current CinnaClick session."""
import json
import re
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from sight import wait_for_hold, wait_for_sight


def clock_ms():
    return time.time_ns() // 1_000_000


def start_bridge(local):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_GET(self):
            if self.path == "/ready":
                self.reply({"version": 5})
                return
            match = re.fullmatch(r"/(client|smoke)/(hold|sight)/(\d{13})/(\d{13})", self.path)
            if not match:
                self.send_error(404)
                return
            suite, kind, session, stamp = match.groups()
            session, stamp = int(session), int(stamp)
            now = clock_ms()
            if not now-15000 <= session <= stamp <= now or now-stamp > 2500:
                self.send_error(400)
                return
            sample = {"session": session}
            if kind == "hold":
                if suite == "smoke":
                    sample.update(held=now)
                else:
                    sample.update(wait_for_hold(local/"CinnaClick"/"Combats",session))
            else:
                sample["seen"] = wait_for_sight(local/"Cinnabar"/"mods"/"CinnaClickHit.settings.json",
                                                stamp, simulation=suite=="smoke")
                sample["read"] = clock_ms()
            self.reply(sample)

        def reply(self, body):
            data = json.dumps(body, separators=(",",":")).encode()
            try:
                self.send_response(200)
                self.send_header("Content-Type","application/json")
                self.send_header("Content-Length",str(len(data)))
                self.send_header("Cache-Control","no-store")
                self.end_headers()
                self.wfile.write(data)
            except (ConnectionResetError, BrokenPipeError):
                pass

    # An ephemeral loopback port avoids sharing a clock channel between arenas.
    bridge = ThreadingHTTPServer(("127.0.0.1",0), Handler)
    threading.Thread(target=bridge.serve_forever,daemon=True).start()
    return bridge
