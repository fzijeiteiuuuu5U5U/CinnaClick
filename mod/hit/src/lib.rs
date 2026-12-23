wit_bindgen::generate!();
mod combat;
use cinnabar::extension::{clock, input, player_state, server_policy, settings};
use std::cell::RefCell;

struct Mod;

// The host exposes a damage tint, not the server's damage cooldown.
const SAMPLE_MS: u64 = 10;
const TICK_MS: u64 = 50;
const FLASH_TICKS: u64 = 10;

#[derive(Clone, Copy, PartialEq, Eq)]
enum Signal {
    Idle = 0,
    Hurt = 1,
    Ready = 2,
    Lead = 3,
    Blocked = 4,
    Unavailable = 5,
}

#[derive(Clone, Copy, PartialEq, Eq)]
struct Target {
    session: u64,
    dimension: i32,
    id: u64,
    life: u64,
}

#[derive(Default)]
struct Observer {
    feed: combat::Feed,
    first_blocked: bool,
    smart_blocked: bool,
    smart: u8,
    player: bool,
    policy_revision: Option<u64>,
    blocked: bool,
    target: Option<Target>,
    was_hurt: bool,
    onset: Option<u64>,
    epoch: u16,
    last_poll: Option<u64>,
    published: Option<(Signal, u16, u64, u64, u64, u8)>,
}

// Compare a one-tick horizontal slowdown with unchanged movement, using the
// presented Bedrock boxes. This is a read-only projection, not Java collision
// simulation. Round both distances to f32 before testing equality, as in Skid.
// 0 = unavailable, 1 = allow, 2 = may filter, 3 = disabled by the server.
fn movement(world: &player_state::WorldObservation, actor: &player_state::Actor) -> u8 {
    let Ok(Some(m)) = player_state::read_motion() else {
        return 0;
    };
    if m.session != world.session || m.dimension != world.dimension {
        return 0;
    }
    let (x, y, z) = world.position;
    let (vx, vy, vz) = m.velocity;
    if ![x, y, z, vx, vy, vz].iter().all(|n| n.is_finite()) {
        return 0;
    }
    let project = |scale: f64| {
        let eye = [
            x as f64 + scale * vx as f64,
            y as f64 + 1.62 + vy as f64,
            z as f64 + scale * vz as f64,
        ];
        let mut nearest = f64::INFINITY;
        for b in &actor.boxes {
            let lo = [b.min.0, b.min.1, b.min.2];
            let hi = [b.max.0, b.max.1, b.max.2];
            let mut sq = 0.0;
            for i in 0..3 {
                if !lo[i].is_finite() || !hi[i].is_finite() || lo[i] > hi[i] {
                    return f32::NAN;
                }
                let delta = eye[i].clamp(lo[i] as f64, hi[i] as f64) - eye[i];
                sq += delta * delta;
            }
            nearest = nearest.min(sq);
        }
        nearest.sqrt() as f32
    };
    let attack = project(0.6);
    let normal = project(1.0);
    if !attack.is_finite() || !normal.is_finite() {
        0
    } else if attack >= normal {
        2
    } else {
        1
    }
}

fn current_target(smart_blocked: bool) -> Result<Option<(Target, bool, bool, u8)>, String> {
    // No keyboard, pointer-button or text events are requested.
    let controls = input::read_selected_controls(&input::Selection {
        keys_pressed: Some(vec![]),
        keys_held: Some(vec![]),
        keys_admitted: Some(vec![]),
        events: false,
    })?;
    if !controls.focused || !controls.gameplay || controls.panel_open {
        return Ok(None);
    }
    let Some(world) = player_state::read_world()? else {
        return Ok(None);
    };
    if !world.alive {
        return Ok(None);
    }
    // Cinnabar computes hittable using its own attack ray, reach and occlusion.
    // Never choose a different target if the ray's actor is absent or ambiguous.
    let rows = player_state::read_actors_limited(16)?;
    let mut hits = rows.iter().filter(|row| row.actor.hittable == Some(true));
    let Some(row) = hits.next() else {
        return Ok(None);
    };
    let a = &row.actor;
    if hits.next().is_some()
        || !a.pickable
        || a.runtime_id == world.runtime_id
        || a.session != world.session
        || a.dimension != world.dimension
        || a.health.is_some_and(|h| !h.is_finite() || h <= 0.0)
        || (!a.player
            && a.health.is_none()
            && !row.max_health.is_some_and(|h| h.is_finite() && h > 0.0))
    {
        return Ok(None);
    }
    let lives = player_state::read_actor_lives(&[a.runtime_id])?;
    let Some(Some(life)) = lives.first() else {
        return Ok(None);
    };
    if life.dead {
        return Ok(None);
    }
    Ok(Some((
        Target {
            session: a.session,
            dimension: a.dimension,
            id: a.runtime_id,
            life: life.life,
        },
        a.hurt,
        a.player,
        if smart_blocked {
            3
        } else if a.hurt {
            movement(&world, a)
        } else {
            1
        },
    )))
}

