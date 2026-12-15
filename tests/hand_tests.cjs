'use strict';
// Run the compiled WebAssembly core against synthetic Cinnabar WIT imports.
const fs = require('node:fs');
const assert = require('node:assert/strict');
let rev = 1n, now = 10000n, id, index = 0, known = true, available = true;
let denied = false, clockDenied = false, reads = 0, checks = 0;
const messages = [];
const core = new WebAssembly.Module(fs.readFileSync(process.argv[2]));
const {exports: guest} = new WebAssembly.Instance(core, {
  'cinnabar:extension/player-state@0.1.0': {
    'read-revisions'(out) {
      mem[out] = Number(denied);
      mem[out+8] = Number(available);
      mem.writeBigUInt64LE(rev, out+32);
    },
    'read-equipment'(out) {
      reads++;
      mem[out] = 0;
      mem[out+8] = 1;
      mem[out+28] = Number(index !== null);
      mem[out+29] = index;
      const base = guest.cabi_realloc(0,0,4,36*48);
      mem.fill(0,base,base+36*48);
      mem.writeUInt32LE(base,out+32);
      mem.writeUInt32LE(36,out+36);
      const slot = base + index*48;
      mem[slot] = Number(known);
      mem[slot+4] = Number(id !== null);
      if (typeof id === 'string') {
        const name = Buffer.from(id);
        const ptr = guest.cabi_realloc(0,0,1,name.length);
        name.copy(mem,ptr);
        mem[slot+8] = 1;
        mem.writeUInt32LE(ptr,slot+12);
        mem.writeUInt32LE(name.length,slot+16);
      }
    }
  },
  'cinnabar:extension/clock@0.1.0': {
    'read-local-time'(out) { mem[out] = Number(clockDenied); mem.writeBigUInt64LE(now,out+8); }
  },
  'cinnabar:extension/settings@0.1.0': {
    save(start,len,out) { messages.push(mem.toString('utf8',start,start+len)); mem[out]=0; }
  }
});
const mem = Buffer.from(guest.memory.buffer);
function expect(value, slot=available && !denied && !clockDenied && index!==null && index<9 ? index+1:0) {
  assert.equal(messages.at(-1), JSON.stringify({hand:value,slot}), String(id));
  checks++;
}
function select(item, value, slot=0) {
  id = item; index = slot; rev++; guest.frame(); expect(value);
}
guest.init(); expect(0,0);
for(let slot=0;slot<9;slot++) select('minecraft:iron_sword',1,slot);
for (const [slot,material] of ['wooden','stone','copper','iron','golden','diamond','netherite'].entries()) {
  select('minecraft:iron_sword',1,slot);
  select('minecraft:'+material+'_pickaxe',2,slot);
}
select('minecraft:diamond_axe',1,7);
select('custom:ruby_pickaxe',2,8);
select('custom:fakepickaxe',1);
select('custom:pickaxe',2);
select('minecraft:diamond_pickaxe_head',1);
select(null,1); // empty hand
select(undefined,0); // item with unresolved identifier
select('minecraft:diamond_pickaxe',0,null);
select('minecraft:diamond_pickaxe',0,9);
known=false; select(null,0);
known=true; select('minecraft:air',1,8);
const count = messages.length, snapshots = reads;
for (let i=0;i<10000;i++) guest.frame();
assert.equal(reads,snapshots); checks++;
assert.equal(messages.length,count); checks++;
now+=4000n; guest.frame(); assert.equal(messages.length,count+1); checks++;
available=false; guest.frame(); expect(0);
available=true; guest.frame(); expect(1);
denied=true; guest.frame(); expect(0);
denied=false; guest.frame(); expect(1);
clockDenied=true; guest.frame(); expect(0);
clockDenied=false; guest.frame(); expect(1);
console.log('PASS: '+checks+' hand checks.');
