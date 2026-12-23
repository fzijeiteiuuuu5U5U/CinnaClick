"""Reconstruct melee exchanges from the original per-tick damage records."""
from collections import Counter
from typing import NamedTuple

REPLY_TICKS = 5
WINDOW_TICKS = 10


def damage_windows(rows, field):
    """Consecutive successful hits on a single target, measured in server ticks."""
    ticks = [row["tick"] for row in rows if row["tick"] >= 0 and row[field]]
    gaps = [b - a for a, b in zip(ticks, ticks[1:])]
    return {
        "hits": sum(row[field] for row in rows if row["tick"] >= 0),
        "previous": ticks[-1] if ticks else None,
        "onTime": gaps.count(WINDOW_TICKS),
        "late": sum(gap > WINDOW_TICKS for gap in gaps),
        "early": sum(gap < WINDOW_TICKS for gap in gaps),
    }


def verify_duel(rows, end):
    """Independently check the summary against actual damage, including legacy files."""
    stats = {side: damage_windows(rows, field)
             for side, field in (("you", "given"), ("buddy", "taken"))}
    if end.get("version", 1) < 4:
        replay(rows, end)
        return stats
    if len(rows) != end["hitTicks"] or first_contact(rows) != end["opening"]:
        raise ValueError("Écart sur le nombre de ticks ou le premier contact")
    if end["windowTicks"] != WINDOW_TICKS:
        raise ValueError("Référence de récupération inconnue")
    last = -1
    for row in rows:
        if (row["tick"] <= last or row["session"] != end["session"]
                or not (row["given"] or row["taken"])
                or not end["startMs"] <= row["ms"] < end["startMs"] + 30000):
            raise ValueError("Dégâts mal ordonnés ou hors du duel")
        last = row["tick"]
    for side, expected in stats.items():
        if any(end[side][key] != value for key, value in expected.items()):
            raise ValueError("Écart entre le journal et les fenêtres de dégâts")
    if end["sync"] == "ok":
        seen = end["seenMs"]
        deadline = seen + end.get("referenceMs", 0)
        attempt = end.get("attemptMs", end["ackMs"])
        if end["version"]>=5 and not (
                end["referenceMs"]==33 and end["session"]<=end["heldMs"]<=end["spawnMs"]
                and end["spawnMs"]-end["heldMs"]<=275
                and seen<=end["readMs"]<=end["ackMs"]
                and end["spawnMs"]<=end["beforeAttemptMs"]<deadline
                and (end["interrupted"] or end["endMs"]-seen==30000)):
            raise ValueError("Horodatage du maintien ou de la visée incohérent")
        if not (end["startMs"] == seen and end["spawnMs"] <= seen <= end["ackMs"] <= attempt
                and end["startTick"] <= end["ackTick"] <= end["attemptTick"]
                and end.get("beforeAttemptMs", -1) < deadline <= attempt <= deadline + 60
                and (not rows or rows[0]["ms"] >= seen)):
            raise ValueError("Signal de départ incohérent")
    return stats


class Exchange(NamedTuple):
    kind: str
    you: int | None
    buddy: int | None


def first_contact(rows):
    for row in rows:
        if row["tick"] >= 0:
            if row["given"] and row["taken"]:
                return "tie"
            return "you" if row["given"] else "buddy"
    return None


def replay(rows, end):
    """Match adjacent opposite hits once. Never break ties by callback order."""
    limit = end.get("replyTicks", REPLY_TICKS)
    closed = end.get("closedThrough", end["endTick"] - end["startTick"] - 1)
    pairs = []
    previous_tick = None
    for hit in rows:
        tick = hit["tick"]
        if previous_tick is not None and tick <= previous_tick:
            raise ValueError("Ticks en double ou désordonnés")
        if not (hit["given"] or hit["taken"]):
            raise ValueError("Tick sans dégât")
        previous_tick = tick

    i = 0
    while i < len(rows):
        hit = rows[i]
        tick = hit["tick"]
        i += 1
        if hit["given"] and hit["taken"]:
            if tick >= 0:
                pairs.append(Exchange("tie", tick, tick))
            continue
        mine = bool(hit["given"])
        if i < len(rows):
            reply = rows[i]
            last = reply["tick"]
            if (last - tick <= limit and bool(reply["given"]) != mine
                    and bool(reply["taken"]) == mine):
                i += 1
                if last >= 0:
                    kind = "partial" if tick < 0 else "you" if mine else "buddy"
                    pairs.append(Exchange(kind, tick if mine else last, last if mine else tick))
                continue
        if tick >= 0:
            kind = "soloYou" if mine else "soloBuddy"
            if i == len(rows) and tick + limit > closed:
                kind = "partial"
            pairs.append(Exchange(kind, tick if mine else None, None if mine else tick))

    # Version 1 has one point per recorded tick. Versions 2+ store exchange counts.
    n_ticks = sum(hit["tick"] >= 0 for hit in rows)
    if "hitTicks" in end:
        if n_ticks != end["hitTicks"] or Counter(p.kind for p in pairs) != Counter(end["counts"]):
            raise ValueError("Écart entre le journal et le score du serveur")
        if "opening" in end and first_contact(rows) != end["opening"]:
            raise ValueError("Premier contact incohérent")
    elif n_ticks != end["you"] + end["buddy"]:
        raise ValueError("Journal historique incomplet")
    return pairs
