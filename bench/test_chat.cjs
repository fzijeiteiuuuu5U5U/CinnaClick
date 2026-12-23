// Real scripts, local clock, mocked entities. BDS exercises the actual GameTest API.
const assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),vm=require("node:vm");
const scripts=path.join(__dirname,"pack/scripts");
const score=fs.readFileSync(path.join(scripts,"exchanges.js"),"utf8").replace(/^export /gm,"");
const source=score+"\n"+fs.readFileSync(path.join(scripts,"main.js"),"utf8").replace(/^import .*;$/gm,"");
const pump=()=>new Promise(resolve=>setImmediate(resolve));
async function run(test){
    let tick,hurt,ready,buddy,command,arm;
    const messages=[],records=[],attempts=[];
    const arena={id:"overworld",runCommand(){}};
    function player(id){
        return {id,isValid:true,isSneaking:true,dimension:arena,location:{x:0,y:0,z:0},placements:0,
            teleport(p){this.location=p;this.placements++;},clearVelocity(){},triggerEvent(){},
            getComponent(){return {resetToMaxValue(){},currentValue:20};},
            disconnect(){this.isValid=false;},sendMessage(message){messages.push(message);},
            attackEntity(target){attempts.push(system.currentTick);}};
    }
    const human=player("human");
    const system={currentTick:0,run:f=>f(),runTimeout:f=>{ready=f;},runInterval:f=>{tick=f;},
        afterEvents:{scriptEventReceive:{subscribe:f=>{command=f;}}}};
    const world={getDimension:()=>arena,getAllPlayers:()=>[human],afterEvents:{
        entityHurt:{subscribe:f=>{hurt=f;}},playerSpawn:{subscribe(){}}}};
    const now=()=>1700000000000+system.currentTick*50;
    const pending={};
    const response=data=>({status:200,body:JSON.stringify(data)});
    const http={get(url){
        const path=new URL(url);
        assert.equal(path.hostname,"127.0.0.1");
        if(path.pathname==="/ready")return Promise.resolve(response({version:5}));
        const [,suite,kind,session]=path.pathname.split("/");
        assert.equal(suite,"client");
        return new Promise(resolve=>pending[kind]=data=>resolve(response({session:Number(session),...data})));
    }};
    vm.runInNewContext(source,{world,system,http,ScriptEventSource:{Server:"Server"},GameMode:{Survival:0},
        spawnSimulatedPlayer:()=>(buddy=player("buddy")),Date:{now},
        console:{warn(line){
            if(line.startsWith("CCTRADE "))records.push(JSON.parse(line.slice(8)));
            if(line.startsWith("CCARM "))arm=line.split(" ")[1];
            if(line.startsWith("CCBENCH_ERROR"))throw Error(line);
        }}});
    ready();
    command({id:"cc:link",sourceType:"Server",message:"50401"});
    await pump();
    function until(n){while(system.currentTick<n){++system.currentTick;tick();}}
    function hit(a,b){hurt({damage:1,damageSource:{cause:"entityAttack",damagingEntity:a},hurtEntity:b});}
    until(79);
    assert.equal(buddy,undefined);
    if(test==="nohold"){
        human.isSneaking=false;until(181);
        assert.equal(buddy,undefined);assert.equal(attempts.length,0);
        assert.match(messages.at(-1),/annulé/);
        pending.hold({held:now()});await pump();until(190);
        assert.equal(buddy,undefined);
        return;
    }
    if(test==="waithold"){
        until(90);assert.equal(buddy,undefined);
        pending.hold({held:now()-80});await pump();until(91);
        assert.equal(buddy.isValid,true);assert.equal(attempts.length,0);
        return;
    }
    pending.hold({held:now()-70,first:true,smart:true,perfect:true,lead:true});
    await pump();
    until(80);
    human.isSneaking=false;
    const spawn=now();
    command({id:"cc:ready",sourceType:"Server",message:arm+" "+spawn});
    until(86);
    assert.equal(attempts.length,0);
    if(["timeout","stale","wrong"].includes(test)){
        if(test==="stale")pending.sight({seen:spawn-1,read:now()});
        if(test==="wrong")pending.sight({session:Number(arm)-1,seen:now(),read:now()});
        await pump();
        until(140);
        assert.equal(attempts.length,0);
        assert.equal(buddy.isValid,false);
        assert.match(messages.at(-1),/annulé/);
        return;
    }
    if(test==="early")hit(human,buddy);
    until(87);
    const lag={late:95,missed:83,ontime:82}[test]??15;
    const sight=now()-lag;
    pending.sight({seen:sight,read:sight+2});await pump();
    if(test==="you")hit(human,buddy);
    if(lag<33)assert.equal(attempts.length,0);
    until(88);
    if(["early","late","missed"].includes(test)){
        until(90);
        const end=records.at(-1);
        assert.equal(end.sync,test==="early"?"early":"late");
        assert.equal(end.interrupted,true);assert.equal(attempts.length,1);
        assert.equal(buddy.isValid,false);assert.ok(end.endMs-end.startMs<500);
        return;
    }
    assert.deepEqual(attempts,lag>=33?[87,88]:[88]);
    hit(buddy,human);
    if(test==="tie")hit(human,buddy);
    if(test==="buddy"){until(89);hit(human,buddy);}
    until(98);hit(buddy,human);hit(human,buddy);
    until(109);hit(buddy,human);hit(human,buddy);
    until(689);
    const end=records.at(-1);
    assert.equal(end.type,"end");
    assert.equal(end.endMs-end.startMs,30000);
    assert.equal(end.interrupted,false);
    assert.equal(end.sync,"ok");assert.equal(end.version,5);
    assert.equal(end.readMs,sight+2);
    assert.equal(end.heldMs,spawn-120);
    if(end.sync==="ok")assert.equal(end.opening,test==="ontime"?"buddy":test);
    assert.equal(end.buddy.onTime,1);
    assert.equal(end.buddy.late,1);
    assert.equal(human.placements,1);assert.equal(buddy.placements,1);
    assert.equal(buddy.isValid,false);
    assert.equal(messages.filter(m=>m.startsWith("Premier dégât")).length,1);
    assert.equal(messages.filter(m=>m.startsWith("Top")).length,1);
    assert.match(messages.at(-1),/Fin des 30 s/);
}
(async()=>{
    for(const test of ["you","buddy","tie","timeout","late","early","missed","ontime","nohold","waithold","stale","wrong"])await run(test);
    console.log("12 scenarios verified: hold, direct sync, deadlines, session isolation, results and chat.");
})().catch(err=>{console.error(err);process.exitCode=1;});
