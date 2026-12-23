const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const assert = require("node:assert/strict");
const template = fs.readFileSync(process.argv[2] || path.join(__dirname, "../src/report.html"),"utf8");
const script = template.match(/<script>([\s\S]+?)<\/script>/)[1];
const header="utc_ms;run;event;perfect_hit;anticipate;slot;cps_min;cps_max;target;distance_cm;advance_us;sequence;phase";
const nodes = {};
const document = {getElementById(id) {
    return nodes[id] ??= {textContent:id==="csv"?header+"\n":"",value:"all",
        replaceChildren(...options){this.options=options;}};
}};
const ctx=vm.createContext({document,Option:function(label,value){this.label=label;this.value=value;}});
vm.runInContext(script,ctx);
ctx.med=vm.runInContext("med",ctx);
assert.match(nodes.diff.textContent,/en attente/);
const lines=[header];
function row(ms,run,event,on,target=0,us=0,lead=1) {
    lines.push([1700000000000+ms,run,event,on,lead,1,13,17,target,0,us,0,2].join(";"));
}
for(const on of [0,1]) {
    const run=on+1;
    const t=on*8000;
    row(t,run,"start",on);
    for(let i=0;i<5;i++){
        const ms=t+10+i*(on?500:550);
        row(ms,run,i===0?"left_press":on?"left_lead":"left_repeat",on,0,on&&i?13000:0);
        // File arrival order can differ from observation order.
        row(ms+70,run,"hurt_target",on,1);
        row(ms+15,run,"attack",on,1);
        row(ms+80,run,"hurt_target",on,2);
    }
    row(t+3200,run,"hurt_self",on);
    row(t+3500,run,"stop",on);
}
const csv=lines.join("\n");
ctx.load([csv]);
const stats=vm.runInContext('compute(data,"13–17","all").stats',ctx);
assert.equal(ctx.med(stats[0].intervals),550);
assert.equal(ctx.med(stats[1].intervals),500);
assert.equal(stats[1].intervals.length,4);
assert.equal(stats[1].hurt,5);
assert.equal(stats[1].anticipated,4);
assert.equal(stats[1].self,1);
assert.equal(stats[1].advanced,4);
assert.equal(stats[1].attacks,5);
assert.equal(ctx.med(stats[1].advance),13);
assert.match(nodes.diff.textContent,/50 ms de moins/);
assert.match(nodes.rows.innerHTML,/Clic anticipé/);
assert.equal(vm.runInContext('compute(data,"all","0").stats[1].hurt',ctx),0);
assert.throws(()=>ctx.parseCSV(header+"\n<img src=x>",1));
lines.length=1;
function hit(t,run=1,target=1) {
    row(t,run,"left_press",1);
    row(t+15,run,"attack",1,target);
    row(t+65,run,"hurt_target",1,target);
}
hit(0);row(100,1,"gap",1);hit(500);hit(1000,1,2);hit(1500,2,2);hit(6000,2,2);
assert.equal(ctx.compute(ctx.parseCSV(lines.join("\n"),2),"all","all").stats[1].intervals.length,0);
ctx.load([csv,csv]);
assert.equal(vm.runInContext('compute(data,"all","all").stats[1].intervals.length',ctx),8);
console.log("PASS: report, filters, synthetic A/B medians, out-of-order frames, separate sessions, gaps and targets.");
lines.length=1;
for(const lead of [0,1]){
    const run=lead+1,base=lead*2000;
    for(let i=0;i<11;i++){
        row(base+i*50,run,i===8&&lead?"left_prepare":"left_repeat",1,0,i===8&&lead?10000:0,lead);
        row(base+i*50+1,run,"attack",1,1,0,lead);
        if(i===0||i===10)row(base+i*50+10,run,"hurt_target",1,1,0,lead);
    }
}
ctx.load([lines.join("\n")]);
assert.equal(nodes.lead.value,"split");
const split=vm.runInContext('compute(data,"all","split").stats',ctx);
assert.equal(split[1].prep,1);
assert.equal(split[0].prep,0);
assert.equal(split[0].continuous.length,1);
assert.equal(split[1].continuous[0],500);
assert.equal(split[1].covered,0);
assert.match(nodes.on.innerHTML,/Avec anticipation/);
const openingLog=[header+";first_hit"];
for(const [i,taken,given] of [[1,300,100],[2,50,180],[3,80,120],[4,null,null]]){
 const add=(ms,event,target=0)=>openingLog.push([i*4000+ms,i,event,1,1,1,13,17,target,0,0,i,2,i===4?0:1].join(";"));
 add(0,"start"); add(75,"left_first"); add(80,"attack_open",i);
 if(taken!==null)add(taken,"hurt_self");
 if(given!==null)add(given,"hurt_target",i);
 add(1400,"stop");
}
ctx.load([openingLog.join("\n")]);
const groups=vm.runInContext("openingStats(data)",ctx);
assert.deepEqual([groups[0].win,groups[0].loss,groups[0].unknown,groups[1].unknown],[1,1,1,1]);
assert.match(nodes.openings.innerHTML,/50 %/);
console.log("PASS: first hit A/B including ambiguous and missing damage.");
console.log("PASS: isolated anticipation comparison, coverage, prep counts and continuous median.");
const smartLog=[header+";first_hit;smart_clicking;smart_chance;smart_start_min;smart_start_max;smart_end_min;smart_end_max;smart_duration_min;smart_duration_max;smart_hurttime"];
for(const [ms,kind] of [[10,"left_press"],[70,"smart_filtered"],[120,"smart_filtered"],[460,"left_lead"]]){
 smartLog.push([ms,1,kind,1,1,1,13,17,0,0,0,0,1,1,1,100,2,3,9,10,10,10,0].join(";"));
}
ctx.load([smartLog.join("\n")]);
const smart=vm.runInContext('compute(data,"all","all").stats[1]',ctx);
assert.equal(smart.filtered,2);
assert.equal(smart.clicks,2);
assert.match(nodes.smart.value,/ON/);
assert.match(nodes.warning.textContent,/2 répétitions/);
const dragLog=smartLog.map((line,i)=>line+(i?";1;36;6;250":";drag_click;drag_peak;drag_length;drag_pause_ms"));
dragLog.push(dragLog.at(-1).replace("left_lead","drag_release").replace(/^460/,"510"));
ctx.load([smartLog.join("\n"),dragLog.join("\n")]);
assert.equal(nodes.pattern.value,"Drag Click · 36 CPS · 6 clics · 250 ms");
assert.equal(nodes.rates.value,"Pic 36");
assert.match(nodes.rows.innerHTML,/Fin du maintien/);
nodes.pattern.value="Classique";nodes.pattern.onchange();
assert.equal(nodes.rates.value,"13–17");
assert.doesNotMatch(nodes.rows.innerHTML,/Fin du maintien/);
const trace=[dragLog[0]];
for(const [ms,kind] of [[10,"left_press"],[13,"attack"],[25,"hurt_target"],[485,"left_repeat"],[490,"attack"],[525,"hurt_target"]]){
 trace.push([ms,1,kind,1,1,1,13,17,1,0,0,0,1,1,1,100,2,3,9,10,10,10,0,1,36,6,250].join(";"));
}
ctx.load([trace.join("\n")]);
const pulse=vm.runInContext('compute(data,"all","all").stats[1]',ctx);
assert.equal(pulse.aligned,1);
assert.equal(pulse.continuous.length,0);
assert.match(nodes.on.innerHTML,/450–470 ms/);
console.log("PASS: Drag Click CSV, modes, release and recovery across a burst gap.");
const capped=trace.map((r,i)=>r+(i?";15":";cps_limit"));
capped.push(capped[1].replace("left_press","cps_limited").replace(/^10/,"483"));
capped.push(capped[1].replace("left_press","right_limited").replace(/^10/,"484"));
capped.push(capped[1].replace("left_press","hold_release").replace(/^10/,"560"));
ctx.load([trace.join("\n"),capped.join("\n")]);
assert.match(nodes.pattern.value,/plafond 15 CPS/);
assert.equal(nodes.pattern.options.length,2);
const limited=vm.runInContext('compute(data.filter(r=>r.pattern.includes("plafond")),"all","all").stats[1]',ctx);
assert.equal(limited.clicks,2);
assert.equal(limited.limited,1);
assert.equal(limited.filtered,0);
assert.equal(limited.aligned,1);
assert.match(nodes.warning.textContent,/CPS Limiter/);
assert.throws(()=>ctx.load([capped.join("\n").replace(/;15$/,";41")]),/hors plage/);
console.log("PASS: isolated limiter profiles, exclusions and backwards compatibility.");
