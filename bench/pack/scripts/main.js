import { world, system, GameMode, ScriptEventSource } from "@minecraft/server";
import { spawnSimulatedPlayer } from "@minecraft/server-gametest";
import { http } from "@minecraft/server-net";
import { DamageWindows, WINDOW_TICKS, verdict } from "./exchanges.js";

const home = {x: 0.5, y: 120, z: 0.5};
const encounter = {x: 0.5, y: 120, z: 3};
const durationMs = 30000;
const readyTimeoutMs = 2500;
const maxTickWaitMs = 60;
// Fixed midpoint of a 15 CPS period. The first attempt is rounded up to
// the first server tick reaching the deadline on the shared PC clock.
const referenceMs = Math.round(500 / 15);
const dim = () => world.getDimension("overworld");
const crouch = new Map();
const labels = {you:"toi", buddy:"buddy", tie:"égalité"};
let pilot, buddy, duel, ready = false, bridge = "";

// Only the boot handshake uses a console command. A pending local HTTP
// response delivers the sight stamp without queuing a command for another tick.
async function connect(port){
    if(bridge || !Number.isInteger(port) || port<1 || port>65535)return;
    const url="http://127.0.0.1:"+port;
    try{
        const reply=await http.get(url+"/ready");
        if(reply.status!==200 || JSON.parse(reply.body).version!==5)throw new Error("Bridge version");
        bridge=url;ready=true;
        console.warn("CCBENCH_READY synced30_v5");
    }catch(error){console.warn("CCBENCH_ERROR link "+error);}
}
async function sample(kind,stamp){
    const d=duel;
    const url=bridge+"/"+(d.practice?"smoke":"client")+"/"+kind+"/"+d.id+"/"+stamp;
    try{
        const reply=await http.get(url);
        if(d!==duel)return;
        if(reply.status!==200)throw new Error("Clock HTTP "+reply.status);
        const data=JSON.parse(reply.body);
        if(data.session!==d.id)return;
        if(kind==="hold"){
            if(Number.isSafeInteger(data.held) && data.held>=d.id && data.held<=Date.now())d.hold=data;
        }else acceptSight(data);
    }catch(error){
        if(d!==duel)return;
        console.warn("CCBENCH_ERROR "+kind+" "+error);
        say("Départ annulé · liaison locale indisponible.");
        finish(true);
    }
}

