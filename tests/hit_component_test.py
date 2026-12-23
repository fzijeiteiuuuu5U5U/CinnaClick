"""Exercise the release Perfect Hit component through the component model."""
import json
from pathlib import Path
from wasmtime import Engine, Store
from wasmtime.component import Component, Linker
from component_test import record


def run():
    engine = Engine()
    store = Store(engine)
    linker = Linker(engine)
    path = Path(__file__).resolve().parents[1] / "CinnaClickHit.wasm"
    component = Component(engine, path.read_bytes())
    zero = (0., 0., 0.)
    actor = record(session=10, dimension=0, runtime_id=1234, player=True, position=zero,
                   boxes=[], name="Private", identifier="minecraft:player", yaw=0., pitch=0.,
                   pickable=True, hittable=True, look_origin=None, look_direction=None,
                   invisible=False, sneaking=False, hurt=False, health=None)
    row = record(actor=actor, max_health=None, unique_id=12345)
    entities = [row]
    world = record(session=10, world="test", dimension=0, position=zero, alive=True, runtime_id=42)
    motion = record(session=10, dimension=0, yaw=0., pitch=0., velocity=zero, on_ground=True)
    life = record(life=1, dead=False)
    time = record(unix_ms=1000000, utc_offset_seconds=0)
    controls = record(seconds=0., focused=True, gameplay=True, panel_open=False, keys_pressed=[],
                      keys_held=[], keys_admitted=[], events=[], pointer=None, wheel=0.)
    policy = record(revision=1, disabled_features=[], disabled_modules=[], reason=None)
    saved = []
    calls = []
    events = []
    lives_by_seq = {}
    def add(kind, rid=1234, life=7, local=False):
        seq=len(events)+1
        lives_by_seq[seq]=life
        events.append(record(sequence=seq, session=10, dimension=0, kind=kind, local=local,
                             player=True, runtime_id=rid, distance=2.25 if kind=="attack-admitted" else None,
                             position=zero))
    for _ in range(8):
        add("attack-admitted")

    def read_controls(_, fields):
        for name in ("keys-pressed", "keys-held", "keys-admitted"):
            assert getattr(fields, name) == []
        assert not fields.events
        return controls

    def actors(_, limit):
        calls.append(limit)
        assert limit == 16
        return entities

    def lives(_, ids):
        assert ids == [getattr(actor, "runtime-id")]
        return [life]

    def save(_, raw):
        state = json.loads(raw)
        assert raw.startswith('{"hit":%d,"seq":%d,"ms":%d,"start":%d,"entry":%d,"smart":%d,"log":[' % (state["hit"], state["seq"], getattr(time, "unix-ms"),state["start"],state["entry"],state["smart"]))
        assert len(raw) < 16384
        assert set(state)=={"hit","seq","ms","start","entry","smart","log"}
        saved.append(state)

    with linker.root() as root:
        with root.add_instance("cinnabar:extension/player-state@0.1.0") as state:
            state.add_func("read-world", lambda _: world)
            state.add_func("read-motion", lambda _: motion)
            state.add_func("read-actors-limited", actors)
            state.add_func("read-actor-lives", lives)
            state.add_func("read-combat", lambda _, after, limit: events[after:after + limit])
            state.add_func("read-combat-lives", lambda _, seqs: [lives_by_seq[n] for n in seqs])
        with root.add_instance("cinnabar:extension/clock@0.1.0") as clock:
            clock.add_func("read-local-time", lambda _: time)
        with root.add_instance("cinnabar:extension/settings@0.1.0") as settings:
            settings.add_func("save", save)
        with root.add_instance("cinnabar:extension/input@0.1.0") as input_api:
            input_api.add_func("read-selected-controls", read_controls)
        with root.add_instance("cinnabar:extension/server-policy@0.1.0") as rules:
            rules.add_func("read", lambda _: policy)
            rules.add_func("revision", lambda _: policy.revision)
    instance = linker.instantiate(store, component)

    def advance(expected, ms=10, name="frame"):
        setattr(time, "unix-ms", getattr(time, "unix-ms") + ms)
        callback = instance.get_func(store, name)
        callback(store)
        callback.post_return(store)
        assert saved[-1]["hit"] == expected, (expected, saved[-1])
        return saved[-1]["seq"]

    assert advance(2, 0, "init") == 1
    for _ in range(500):
        advance(2, 0)
    assert len(calls) == len(saved) == 1
    actor.hurt = True
    advance(1)
    first_flash=saved[-1]["ms"]
    assert saved[-1]["start"]==first_flash
    for _ in range(44):
        advance(1)
    assert advance(3) == 1
    assert saved[-1]["start"]==first_flash
    for _ in range(4):
        advance(3)
    advance(1)  # never extend a prediction beyond one tick
    actor.hurt = False
    advance(2)
    assert [s["hit"] for i,s in enumerate(saved) if not i or s["hit"]!=saved[i-1]["hit"]] == [2, 1, 3, 1, 2]
    assert saved[-1]["log"][1:]==[1]  # no re-timestamping of old history
    actor.hurt = True
    advance(1)
    for _ in range(44):
        advance(1)
    life.life += 1
    assert advance(1) == 2  # respawn cancels the previous prediction
    assert saved[-1]["start"]==0
    for _ in range(52):
        advance(1)
    actor.hurt = False
    advance(2)
    actor.hurt = True
    advance(1)
    advance(1, 450)  # missing frames cancel the prediction
    actor.hurt = False
    advance(2)
    life.dead = True
    advance(0)
    life.dead = False
    for flag in (None, False):
        actor.hittable = flag
        advance(0)
    actor.hittable = True
    actor.health = 0.
    advance(0)
    actor.health = None
    actor.player = False
    advance(0)
    actor.health = 2.
    advance(2)
    entities.append(row)
    advance(0)
    entities.pop()
    world.alive = False
    advance(0)
    world.alive = True
    actor.dimension = -1
    advance(0)
    actor.dimension = 0
    advance(2)
    controls.gameplay = False
    advance(0)
    controls.gameplay = True
    controls.focused = False
    advance(0)
    controls.focused = True
    setattr(controls, "panel-open", True)
    advance(0)
    setattr(controls, "panel-open", False)
    advance(2)
    policy.revision += 1
    setattr(policy, "disabled-features", ["cinnabar:perfect-hit"])
    advance(4)
    policy.revision += 1
    setattr(policy, "disabled-features", [])
    advance(2)
    entities.clear()
    advance(0)
    advance(0, 4000)
    assert saved[-1]["ms"] == getattr(time, "unix-ms")
    advance(0, 100)
    add("attack-admitted")
    add("hurt",rid=888)
    add("hurt",life=8)
    add("hurt")
    advance(0, 100)
    observed=getattr(time,"unix-ms")
    add("hurt",rid=42,local=True)
    advance(0,100)
    def rows():
        log=saved[-1]["log"][2:]
        return [log[i:i+6] for i in range(0,len(log),6)]
    assert [r[2] for r in rows()[-3:]]==[7,2,3],rows()
    assert rows()[-3][1:]==[observed,7,1,225,9]
    assert rows()[-2][1:]==[observed,2,1,0,12]
    assert rows()[-1][1:]==[observed+100,3,0,0,13]
    for i in range(75):
        add("attack-admitted")
        advance(0, 20)
    advance(0,100)
    assert len(rows())==64 and rows()[-1][-1]==88
    add("hurt")
    advance(0,1500)
    assert rows()[-1][2]==4
    # New server damage can reset a still-active tint. Only a hurt observed
    # on the very same actor and life can restart the running countdown.
    entities.append(row)
    actor.hurt=False
    advance(2)
    actor.hurt=True
    advance(1)
    flash=saved[-1]["start"]
    for _ in range(44):
        advance(1)
    add("hurt",life=life.life+1)
    advance(3)
    assert saved[-1]["start"]==flash
    add("hurt",life=life.life)
    advance(1)
    assert saved[-1]["start"]==flash+460
    advance(1,51)
    assert saved[-1]["start"]==0
    actor.hurt=False
    advance(2,3100)
    advance(2)
    assert saved[-1]["entry"]==0  # mob
    actor.player=True
    entities.clear()
    advance(0)
    entities.append(row)
    advance(2)
    sight=saved[-1]["entry"]
    assert sight==getattr(time,"unix-ms")
    add("attack-admitted",life=life.life)
    advance(2)
    advance(2,100)
    assert saved[-1]["entry"]==0
    assert [(r[2],r[5]) for r in rows()[-2:]]==[(8,len(events)),(7,len(events))]
    assert rows()[-2][1]==sight
    add("attack-admitted",life=life.life)
    advance(2,100)
    assert rows()[-1][2]==1
    policy.revision+=1
    setattr(policy,"disabled-features",["first-hit"])
    advance(2,3100)
    advance(2)
    assert saved[-1]["entry"]==0
    actor.hurt=True
    advance(1)
    assert saved[-1]["smart"]==0  # no boxes
    actor.boxes=[record(min=(-0.3,0.,2.2),max=(0.3,1.8,2.8))]
    advance(1)
    assert saved[-1]["smart"]==2  # equal distance
    motion.velocity=(0.,0.,0.22)
    advance(1)
    assert saved[-1]["smart"]==2
    motion.velocity=(0.,0.,-0.22)
    advance(1)
    assert saved[-1]["smart"]==1
    motion.dimension=1
    advance(1)
    assert saved[-1]["smart"]==0
    motion.dimension=0
    policy.revision+=1
    setattr(policy,"disabled-features",["smart-clicking"])
    advance(1)
    assert saved[-1]["smart"]==3 and saved[-1]["start"]
    print("PASS: packed WASM, motion, timings, life, focus, policy, combat history, aliases and rolling buffer.")


if __name__ == "__main__":
    run()