impl Observer {
    fn observe(&mut self, now: u64, continuous: bool) -> Signal {
        if self.policy_revision != Some(server_policy::revision()) {
            let policy = server_policy::read();
            self.policy_revision = Some(policy.revision);
            self.smart_blocked = policy
                .disabled_modules
                .iter()
                .chain(&policy.disabled_features)
                .any(|s| {
                    matches!(
                        s.rsplit(':').next(),
                        Some("smart-clicking" | "smartclicking" | "smart_clicking")
                    )
                });
            self.first_blocked = policy
                .disabled_modules
                .iter()
                .chain(&policy.disabled_features)
                .any(|s| {
                    matches!(
                        s.rsplit(':').next(),
                        Some("first-hit" | "firsthit" | "first_hit")
                    )
                });
            self.blocked = policy
                .disabled_modules
                .iter()
                .chain(&policy.disabled_features)
                .any(|s| {
                    let key = s.rsplit(':').next().unwrap_or(s);
                    matches!(
                        key,
                        "autoclicker"
                            | "auto-clicker"
                            | "perfect-hit"
                            | "perfecthit"
                            | "cinnaclick"
                            | "cinnaclick.hit"
                            | "cinnaclickhit"
                    )
                });
        }
        let observation = if self.blocked {
            Ok(None)
        } else {
            current_target(self.smart_blocked)
        };
        let (target, hurt, player, smart) = match observation {
            Ok(Some(pair)) => pair,
            other => {
                self.target = None;
                self.onset = None;
                self.smart = if self.blocked || self.smart_blocked {
                    3
                } else {
                    0
                };
                return if self.blocked {
                    Signal::Blocked
                } else if other.is_err() {
                    Signal::Unavailable
                } else {
                    Signal::Idle
                };
            }
        };
        // Require an observed rising edge on this exact life. A target already
        // flashing on acquisition has an unknown start, so wait for its end.
        if self.target != Some(target) || !continuous {
            self.epoch = self.epoch % 8191 + 1;
            self.onset = None;
        } else if hurt && (!self.was_hurt || self.feed.just_hurt(target)) {
            // A new hit can arrive before the previous tint disappears.
            // Invalidate that prediction even if the boolean hasn't changed.
            self.onset = Some(now);
        }
        self.target = Some(target);
        self.smart = smart;
        self.player = player;
        self.was_hurt = hurt;
        if !hurt {
            self.onset = None;
            Signal::Ready
        } else if self.onset.is_some_and(|start| {
            ((FLASH_TICKS - 1) * TICK_MS..FLASH_TICKS * TICK_MS).contains(&(now - start))
        }) {
            Signal::Lead
        } else {
            Signal::Hurt
        }
    }

    fn poll(&mut self) {
        let Ok(clock) = clock::read_local_time() else {
            *self = Self::default();
            return;
        };
        let now = clock.unix_ms;
        let gap = self.last_poll.and_then(|t| now.checked_sub(t));
        if gap.is_some_and(|dt| dt < SAMPLE_MS) {
            return;
        }
        self.last_poll = Some(now);
        self.feed.poll(now, gap);
        let signal = self.observe(now, gap.is_some_and(|dt| dt <= TICK_MS));
        let seen = self.feed.see(
            self.target
                .filter(|_| self.player && signal == Signal::Ready),
            now,
        );
        let entry = if !self.first_blocked && now.saturating_sub(seen) < 100 {
            seen
        } else {
            0
        };
        // No actor identifier leaves the component. The short counter only
        // distinguishes adjacent targets for the desktop's final recheck.
        let epoch = if self.target.is_some() { self.epoch } else { 0 };
        let onset = self
            .onset
            .filter(|start| now.saturating_sub(*start) < FLASH_TICKS * TICK_MS)
            .unwrap_or(0);
        let heartbeat = if signal == Signal::Ready || onset != 0 {
            100
        } else {
            4000
        };
        if let Some((old, seq, stamp, old_onset, old_entry, old_smart)) = self.published {
            if !self.feed.due(now)
                && old == signal
                && old_onset == onset
                && old_entry == entry
                && old_smart == self.smart
                && seq == epoch
                && now.checked_sub(stamp).is_some_and(|dt| dt < heartbeat)
            {
                return;
            }
        }
        let mut json = format!(
            r#"{{"hit":{},"seq":{},"ms":{},"start":{}"#,
            signal as u8, epoch, now, onset
        );
        use std::fmt::Write;
        let _ = write!(json, r#","entry":{},"smart":{}"#, entry, self.smart);
        self.feed.append(&mut json);
        if settings::save(&json).is_ok() {
            self.feed.committed(now);
            self.published = Some((signal, epoch, now, onset, entry, self.smart));
        }
    }
}

thread_local! { static STATE: RefCell<Observer> = RefCell::new(Observer::default()); }
impl Guest for Mod {
    fn init() {
        STATE.with(|s| {
            *s.borrow_mut() = Observer::default();
            s.borrow_mut().poll();
        });
    }
    fn frame() {
        STATE.with(|s| s.borrow_mut().poll());
    }
}
export!(Mod);
