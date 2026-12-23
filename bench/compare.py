"""Compare authoritative server openings with the client setting active at contact."""
import argparse
import csv
import json
import os
from collections import Counter, defaultdict
from datetime import datetime
from html import escape
from pathlib import Path
from exchanges import first_contact, verify_duel, WINDOW_TICKS

def runs(directory, earliest, latest):
    spans=[]
    for path in directory.glob("CinnaClick-*.csv"):
        with path.open(encoding="utf-8-sig",newline="") as src:
            reader=csv.DictReader(src,delimiter=";")
            if "first_hit" not in (reader.fieldnames or []): continue
            periods={}
            for e in reader:
                if not e.get("first_hit") or not e["utc_ms"].isdigit(): continue
                t=int(e["utc_ms"])
                if t>latest+2000: continue
                key=e["run"]
                if e["event"]=="start":
                    periods[key]={"start":t,"end":float("inf"),"settings":e,"clicks":[],"gaps":[],
                                  "firstClicks":[],"entries":[],"presses":[],"air":[],"filtered":[],"releases":[]}
                p=periods.get(key)
                if p is None: continue
                if e["event"]=="stop": p["end"]=t
                elif e["event"]=="gap": p["gaps"].append(t)
                elif e["event"]=="player_entry":p["entries"].append(t)
                elif e["event"]=="smart_filtered":p["filtered"].append(t)
                elif e["event"] in ("drag_release","hold_release"):p["releases"].append(t)
                elif e["event"].startswith("left_") and t>=earliest-1000:
                    p["clicks"].append(t)
                    if e["event"]=="left_first":p["firstClicks"].append(t)
                    if e["event"]=="left_press":p["presses"].append(t)
                    if e["phase"]=="0":p["air"].append(t)
            spans.extend(periods.values())
    return spans

def matching_span(r,spans,continuous=False):
    start,end=r.get("spawnMs",r["startMs"]),r["endMs"]
    matched=[p for p in spans if p["start"]<=start and p["end"]>=end
             and not any(start<=g<=end for g in p["gaps"])
             and (continuous or any(start-200<=t<=start for t in p["clicks"]))
             and any(start<=t<=end for t in p["clicks"])]
    return matched[0] if len(matched)==1 else None

def smart_profile(s):
    if s.get("smart_clicking")!="1":return "Smart OFF"
    adaptive=" · adaptatif" if s.get("smart_hurttime")=="1" else ""
    def bounds(name):
        return "–".join(s.get("smart_"+name+"_"+k,"?") for k in ("min","max"))
    return f"Smart ON · {s.get('smart_chance','?')} % · {bounds('start')} / {bounds('end')} · max {bounds('duration')}{adaptive}"

def click_profile(s):
    limit=s.get("cps_limit")
    suffix=f" · plafond {limit} CPS" if limit and limit!="0" else ""
    if s.get("drag_click")=="1":
        return f"Drag Click · pic {s['drag_peak']} CPS · {s['drag_length']} clics · pause {s['drag_pause_ms']} ms"+suffix
    return f"Classique · {s['cps_min']}–{s['cps_max']} CPS"+suffix

def profile(r,spans,continuous=False):
    span=matching_span(r,spans,continuous)
    if span is None:return "Réglage non vérifié"
    s=span["settings"]
    ph="Perfect Hit OFF" if s["perfect_hit"]=="0" else ("460 ms" if s["anticipate"]=="1" else "Perfect Hit sans anticipation")
    opening="assistée" if s["first_hit"]=="1" else "standard"
    return f"Ouverture {opening} · {ph} · {click_profile(s)} · case {s['slot']} · {smart_profile(s)}"

