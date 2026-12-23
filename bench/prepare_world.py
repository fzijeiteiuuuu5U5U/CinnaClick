"""Enable GameTest in the freshly generated FirstHitBench world, with BDS stopped."""
import io
import json
import shutil
import struct
import sys
from pathlib import Path
import nbtlib

root=Path(sys.argv[1]).resolve()
permissions=root/"config"/"ce238698-72b3-4f4d-95f7-bdba13e52cf2"/"permissions.json"
permissions.parent.mkdir(parents=True,exist_ok=True)
if not permissions.exists():
    shutil.copyfile(Path(__file__).with_name("permissions.json"),permissions)
world=root/"worlds"/"FirstHitBench"
level=world/"level.dat"
raw=level.read_bytes()
version,length=struct.unpack("<II",raw[:8])
if len(raw)!=length+8:
    raise ValueError("Invalid level.dat length")
nbt=nbtlib.File.parse(io.BytesIO(raw[8:]),byteorder="little")
for key in ("gametest","experiments_ever_used","saved_with_toggled_experiments"):
    nbt["experiments"][key]=nbtlib.Byte(1)
buf=io.BytesIO()
nbt.write(buf,byteorder="little")
temp=level.with_suffix(".tmp")
temp.write_bytes(struct.pack("<II",version,buf.tell())+buf.getvalue())
temp.replace(level)
(world/"world_behavior_packs.json").write_text(json.dumps([{"pack_id":"041ad0d9-78ec-47de-a209-5c66ba01e941","version":[1,0,0]}]))
