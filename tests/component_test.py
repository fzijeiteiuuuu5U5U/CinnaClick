"""Pass typed inventories to the actual packed component using Wasmtime 51."""
from pathlib import Path
from wasmtime import Engine, Store
from wasmtime.component import Component, Linker, Record


def record(**fields):
    value = Record()
    for key, field in fields.items():
        setattr(value, key.replace("_", "-"), field)
    return value


def stack(name):
    item = record(identifier=name, network_id=1, metadata=0, count=1, block=False,
                  damage=13, max_durability=222)
    return record(known=True, item=item)


def run():
    engine = Engine()
    store = Store(engine)
    linker = Linker(engine)
    path = Path(__file__).resolve().parents[1] / "CinnaClickHand.wasm"
    component = Component(engine, path.read_bytes())
    revisions = record(session=10, dimension=0, equipment=1, effects=1)
    pick = stack("minecraft:diamond_pickaxe")
    other = stack("minecraft:diamond_axe")
    empty = record(known=True, item=None)
    gear = record(session=10, dimension=0, selected_slot=None, inventory=[other] * 36,
                  armor=[other] * 4, offhand=pick)
    saved = []
    with linker.root() as root:
        with root.add_instance("cinnabar:extension/player-state@0.1.0") as state:
            state.add_func("read-revisions", lambda _: revisions)
            state.add_func("read-equipment", lambda _: gear)
        with root.add_instance("cinnabar:extension/clock@0.1.0") as clock:
            clock.add_func("read-local-time", lambda _: record(unix_ms=8000, utc_offset_seconds=0))
        with root.add_instance("cinnabar:extension/settings@0.1.0") as settings:
            settings.add_func("save", lambda _, json: saved.append(json))
    instance = linker.instantiate(store, component)

    def invoke(name):
        callback = instance.get_func(store, name)
        callback(store)
        callback.post_return(store)

    invoke("init")
    assert saved == ['{"hand":0,"slot":0}']
    checks = 0
    for slot in range(9):
        gear.inventory = [pick] * 36
        setattr(gear, "selected-slot", slot)
        for cell, hand in [(other, 1), (pick, 2), (empty, 1), (stack(None), 0)]:
            gear.inventory[slot] = cell
            revisions.equipment += 1
            invoke("frame")
            assert saved[-1] == '{"hand":%d,"slot":%d}' % (hand, slot + 1), (slot, hand, saved[-1])
            checks += 1
    for slot in reversed(range(9)):
        setattr(gear, "selected-slot", slot)
        gear.inventory[slot] = other
        revisions.equipment += 1
        invoke("frame")
        assert saved[-1] == '{"hand":1,"slot":%d}' % (slot+1)
        checks += 1
    print(f"PASS: {checks} typed component cases across the nine hotbar slots.")


if __name__ == "__main__":
    run()
