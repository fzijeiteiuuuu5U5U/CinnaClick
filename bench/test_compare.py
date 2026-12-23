import csv
import http.client
import json
import unittest
from collections import Counter
from pathlib import Path
from tempfile import TemporaryDirectory
from compare import profile, matching_span, trial, render, smart_profile
from exchanges import replay, first_contact, verify_duel
from sight import held_profile, sight_time
from bridge import start_bridge, clock_ms

class Attribution(unittest.TestCase):
    def setUp(self):
        self.round={"startMs":5000,"endMs":5950}
        self.span={"start":4500,"end":6000,"clicks":[4980,5060],"gaps":[],
                   "settings":{"perfect_hit":"1","anticipate":"1","first_hit":"1",
                               "cps_min":"13","cps_max":"17","slot":"1"}}
    def test_settings(self):
        self.assertIn("Ouverture assistée · 460 ms",profile(self.round,[self.span]))
        self.span["settings"]["cps_limit"]="8"
        self.assertIn("plafond 8 CPS",profile(self.round,[self.span]))
        self.span["settings"]["cps_limit"]="0"
        self.assertNotIn("plafond",profile(self.round,[self.span]))
        self.span["settings"]["first_hit"]="0"
        self.assertIn("Ouverture standard",profile(self.round,[self.span]))
    def test_uncertain(self):
        for change in ({"start":5100},{"end":5800},{"clicks":[5050]},{"gaps":[5100]}):
            self.assertIn("non vérifié",profile(self.round,[dict(self.span,**change)]))
        self.assertIn("non vérifié",profile(self.round,[self.span,self.span]))

    def test_continuous(self):
        self.span["clicks"]=[5060]
        self.assertIs(matching_span(self.round,[self.span],True),self.span)
        self.span["gaps"]=[5120]
        self.assertIsNone(matching_span(self.round,[self.span],True))


class Scoring(unittest.TestCase):
    def test_original_sequence(self):
        hits=[]
        for t in range(0,600,10):
            hits.extend([dict(tick=t,given=0,taken=1),dict(tick=t+1,given=1,taken=0)])
        hits.append(dict(tick=600,given=0,taken=1))
        end=dict(you=60,buddy=61,startTick=200,endTick=801)
        result=replay(hits,end)
        self.assertEqual(Counter(x.kind for x in result),{"buddy":60,"partial":1})
        self.assertEqual(first_contact(hits),"buddy")
        self.assertTrue(all(x.you==x.buddy+1 for x in result[:-1]))

    def test_boundary_and_trade(self):
        rows=[dict(tick=t,given=int(side!="buddy"),taken=int(side!="you"))
              for t,side in [(0,"tie"),(10,"you"),(15,"buddy"),(28,"buddy"),(34,"you")]]
        end=dict(startTick=200,endTick=800,hitTicks=5,opening="tie",
                 counts=dict(you=1,buddy=0,tie=1,soloBuddy=1,soloYou=1,partial=0))
        self.assertEqual([x.kind for x in replay(rows,end)],["tie","you","soloBuddy","soloYou"])
        with self.assertRaises(ValueError):
            replay(rows[:-1],end)
        with self.assertRaises(ValueError):
            replay(rows,dict(end,opening="buddy"))

    def test_no_hits(self):
        self.assertEqual(replay([],dict(startTick=0,endTick=600,hitTicks=0,counts={})),[])
        self.assertIsNone(first_contact([]))

