//! Times are the first observation on the client. A hurt has no attacker ID.
use super::player_state::{self as ps, CombatKind};
use std::collections::VecDeque;
use std::fmt::Write;

#[derive(Default)]
pub struct Feed {
    last_pvp: Option<u64>,
    sight: Option<(super::Target, u64)>,
    // At most the current four-event batch, scoped to an exact actor life.
    hurts: Vec<super::Target>,
    boot: u64,
    after: u64,
    ready: bool,
    serial: u64,
    alias: u64,
    targets: VecDeque<(u64, u64, u64, i32, u64, Option<u64>)>,
    rows: VecDeque<[u64; 6]>,
    changed: bool,
    published: u64,
    interrupted: bool,
}

impl Feed {
    fn push(&mut self, now: u64, kind: u64, alias: u64, cm: u64, seq: u64) {
        self.serial += 1;
        if self.rows.len() == 64 {
            self.rows.pop_front();
        }
        self.rows
            .push_back([self.serial, now, kind, alias, cm, seq]);
        self.changed = true;
    }

    fn pause(&mut self, now: u64) {
        self.interrupted = true;
        self.sight = None;
        if self.ready {
            self.push(now, 4, 0, 0, self.after);
        }
        self.ready = false;
        self.targets.clear();
    }

    pub fn poll(&mut self, now: u64, gap: Option<u64>) {
        self.interrupted = false;
        self.hurts.clear();
        if self.boot == 0 {
            self.boot = now;
            // Init may run before the host presents the current world's
            // retained observations. Start draining on the first frame.
            return;
        }
        if gap.is_none_or(|dt| dt > 1000) {
            self.pause(now);
        }
        // The API retains up to 64 events, four per read. Drain pre-existing
        // history without assigning fabricated timestamps to earlier fights.
        let Ok(batch) = ps::read_combat(self.after, 4) else {
            self.pause(now);
            return;
        };
        let previous = self.after;
        if let Some(last) = batch.last() {
            self.after = last.sequence;
        }
        if !self.ready {
            self.ready = batch.len() < 4;
            self.changed |= self.ready;
            return;
        }
        while self
            .rows
            .front()
            .is_some_and(|row| now.saturating_sub(row[1]) > 5000)
        {
            self.rows.pop_front();
        }
        self.targets.retain(|t| now.saturating_sub(t.0) <= 2000);
        if batch.is_empty() {
            return;
        }
        let sequences: Vec<_> = batch.iter().map(|e| e.sequence).collect();
        let lives = match ps::read_combat_lives(&sequences) {
            Ok(lives) if lives.len() == batch.len() => lives,
            _ => {
                self.pause(now);
                return;
            }
        };
        let mut cursor = previous;
        for (e, life) in batch.into_iter().zip(lives) {
            if cursor != 0 && e.sequence != cursor.saturating_add(1) {
                self.interrupted = true;
                self.push(now, 4, 0, 0, e.sequence);
                self.targets.clear();
            }
            cursor = e.sequence;
            if e.local {
                match e.kind {
                    CombatKind::Hurt => self.push(now, 3, 0, 0, e.sequence),
                    CombatKind::Death => {
                        self.interrupted = true;
                        self.push(now, 6, 0, 0, e.sequence);
                        self.last_pvp = None;
                        self.sight = None;
                        self.targets.clear();
                    }
                    _ => {}
                }
                continue;
            }
            if matches!(e.kind, CombatKind::Hurt) {
                if let Some(life) = life {
                    self.hurts.push(super::Target {
                        session: e.session,
                        dimension: e.dimension,
                        id: e.runtime_id,
                        life,
                    });
                }
            }
            // Only keep targets of this client's own admitted attacks, never
            // surrounding spectator damage. Runtime IDs never leave the guest.
            let index = self.targets.iter().position(|t| {
                t.2 == e.session
                    && t.3 == e.dimension
                    && t.4 == e.runtime_id
                    && (t.5 == life || matches!(e.kind, CombatKind::Death))
            });
            match e.kind {
                CombatKind::AttackAdmitted => {
                    let id = if let Some(i) = index {
                        self.targets[i].0 = now;
                        self.targets[i].1
                    } else {
                        self.alias += 1;
                        if self.targets.len() >= 64 {
                            self.targets.pop_front();
                        }
                        self.targets.push_back((
                            now,
                            self.alias,
                            e.session,
                            e.dimension,
                            e.runtime_id,
                            life,
                        ));
                        self.alias
                    };
                    let cm = e.distance.map_or(0, |x| (x * 100.).round() as u64);
                    let opening = e.player && self.can_open(now);
                    if opening {
                        // Attach the first observed ray time only to a matching
                        // admitted attack. Do not retain bystanders or their IDs.
                        if let Some((actor, seen)) = self.sight {
                            if actor.session == e.session
                                && actor.dimension == e.dimension
                                && actor.id == e.runtime_id
                                && Some(actor.life) == life
                                && now.saturating_sub(seen) <= 500
                            {
                                self.push(seen, 8, id, 0, e.sequence);
                            }
                        }
                    }
                    if e.player {
                        self.last_pvp = Some(now);
                        self.sight = None;
                    }
                    self.push(now, if opening { 7 } else { 1 }, id, cm, e.sequence);
                }
                CombatKind::Hurt | CombatKind::Death => {
                    if let Some(i) = index {
                        let id = self.targets[i].1;
                        let dead = matches!(e.kind, CombatKind::Death);
                        self.push(now, if dead { 5 } else { 2 }, id, 0, e.sequence);
                        if dead {
                            if e.player {
                                self.last_pvp = None;
                                self.sight = None;
                            }
                            self.targets.remove(i);
                        }
                    }
                }
                _ => {}
            }
        }
    }

    pub fn just_hurt(&self, target: super::Target) -> bool {
        self.hurts.contains(&target)
    }
    pub fn interrupted(&self) -> bool {
        self.interrupted
    }
    pub fn can_open(&self, now: u64) -> bool {
        self.ready && self.last_pvp.is_none_or(|t| now.saturating_sub(t) >= 3000)
    }
    pub fn see(&mut self, target: Option<super::Target>, now: u64) -> u64 {
        let Some(actor) = target.filter(|_| self.can_open(now)) else {
            self.sight = None;
            return 0;
        };
        if self.sight.is_none_or(|(a, _)| a != actor) {
            self.sight = Some((actor, now));
        }
        self.sight.map_or(0, |(_, start)| start)
    }

    pub fn due(&self, now: u64) -> bool {
        self.changed && now.saturating_sub(self.published) >= 100
    }
    pub fn committed(&mut self, now: u64) {
        self.changed = false;
        self.published = now;
    }
    pub fn append(&self, json: &mut String) {
        let _ = write!(json, r#","log":[{},{}"#, self.boot, self.ready as u8);
        for [serial, ms, kind, target, cm, seq] in &self.rows {
            let _ = write!(json, ",{serial},{ms},{kind},{target},{cm},{seq}");
        }
        json.push_str("]}");
    }
}