def trial(end, hits, span):
    """Keep opening eligibility independent of all later damage intervals."""
    origin=end.get("spawnMs",end["startMs"])
    cutoff=end["endMs"]
    sight=end.get("seenMs")
    if span and sight is None:
        sight=next((t for t in span["entries"] if origin<=t<cutoff),None)
    held=False
    click=None
    advanced=None
    if span:
        advanced=sum(origin<=t<cutoff for t in span["firstClicks"])
        if sight is not None:
            click=next((t for t in span["clicks"] if sight<=t<cutoff),None)
            cfg=span["settings"]
            period=int(cfg["drag_pause_ms"]) if cfg.get("drag_click")=="1" else 1000/max(1,int(cfg["cps_min"]))
            recent_air=any(sight-period-50<=t<sight for t in span["air"])
            held=(recent_air and click is not None and click-sight<=period+50
                  and not any(origin<=t<=click for t in span["presses"])
                  and not any(end.get("heldMs",origin)<=t<=click for t in span.get("releases",[]))
                  and any(origin-period-50<=t<origin for t in span["clicks"]))
    status="Comparable"
    if end.get("version",1)>=5 and end.get("sync") in ("early","late"):
        status="Tick de départ manqué" if end["sync"]=="late" else "Dégâts prématurés"
    elif end["interrupted"]:
        status="Interrompu"
    elif end.get("version",1)<4 or "referenceMs" not in end:
        status="Ancien départ"
    elif end.get("sync")!="ok":
        status={"early":"Dégâts prématurés","late":"Signal tardif","range":"Hors portée"}.get(end.get("sync"),"Signal absent")
    elif not hits:
        status="Aucun dégât"
    elif end["suite"]!="client":
        status="Simulation"
    elif not span:
        status="Profil non vérifié"
    elif not held or (end.get("version",1)>=5 and end.get("heldMs") not in span["air"]):
        status="Maintien non confirmé"
    elif sight not in span["entries"]:
        status="Acquisition non confirmée"
    return status,sight,click,advanced


def fraction(num,den):
    return f"{num}/{den} · {100*num/den:.1f} %".replace(".",",") if den else "—"