function distance(a,b){return Math.hypot(a.x-b.x,a.y-b.y,a.z-b.z);}
function record(fields){
    console.warn("CCTRADE "+JSON.stringify({
        session:duel.id,suite:duel.practice?"smoke":"client",version:5,...fields
    }));
}
function say(message){
    if(!duel.practice && pilot?.isValid)pilot.sendMessage(message);
}
function place(player,location,face){
    player.teleport(location,{dimension:dim(),facingLocation:{...face,y:face.y+1.6}});
    player.clearVelocity();
    player.getComponent("minecraft:health").resetToMaxValue();
}
function cleanup(){
    const simulated=duel?.practice;
    duel=null;
    try{
        if(pilot?.isValid){
            pilot.triggerEvent("cc:duel_stop");
            pilot.getComponent("minecraft:health").resetToMaxValue();
        }
    }finally{
        if(buddy?.isValid)buddy.disconnect();
        if(simulated && pilot?.isValid)pilot.disconnect();
        buddy=pilot=null;
    }
}
function begin(human){
    if(duel || !ready)return;
    duel={id:Date.now(),practice:!human,showAt:system.currentTick+60,spawnMs:null,
        startMs:null,startTick:null,seenMs:null,ackMs:null,ackTick:null,attemptTick:null,attemptMs:null,
        pending:null,opening:null,hitTicks:0,maxPilotDrift:0,maxBuddyDrift:0,
        you:new DamageWindows(),buddy:new DamageWindows()};
    try{
        pilot=human || spawnSimulatedPlayer({...home,dimension:dim()},"CC témoin",GameMode.Survival);
        pilot.triggerEvent("cc:duel_start");
        place(pilot,home,encounter);
        say("Départ dans 3 s · maintiens le clic gauche dès maintenant et vise devant toi.");
    }catch(error){cleanup();throw error;}
}
function showTarget(){
    duel.spawnMs=Date.now();
    buddy=spawnSimulatedPlayer({...encounter,dimension:dim()},"CC sparring",GameMode.Survival);
    buddy.triggerEvent("cc:duel_start");
    place(buddy,encounter,home);
    duel.pilotOrigin=pilot.location;
    duel.buddyOrigin=buddy.location;
    console.warn("CCARM "+duel.id+" "+duel.spawnMs+" "+(duel.practice?"smoke":"client"));
    sample("sight",duel.spawnMs);
}
function start(tick,ms){
    if(duel.startMs!==null)return;
    duel.startTick=tick;
    duel.startMs=ms;
}
function syncStatus(){
    if(duel.ackTick===null)return "missing";
    if(duel.startMs<duel.seenMs)return "early";
    if(duel.attemptTick===null)return "range";
    const deadline=duel.seenMs+referenceMs;
    if(duel.beforeAttemptMs>=deadline || duel.attemptMs>deadline+maxTickWaitMs)return "late";
    return "ok";
}
function acceptSight({session,seen,read}){
    if(!duel || !buddy?.isValid || !pilot?.isValid || duel.ackMs!==null)return;
    const ms=Date.now(), tick=system.currentTick;
    if(session!==duel.id || !Number.isSafeInteger(seen) || seen<duel.spawnMs ||
       !Number.isSafeInteger(read) || read<seen || read>ms || ms-duel.spawnMs>readyTimeoutMs)return;
    duel.seenMs=seen;
    duel.readMs=read;
    duel.ackMs=ms;
    duel.ackTick=tick;
    start(tick,seen);
    duel.startMs=Math.min(duel.startMs,seen);
    attack(tick);
    if(!duel.practice){
        const h=duel.hold;
        say("Top · 30 s · Ouverture "+(h.first?"assistée":"standard")+" · Smart "+(h.smart?"ON":"OFF")+
            " · Perfect Hit "+(h.perfect?(h.lead?"460 ms":"ON"):"OFF"));
    }
}
function flushTick(){
    const hit=duel.pending;
    if(!hit)return;
    duel.pending=null;
    const tick=hit.tick-duel.startTick;
    const youGap=duel.you.observe(tick,hit.given);
    const buddyGap=duel.buddy.observe(tick,hit.taken);
    const side=verdict(hit.given,hit.taken);
    if(!side)return;
    duel.hitTicks++;
    record({type:"hit",...hit,tick});
    if(!duel.opening){
        duel.opening=side;
        say("Premier dégât · "+labels[side]+" · tick +"+tick);
        return;
    }
    const gaps=[];
    if(hit.given)gaps.push("toi "+(youGap===null?"1er coup":"+"+youGap+" t"));
    if(hit.taken)gaps.push("buddy "+(buddyGap===null?"1er coup":"+"+buddyGap+" t"));
    say("Tick +"+tick+" · "+gaps.join(" / ")+" · Coups "+duel.you.hits+"–"+duel.buddy.hits);
}
function observe(source,target){
    if(!duel || !buddy?.isValid || !pilot?.isValid)return;
    const mine=source===pilot.id && target===buddy.id;
    if(!mine && !(source===buddy.id && target===pilot.id))return;
    const tick=system.currentTick, ms=Date.now();
    // Client damage can arrive in the same tick as the local clock response.
    // Buffer both sides until that tick closes, regardless of callback order.
    start(tick,ms);
    if(ms>=duel.startMs+durationMs)return;
    if(duel.pending && duel.pending.tick!==tick)flushTick();
    duel.pending??={tick,ms,given:0,taken:0};
    const field=mine?"given":"taken";
    duel.pending[field+"Ms"]??=ms;
    duel.pending[field]++;
}
world.afterEvents.entityHurt.subscribe(event=>{
    if(event.damage>0 && event.damageSource.cause==="entityAttack"){
        observe(event.damageSource.damagingEntity?.id,event.hurtEntity.id);
    }
});
function finish(interrupted){
    try{
        if(duel.startMs===null)return;
        flushTick();
        const d=duel, sync=syncStatus();
        const result=sync==="ok" && !interrupted?(labels[d.opening]??"aucun dégât"):"hors comparaison";
        say((interrupted?"Duel interrompu":"Fin des 30 s")+" · Premier contact "+result+
            " · Coups "+d.you.hits+"–"+d.buddy.hits+" · Reprises à "+WINDOW_TICKS+" ticks "+
            d.you.onTime+"–"+d.buddy.onTime);
        record({type:"end",startMs:d.startMs,endMs:Math.min(Date.now(),d.startMs+durationMs),
            startTick:d.startTick,endTick:system.currentTick,interrupted,spawnMs:d.spawnMs,
            heldMs:d.hold?.held,readMs:d.readMs,seenMs:d.seenMs,ackMs:d.ackMs,ackTick:d.ackTick,attemptTick:d.attemptTick,
            attemptMs:d.attemptMs,beforeAttemptMs:d.beforeAttemptMs,referenceMs,sync,
            hitTicks:d.hitTicks,opening:d.opening,windowTicks:WINDOW_TICKS,you:d.you,buddy:d.buddy,
            maxPilotDrift:d.maxPilotDrift,maxBuddyDrift:d.maxBuddyDrift});
    }finally{cleanup();}
}
function waitForPlayer(){
    const present=new Set();
    for(const p of world.getAllPlayers()){
        if(!p.isSneaking)continue;
        present.add(p.id);
        const held=(crouch.get(p.id)||0)+1;
        crouch.set(p.id,held);
        if(held===20){begin(p);return;}
    }
    for(const id of crouch.keys())if(!present.has(id))crouch.delete(id);
}
function attack(now){
    if(duel.ackTick===null || duel.lastAttack===now)return;
    const ms=Date.now();
    if(ms<duel.seenMs+referenceMs)return;
    duel.lastAttack=now;
    if(distance(pilot.location,buddy.location)>3)return;
    if(duel.attemptTick===null){
        duel.attemptTick=now;
        duel.attemptMs=ms;
        // The response may run before or after this tick's interval.
        // Reject a missed earlier tick, never count this tick twice.
        duel.beforeAttemptMs=duel.sampleTick===now?duel.previousSampleMs:duel.sampleMs;
    }
    const age=now-duel.attemptTick;
    if(duel.practice && age<72){
        // Tied opening, contact during protection, exact and late re-openings.
        if([0,5,10,21,32,44,55].includes(age))pilot.attackEntity(buddy);
        if(![0,5,11,21,33,43,55].includes(age))return;
    }else{
        if(age%4===3)return;
        if(duel.practice)pilot.attackEntity(buddy);
    }
    buddy.attackEntity(pilot);
}
function tick(){
    if(!duel){waitForPlayer();return;}
    if(!pilot?.isValid || pilot.dimension.id!==dim().id){finish(true);return;}
    const now=system.currentTick;
    if(duel.spawnMs===null){
        if(!duel.checking && now>=duel.showAt-2){
            duel.checking=true;
            sample("hold",Date.now());
        }
        if(now<duel.showAt)return;
        if(!duel.hold || Date.now()-duel.hold.held>275){
            if(now===duel.showAt+4)say("En attente du maintien · active l’auto et le journal sur une case autorisée.");
            if(now>=duel.showAt+100){
                say("Départ annulé · aucune répétition gauche confirmée pendant le décompte.");
                finish(true);
            }
            return;
        }
        showTarget();
    }
    if(!buddy?.isValid || pilot.dimension.id!==buddy.dimension.id){finish(true);return;}
    duel.previousSampleMs=duel.sampleMs;
    duel.sampleTick=now;
    duel.sampleMs=Date.now();
    if(duel.pending && duel.pending.tick<now)flushTick();
    if(duel.ackMs===null){
        if(Date.now()-duel.spawnMs>readyTimeoutMs){
            say("Départ annulé · vérifie CinnaClickHit et vise le buddy pendant le décompte.");
            finish(true);
        }
        return;
    }
    if(duel.attemptTick!==null && (syncStatus()==="late" || syncStatus()==="early")){
        say("Départ hors délai · essai exclu. Accroupis-toi à nouveau pour relancer.");
        finish(true);return;
    }
    if(Date.now()>=duel.startMs+durationMs){finish(false);return;}
    for(const p of [pilot,buddy]){
        const health=p.getComponent("minecraft:health");
        if(health.currentValue<=10)health.resetToMaxValue();
    }
    duel.maxPilotDrift=Math.max(duel.maxPilotDrift,distance(pilot.location,duel.pilotOrigin));
    duel.maxBuddyDrift=Math.max(duel.maxBuddyDrift,distance(buddy.location,duel.buddyOrigin));
    attack(now);
}
system.run(()=>{
    try{dim().runCommand("tickingarea add circle 0 120 0 2 cc_bench true");}catch{}
    system.runTimeout(()=>{
        dim().runCommand("fill -6 119 -4 6 119 12 stone");
        dim().runCommand("setworldspawn 0 120 0");
        console.warn("CCBENCH_LINK synced30_v5");
    },60);
});
world.afterEvents.playerSpawn.subscribe(e=>{
    if(!e.initialSpawn || e.player.id===pilot?.id || e.player.id===buddy?.id)return;
    e.player.triggerEvent("cc:duel_stop");
    e.player.sendMessage("First Hit · accroupis-toi une seconde pour lancer un duel de 30 s.");
});
system.afterEvents.scriptEventReceive.subscribe(e=>{
    if(e.sourceType!==ScriptEventSource.Server)return;
    if(e.id==="cc:link")connect(Number(e.message));
    if(e.id==="cc:smoke" && !duel && !world.getAllPlayers().length)begin(null);
});
system.runInterval(()=>{
    if(!ready)return;
    try{tick();}catch(error){
        console.warn("CCBENCH_ERROR "+error);
        if(duel)finish(true);
    }
},1);
