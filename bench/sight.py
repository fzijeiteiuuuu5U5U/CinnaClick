"""Read the current CinnaClickHit sample on the same PC during target acquisition."""
import csv
import json
import time


def sight_time(data, spawn_ms, now):
    stamp = data.get("ms")
    if type(stamp) is not int or not spawn_ms <= stamp <= now:
        return None
    entry = data.get("entry")
    if data.get("hit") == 2 and type(entry) is int and spawn_ms <= entry <= stamp:
        return entry
    # An immediate attack may have replaced the short-lived ready sample.
    # The observer also retains the original acquisition time in event 8.
    log = data.get("log", [])
    if not isinstance(log, list) or len(log) < 2 or log[1] != 1 or (len(log) - 2) % 6:
        return None
    for i in range(2, len(log), 6):
        seen, kind = log[i+1:i+3]
        if kind == 8 and type(seen) is int and spawn_ms <= seen <= stamp:
            return seen
    return None


def wait_for_sight(path, spawn_ms, simulation=False):
    deadline = time.monotonic() + 2.5
    while time.monotonic() < deadline:
        now = time.time_ns() // 1_000_000
        if now > spawn_ms + 2500:
            break
        if simulation:
            if now >= spawn_ms + 56:
                return now
        else:
            try:
                data = json.loads(path.read_bytes())
                if isinstance(data, dict):
                    seen = sight_time(data, spawn_ms, now)
                    if seen is not None:
                        return seen
            except (OSError, ValueError):
                pass
        time.sleep(0.002)
    return None


def held_profile(path, session, now):
    """Confirm two automatic air repeats in one active run during the countdown."""
    with path.open("rb") as src:
        header = src.readline().decode("utf-8-sig").strip().split(";")
        # Bound reads to the tail even if the clicker has been running for hours.
        start = src.tell()
        if src.seek(0, 2) - start > 16384:
            src.seek(-16384, 2)
            src.readline()
        else:
            src.seek(start)
        data = src.read().split(b"\n")[:-1]
    last = None
    valid = None
    for row in csv.DictReader((line.decode("utf-8") for line in data), fieldnames=header, delimiter=";"):
        stamp = int(row["utc_ms"])
        if not session <= stamp <= now:
            continue
        kind = row["event"]
        if kind in ("start", "stop", "gap", "left_press", "drag_release", "hold_release"):
            last = valid = None
        if not kind.startswith("left_"):
            continue
        if kind != "left_repeat" or row["phase"] != "0":
            last = valid = None
            continue
        period = 1000 / (int(row["drag_peak"])-4 if row.get("drag_click")=="1" else max(1,int(row["cps_min"])))
        key = (row["run"], row["slot"], row.get("first_hit"), row.get("smart_clicking"),
               row["perfect_hit"], row["anticipate"])
        valid = None
        # A capped run explicitly logs releases. Require two actual clicks
        # and a fresh second click, even when the rolling budget ran out.
        max_gap = period+50
        if row.get("cps_limit") not in (None, "", "0"):
            max_gap += 1000
        if (last and last[0] == key and 0 < stamp-last[1] <= max_gap
                and now-stamp <= period+100 and 1 <= int(row["slot"]) <= 9):
            valid = dict(held=stamp, first=key[2]=="1", smart=key[3]=="1",
                         perfect=key[4]=="1", lead=key[5]=="1")
        last = (key, stamp)
    return valid


def wait_for_hold(directory, session):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        try:
            newest = max(directory.glob("CinnaClick-*.csv"), key=lambda p:p.stat().st_mtime_ns, default=None)
            if newest:
                profile = held_profile(newest, session, time.time_ns()//1_000_000)
                if profile:
                    return profile
        except (OSError, ValueError, KeyError, TypeError, csv.Error):
            pass
        time.sleep(0.025)
    return {}