def render(root,directory):
    def entries(name):
        source=root/name
        if not source.exists():return []
        # A concurrent append can leave a partial last line in this snapshot.
        lines=source.read_bytes().split(b"\n")[:-1]
        return [json.loads(line) for line in lines if line.strip()]
    rounds=entries("rounds.jsonl")
    ticks=defaultdict(list)
    ends=[]
    for event in entries("trades.jsonl"):
        if event["type"]=="hit":ticks[event["session"]].append(event)
        elif event["type"]=="end":ends.append(event)
    live=[r for r in rounds+ends if r["suite"]=="client"]
    spans=runs(directory,min(r.get("spawnMs",r["startMs"]) for r in live),max(r["endMs"] for r in live)) if live else []
    groups=defaultdict(Counter)
    details=[]
    for r in rounds:
        label=profile(r,spans) if r["suite"]=="client" else "Contrôle serveur · deux joueurs simulés"
        label+=" · "+("sans recul" if r.get("knockback")=="off" else "recul standard")
        groups[label][r["result"]]+=1
        details.append((r["session"],r["ordinal"],label,r["botDelay"],r["given"],r["taken"],r["result"]))
    def table(headers,rows):
        cells=lambda values,tag:"".join(f"<{tag}>{escape(str(v)) if v is not None else '—'}</{tag}>" for v in values)
        return '<div class="scroll"><table><tr>'+cells(headers,"th")+"</tr>"+"".join("<tr>"+cells(row,"td")+"</tr>" for row in rows)+"</table></div>"
    summary=[]
    for label,c in sorted(groups.items()):
        decided=c["win"]+c["loss"]
        summary.append((label,c["win"],c["loss"],c["tie"],c["empty"],c["interrupted"],f"{100*c['win']/decided:.1f} %" if decided else "—"))
    html="""<!doctype html><html lang="fr"><meta charset="utf-8">
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <title>First Hit · Bedrock</title><style>
    *{box-sizing:border-box}body{font:15px/1.5 system-ui;background:#0f151f;color:#edf3f7;
    margin:32px auto;padding:0 3vw;max-width:1380px;font-variant-numeric:tabular-nums}
    h1{font-size:30px;margin:6px 0}h2{font-size:20px;margin-top:24px}
    p,small{color:#b4c4d7;max-width:95ch}summary{cursor:pointer;color:#86e1c9}
    details{border-bottom:1px solid #29374a;padding:14px 0}
    .scroll{overflow:auto;margin:14px 0 22px}table{border-collapse:collapse;width:100%;background:#17202e}
    td,th{padding:10px 14px;text-align:left;border-bottom:1px solid #2e3c50}
    th{color:#99afc9;font-weight:500;white-space:nowrap}td{white-space:nowrap}
    tr:hover{background:#1d2b3c}.summary{display:flex;flex-wrap:wrap;gap:12px;margin:20px 0}
    .summary div{flex:1;background:#17202e;padding:16px;min-width:170px;border-radius:8px}
    strong{display:block;color:#85e6c6;font-size:26px}.warning{color:#ffcb88}
    </style><h1>First Hit · Bedrock</h1>"""
    names={"you":"Toi","buddy":"Buddy","tie":"Égalité",None:"Aucun dégât"}
    openings=[]
    windows=[]
    histories=[]
    cohorts=defaultdict(Counter)
    for end in reversed(ends):
        session=end["session"]
        stamp=datetime.fromtimestamp(end["startMs"]/1000).strftime("%d/%m · %H:%M:%S")
        client=end["suite"]=="client"
        span=matching_span(end,spans,continuous=True) if client else None
        label=profile(end,spans,continuous=True) if client else "Contrôle serveur"
        hits=ticks[session]
        try:
            stats=verify_duel(hits,end)
        except (ValueError,TypeError,KeyError) as error:
            html+=f'<p class="warning">{stamp} · {escape(str(error))}. Score indisponible.</p>'
            continue
        status,sight,click,advanced=trial(end,hits,span)
        filtered=sum(end["startMs"]<=t<end["endMs"] for t in span["filtered"]) if span else None
        winner=first_contact(hits)
        def elapsed(t):
            return f"{t-sight} ms" if t is not None and sight is not None else "—"
        def first_hit(field):
            return elapsed(next((h.get(field+"Ms",h["ms"]) for h in hits if h["tick"]>=0 and h[field]),None))
        def recovery(side):
            return fraction(side["onTime"],side["onTime"]+side["early"]+side["late"])
        if not openings:
            seconds=(end["endMs"]-end["startMs"])/1000
            html+=f"<p>{stamp} · {escape(label)} · {seconds:g} s · {status}</p>"
            metrics=[("Premier dégât",names[winner]),("Visée → clic",elapsed(click)),
                     ("Coups · toi / buddy",f"{stats['you']['hits']} / {stats['buddy']['hits']}"),
                     ("Tes reprises à 10 ticks",recovery(stats["you"]))]
            html+='<div class="summary">'+"".join(
                f"<div>{name}<strong>{value}</strong></div>" for name,value in metrics)+"</div>"
            if advanced==0 and span and span["settings"]["first_hit"]=="1":
                html+='<p>Le journal ne signale aucune avance spécifique à l’ouverture pendant ce duel.</p>'
        if status=="Comparable":
            s=span["settings"]
            config=(click_profile(s),s["slot"],s["perfect_hit"],
                    s["anticipate"] if s["perfect_hit"]=="1" else "0",end["referenceMs"],smart_profile(s),end["version"])
            group=cohorts[config,s["first_hit"]]
            group[winner]+=1
            group["assists"]+=advanced
        openings.append((stamp,label,status,names[winner],advanced,filtered,elapsed(click),first_hit("given"),first_hit("taken")))
        for side,values in stats.items():
            windows.append((stamp,names[side],values["hits"],recovery(values),values["late"],values["early"]))
        detail=[]
        previous=[None,None]
        for h in hits:
            if h["tick"]<0:continue
            gaps=[]
            for index,field in enumerate(("given","taken")):
                gaps.append(h["tick"]-previous[index] if h[field] and previous[index] is not None else None)
                if h[field]:previous[index]=h["tick"]
            detail.append((h["tick"],h["given"],h["taken"],*gaps))
        history=f"<details><summary>{stamp} · {escape(label)} · {status}</summary>"
        if end.get("seenMs") is not None:
            history+=f"<p>Apparition → cible en visée {sight-end['spawnMs']} ms · Signal reçu après {elapsed(end.get('ackMs'))} · Première tentative du buddy après {elapsed(end.get('attemptMs'))}.</p>"
            if end.get("version",1)>=5:
                history+=f"<p>Dernière répétition confirmée {end['spawnMs']-end['heldMs']} ms avant l’apparition · Lecture du signal en {end['readMs']-sight} ms · Transmission à Bedrock en {end['ackMs']-end['readMs']} ms · Tick précédent à {elapsed(end.get('beforeAttemptMs'))}.</p>"
        elif end.get("version",1)<4:
            history+="<p>Ancien départ sans synchronisation. Les délais de ces duels sont reconstruits à partir du journal de CinnaClick. Un délai négatif indique un dégât avant la détection de la cible.</p>"
        history+=table(("Tick","Coups infligés","Coups reçus","Ton intervalle (ticks)","Intervalle du buddy (ticks)"),detail)
        histories.append(history+"</details>")
    html+="""<h2>Premier contact · First Hit</h2>
    <p>Un duel fournit une seule ouverture. Deux dégâts au même tick donnent une égalité. Les délais partent de la détection du buddy sous le viseur. La colonne « Avancés » compte les clics avancés à l’ouverture. Depuis CinnaClick 1.7.1, cette aide est intégrée à Perfect Hit. Les anciens journaux conservent leurs réglages.</p>
    <p>Le buddy vise le premier tick à partir de +33 ms. Si le serveur rate ce tick ou dépasse +93 ms, le départ est exclu de la comparaison. Les temps de dégâts correspondent aux événements reçus par le serveur.</p>"""
    html+=table(("Début","Réglages","Départ","Premier dégât","Avancés","Filtrés","Clic","Ton dégât","Dégât du buddy"),openings) if openings else "<p>En attente du premier duel.</p>"
    html+="<h2>Comparaison des ouvertures</h2>"
    groups=[]
    for config in dict.fromkeys(key[0] for key in cohorts):
        pattern,slot,ph,lead,delay,smart,version=config
        timing="460 ms" if lead=="1" else "sans anticipation" if ph=="1" else "Perfect Hit OFF"
        settings=f"v{version} · {timing} · {pattern} · case {slot} · buddy +{delay} ms · {smart}"
        for mode in ("1","0"):
            group=cohorts[config,mode]
            total=group["you"]+group["buddy"]+group["tie"]
            if total:
                groups.append((settings,"Assistée" if mode=="1" else "Standard",total,group["you"],group["buddy"],group["tie"],group["assists"],fraction(group["you"],total)))
    html+=table(("Profil","Ouverture","Duels","Toi","Buddy","Égalités","Avancés","Ouvertures gagnées"),groups) if groups else "<p>En attente de duels synchronisés avec maintien confirmé.</p>"
    html+="""<p>Seuls les duels complets avec un départ synchronisé, un profil vérifié et des clics pendant le décompte entrent dans cette comparaison. Le taux inclut les égalités. La v5 vérifie le maintien avant de montrer la cible. Les versions, les profils Smart Clicking, Perfect Hit, les CPS et les cases sont comparés séparément.</p>
    <h2>Combat continu · fenêtres d’invulnérabilité estimées</h2>
    <p>Après un dégât, on compte les ticks jusqu’au prochain dégât infligé par le même joueur. La référence à main nue est de 10 ticks. Une reprise tardive peut aussi venir d’un clic manqué. Le dernier coup de chaque joueur reste sans intervalle mesurable.</p>"""
    html+=table(("Début","Joueur","Coups","À 10 ticks","Plus de 10","Moins de 10"),windows)
    html+="<h2>Détail par tick</h2>"+"".join(histories)
    html+='<details><summary>Historique des essais par manches</summary>'
    html+="<h2>Archives · anciennes manches</h2><p>Dans les manches, un échange au même tick comptait comme égalité. Le taux portait sur les manches décidées.</p>"
    html+=table(("Série","Gagnées","Perdues","Égalités","Sans dégât","Interrompues","Gagnées / décidées"),summary)
    html+="<h2>Manches</h2>"+table(("Série horodatée","Manche","Profil","Délai du bot (ticks)","Tick infligé","Tick reçu","Verdict"),details)
    html+="</details></html>"
    destination=root/"resultats.html"
    temp=destination.with_suffix(".tmp")
    temp.write_text(html,encoding="utf-8")
    temp.replace(destination)
    return destination

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("server",type=Path)
    parser.add_argument("--open",action="store_true")
    args=parser.parse_args()
    output=render(args.server,Path(os.environ["LOCALAPPDATA"])/"CinnaClick"/"Combats")
    if args.open:os.startfile(output)
    print(output)