class SyncedDuels(unittest.TestCase):
    def setUp(self):
        self.span=dict(start=100,end=33000,settings=dict(cps_min="13",cps_max="17",
                       first_hit="1",perfect_hit="1",anticipate="1",slot="1"),
                       gaps=[],clicks=[960,1020,1060],firstClicks=[1060],presses=[300],
                       entries=[1050],air=[960,1020])
        self.end=dict(session=17,suite="client",version=4,interrupted=False,spawnMs=1000,
                      startMs=1050,endMs=31050,startTick=100,seenMs=1050,
                      ackMs=1065,ackTick=100,attemptMs=1115,attemptTick=101,
                      beforeAttemptMs=1065,referenceMs=33,sync="ok",opening="tie",
                      hitTicks=4,windowTicks=10,
                      you=dict(hits=3,previous=22,onTime=1,late=1,early=0),
                      buddy=dict(hits=3,previous=22,onTime=1,late=1,early=0))
        self.rows=[dict(session=17,tick=t,ms=1065+50*t,given=g,taken=b)
                   for t,g,b in [(1,1,1),(11,1,0),(12,0,1),(22,1,1)]]

    def test_sight_and_fallback(self):
        sample=dict(hit=2,ms=1060,entry=1050)
        self.assertEqual(sight_time(sample,1000,1070),1050)
        log=[500,1,1,990,8,1,0,0,2,1050,8,1,0,0,3,1060,1,1,0,0]
        self.assertEqual(sight_time(dict(log=log,ms=1060),1000,1070),1050)
        for data in (dict(sample,ms=1090),dict(sample,entry=990),
                     dict(ms=1060,log=log[:-1]),dict(ms=1060,log=[500,0]+log[2:])):
            self.assertIsNone(sight_time(data,1000,1070))

    def test_intervals_and_integrity(self):
        stats=verify_duel(self.rows,self.end)
        self.assertEqual(stats["you"]["onTime"],1)
        self.assertEqual(stats["buddy"]["late"],1)
        for change in (dict(opening="buddy"),dict(hitTicks=3),dict(attemptMs=1070),
                       dict(beforeAttemptMs=1083),dict(ackMs=1116),dict(attemptMs=1144),
                       dict(you=dict(self.end["you"],onTime=2))):
            with self.assertRaises(ValueError):
                verify_duel(self.rows,dict(self.end,**change))

    def test_v5_clocks(self):
        end=dict(self.end,version=5,heldMs=960,readMs=1052)
        verify_duel(self.rows,end)
        self.assertEqual(trial(end,self.rows,self.span)[0],"Comparable")
        for change in (dict(heldMs=1001),dict(heldMs=700),dict(readMs=1049),
                       dict(readMs=1066),dict(referenceMs=50),dict(endMs=31049)):
            with self.assertRaises(ValueError):
                verify_duel(self.rows,dict(end,**change))
        self.assertEqual(trial(dict(end,heldMs=950),self.rows,self.span)[0],"Maintien non confirmé")
        late=dict(end,sync="late",interrupted=True)
        self.assertEqual(trial(late,self.rows,self.span)[0],"Tick de départ manqué")

    def test_hold_integrity(self):
        with TemporaryDirectory() as temp:
            path=Path(temp)/"CinnaClick-1.csv"
            header="utc_ms;run;slot;event;phase;cps_min;first_hit;smart_clicking;perfect_hit;anticipate\n"
            one="850;1;1;left_repeat;0;13;1;1;1;1\n"
            two=one.replace("850","920")
            for rows in (one,one+two.replace("left_repeat","left_press"),
                         one+two.replace(";0;13",";1;13"),one+two.replace(";1;1;left",";2;1;left"),
                         one+two+"960;1;1;stop;0;13;1;1;1;1\n",one+two.rstrip()):
                path.write_text(header+rows)
                self.assertIsNone(held_profile(path,100,1000))
            path.write_text(header+one+two)
            self.assertIsNone(held_profile(path,100,1200))
            self.assertEqual(held_profile(path,100,1000)["held"],920)

    def test_limit_with_release(self):
        with TemporaryDirectory() as temp:
            path=Path(temp)/"CinnaClick-1.csv"
            h="utc_ms;run;slot;event;phase;cps_min;first_hit;smart_clicking;perfect_hit;anticipate;cps_limit\n"
            a="200;1;1;left_repeat;0;13;1;1;1;1;4\n"
            b=a.replace("200","920")
            drop=a.replace("200","600").replace("left_repeat","cps_limited")
            path.write_text(h+a+drop)
            self.assertIsNone(held_profile(path,100,1000))
            path.write_text(h+a+drop+b)
            self.assertEqual(held_profile(path,100,1000)["held"],920)
            path.write_text(h+a+drop.replace("cps_limited","hold_release")+b)
            self.assertIsNone(held_profile(path,100,1000))

    def test_local_link(self):
        with TemporaryDirectory() as temp:
            root=Path(temp)
            logs=root/"CinnaClick"/"Combats"
            mods=root/"Cinnabar"/"mods"
            logs.mkdir(parents=True)
            mods.mkdir(parents=True)
            server=start_bridge(root)
            try:
                self.assertEqual(server.server_address[0],"127.0.0.1")
                def get(path):
                    conn=http.client.HTTPConnection(*server.server_address,timeout=2)
                    try:
                        conn.request("GET",path)
                        reply=conn.getresponse()
                        self.assertEqual(reply.status,200)
                        return json.loads(reply.read())
                    finally:
                        conn.close()
                self.assertEqual(get("/ready")["version"],5)
                for first in (0,1):
                    stamp=clock_ms()
                    session=stamp-2900
                    (logs/"CinnaClick-test.csv").write_text(
                        "utc_ms;run;slot;event;phase;cps_min;first_hit;smart_clicking;perfect_hit;anticipate\n"
                        f"{stamp-80};1;1;left_repeat;0;13;{first};1;1;1\n"
                        f"{stamp-15};1;1;left_repeat;0;13;{first};1;1;1\n")
                    signal=get(f"/client/hold/{session}/{stamp}")
                    self.assertEqual(signal,dict(session=session,held=stamp-15,first=bool(first),
                                                 smart=True,perfect=True,lead=True))
                    seen=clock_ms()
                    (mods/"CinnaClickHit.settings.json").write_text(json.dumps(dict(hit=2,ms=seen,entry=seen)))
                    result=get(f"/client/sight/{session}/{stamp}")
                    self.assertEqual(result["seen"],seen)
                    self.assertGreaterEqual(result["read"],seen)
            finally:
                server.shutdown()
                server.server_close()

    def test_profiles(self):
        self.assertEqual(trial(self.end,self.rows,self.span),("Comparable",1050,1060,1))
        self.span["settings"]["first_hit"]="0"
        self.span["firstClicks"]=[]
        self.assertEqual(trial(self.end,self.rows,self.span),("Comparable",1050,1060,0))
        self.assertIn("Ouverture standard · 460 ms",profile(self.end,[self.span],True))

    def test_drag_pause_and_release(self):
        cfg=dict(self.span["settings"],drag_click="1",drag_peak="36",drag_length="6",drag_pause_ms="250")
        drag=dict(self.span,air=[800,830],clicks=[800,830,1060],settings=cfg)
        end=dict(self.end,version=5,heldMs=830)
        self.assertIn("Drag Click · pic 36 CPS · 6 clics · pause 250 ms",profile(end,[drag],True))
        self.assertEqual(trial(end,self.rows,drag)[0],"Comparable")
        self.assertEqual(trial(end,self.rows,dict(drag,releases=[900]))[0],"Maintien non confirmé")
        self.assertEqual(trial(end,self.rows,dict(drag,settings=self.span["settings"]))[0],"Maintien non confirmé")

    def test_smart_profiles(self):
        baseline=self.span["settings"]
        smart=dict(baseline,smart_clicking="1",smart_chance="100",smart_start_min="2",
                   smart_start_max="3",smart_end_min="9",smart_end_max="10",
                   smart_duration_min="10",smart_duration_max="10",smart_hurttime="0")
        self.assertEqual(smart_profile(baseline),"Smart OFF")
        self.assertIn("Smart ON · 100 %",smart_profile(smart))
        self.assertNotEqual(smart_profile(smart),smart_profile(dict(smart,smart_end_min="8")))

    def test_ineligible(self):
        for change in (dict(version=3),dict(interrupted=True),dict(suite="smoke"),
                       dict(sync="early"),dict(sync="late"),dict(sync="missing")):
            self.assertNotEqual(trial(dict(self.end,**change),self.rows,self.span)[0],"Comparable")
        for change in (dict(presses=[1040]),dict(air=[]),dict(entries=[1100]),dict(clicks=[960,1300])):
            self.assertNotEqual(trial(self.end,self.rows,dict(self.span,**change))[0],"Comparable")
        self.assertIsNone(matching_span(self.end,[dict(self.span,gaps=[1030])],True))

    def test_report_groups_by_settings(self):
        with TemporaryDirectory() as temp:
            root=Path(temp)
            settings=self.span["settings"]
            with (root/"trades.jsonl").open("w") as trades, (root/"CinnaClick-test.csv").open("w",newline="") as log:
                writer=csv.DictWriter(log,fieldnames=["utc_ms","run","event","phase",*settings],delimiter=";")
                writer.writeheader()
                for i,(mode,perfect,sync) in enumerate([("1","1","ok"),("0","1","ok"),
                                                        ("1","0","ok"),("0","1","late")]):
                    offset=40000*i
                    for row in self.rows+[self.end]:
                        event={key:value+offset if key=="ms" or key.endswith("Ms") and key!="referenceMs"
                               else value for key,value in row.items()}
                        event["session"]=i
                        event["type"]="hit" if "tick" in row else "end"
                        if event["type"]=="end":
                            event["sync"]=sync
                            if sync=="late":
                                event["attemptMs"]=offset+1150
                        trades.write(json.dumps(event)+"\n")
                    for t,tag in [(100,"start"),(300,"left_press"),(960,"left_repeat"),
                                  (1020,"left_repeat"),(1050,"player_entry"),
                                  (1060,"left_first" if mode=="1" else "left_repeat"),(33000,"stop")]:
                        writer.writerow(dict(settings,run=i,event=tag,utc_ms=offset+t,
                                             first_hit=mode,perfect_hit=perfect,phase=int(t>=1050)))
            html=render(root,root).read_text(encoding="utf-8")
            comparison=html.split("<h2>Comparaison des ouvertures</h2>")[1].split("</table>")[0]
            self.assertNotIn("Score indisponible",html)
            self.assertIn("Signal tardif",html)
            self.assertEqual(comparison.count("460 ms"),2)
            self.assertEqual(comparison.count("Perfect Hit OFF"),1)
            self.assertEqual(comparison.count("0/1 · 0,0 %"),3)
            self.assertNotIn("0/2",comparison)

if __name__=="__main__":unittest.main()
