// The reference comes from the repeated unarmed hits on this arena.
// Bedrock exposes damage timestamps, not the target's internal hurt timer.
export const WINDOW_TICKS = 10;

export class DamageWindows {
    constructor(){
        this.previous = null;
        this.hits = 0;
        this.onTime = 0;
        this.late = 0;
        this.early = 0;
    }
    observe(tick, damage){
        if(!damage)return;
        const interval = this.previous===null ? null : tick-this.previous;
        this.hits += damage;
        if(interval!==null){
            if(interval===WINDOW_TICKS)this.onTime++;
            else if(interval>WINDOW_TICKS)this.late++;
            else this.early++;
        }
        this.previous=tick;
        return interval;
    }
}

export function verdict(given,taken){
    if(given && taken)return "tie";
    if(given)return "you";
    if(taken)return "buddy";
    return null;
}
