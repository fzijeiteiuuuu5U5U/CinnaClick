(module
  (import "cinnabar:extension/player-state@0.1.0" "read-revisions" (func $revision (param i32)))
  (import "cinnabar:extension/player-state@0.1.0" "read-equipment" (func $equipment (param i32)))
  (import "cinnabar:extension/clock@0.1.0" "read-local-time" (func $clock (param i32)))
  (import "cinnabar:extension/settings@0.1.0" "save" (func $save (param i32 i32 i32)))

  ;; 0 = unavailable, 1 = empty or other item, 2 = pickaxe. No inventory
  ;; contents, player information or item names are written to the companion.
  (memory (export "memory") 1 1)
  (data (i32.const 0) "{\22hand\22:0,\22slot\22:0}")
  (global $heap (mut i32) (i32.const 512))
  (global $cached (mut i32) (i32.const 0))
  (global $selected (mut i32) (i32.const 0))
  (global $token (mut i64) (i64.const 0))
  (global $last (mut i32) (i32.const -1))
  (global $sent (mut i64) (i64.const 0))

  ;; Per-callback arena. Each imported list/string is a fresh allocation.
  ;; Cinnabar bounds the 41 inventory/armour/off-hand IDs to 128 bytes each.
  (func (export "cabi_realloc") (param $ptr i32) (param $old i32) (param $align i32)
        (param $size i32) (result i32) (local $p i32)
    (local.set $p (i32.and (i32.add (global.get $heap) (i32.sub (local.get $align) (i32.const 1)))
                          (i32.sub (i32.const 0) (local.get $align))))
    (global.set $heap (i32.add (local.get $p) (local.get $size)))
    (if (i32.gt_u (global.get $heap) (i32.const 65536)) (then unreachable))
    (if (local.get $old)
      (then (memory.copy (local.get $p) (local.get $ptr)
              (select (local.get $old) (local.get $size) (i32.lt_u (local.get $old) (local.get $size))))))
    (local.get $p))

  (func $classify (param $id i32) (param $length i32) (result i32) (local $tail i32)
    (if (i32.eqz (local.get $length)) (then (return (i32.const 0))))
    (if (i32.lt_u (local.get $length) (i32.const 7)) (then (return (i32.const 1))))
    (local.set $tail (i32.sub (i32.add (local.get $id) (local.get $length)) (i32.const 7)))
    ;; Match a complete final "pickaxe" token, including custom namespaces.
    (if (i32.ne (i32.load align=1 (local.get $tail)) (i32.const 0x6b636970)) (then (return (i32.const 1))))
    (if (i32.ne (i32.load offset=3 align=1 (local.get $tail)) (i32.const 0x6578616b)) (then (return (i32.const 1))))
    (if (i32.eq (local.get $length) (i32.const 7)) (then (return (i32.const 2))))
    (local.set $tail (i32.load8_u (i32.sub (local.get $tail) (i32.const 1))))
    (select (i32.const 2) (i32.const 1)
      (i32.or (i32.eq (local.get $tail) (i32.const 95)) (i32.eq (local.get $tail) (i32.const 58)))))

  (func $read (result i32) (local $index i32) (local $slot i32)
    ;; Canonical ABI: result tag + 8, option tag + 8, equipment starts at 144.
    (global.set $selected (i32.const 0))
    (call $equipment (i32.const 128))
    (if (i32.load8_u (i32.const 128)) (then (return (i32.const 0))))
    (if (i32.eqz (i32.load8_u (i32.const 136))) (then (return (i32.const 0))))
    (if (i32.eqz (i32.load8_u (i32.const 156))) (then (return (i32.const 0))))
    (local.set $index (i32.load8_u (i32.const 157)))
    (if (i32.ge_u (local.get $index) (i32.const 9)) (then (return (i32.const 0))))
    (if (i32.ge_u (local.get $index) (i32.load (i32.const 164))) (then (return (i32.const 0))))
    ;; Store the selected case even if the server has not resolved the item.
    (global.set $selected (i32.add (local.get $index) (i32.const 1)))
    ;; slot = known@0, item tag@4, identifier tag@8, UTF-8 pointer@12, size@16.
    (local.set $slot (i32.add (i32.load (i32.const 160)) (i32.mul (local.get $index) (i32.const 48))))
    (if (i32.eqz (i32.load8_u (local.get $slot))) (then (return (i32.const 0))))
    (if (i32.eqz (i32.load8_u offset=4 (local.get $slot))) (then (return (i32.const 1))))
    (if (i32.eqz (i32.load8_u offset=8 (local.get $slot))) (then (return (i32.const 0))))
    (call $classify (i32.load offset=12 (local.get $slot)) (i32.load offset=16 (local.get $slot))))

  (func $observe (result i32) (local $t i64)
    (call $revision (i32.const 64))
    (if (i32.or (i32.load8_u (i32.const 64)) (i32.eqz (i32.load8_u (i32.const 72))))
      (then (global.set $token (i64.const 0)) (return (i32.const 0))))
    (local.set $t (i64.load (i32.const 96)))
    (if (i32.or (i64.ne (local.get $t) (global.get $token)) (i64.eqz (local.get $t)))
      (then
        (global.set $cached (call $read))
        (global.set $token (local.get $t))))
    ;; Cache the pair, so two slots containing the same tool still trigger a save.
    (i32.or (global.get $cached) (i32.shl (global.get $selected) (i32.const 2))))

  (func $publish (param $hand i32) (param $now i64)
    (i32.store8 (i32.const 8) (i32.add (i32.and (local.get $hand) (i32.const 3)) (i32.const 48)))
    (i32.store8 (i32.const 17) (i32.add (i32.shr_u (local.get $hand) (i32.const 2)) (i32.const 48)))
    (call $save (i32.const 0) (i32.const 19) (i32.const 256))
    (if (i32.eqz (i32.load8_u (i32.const 256)))
      (then (global.set $last (local.get $hand)) (global.set $sent (local.get $now)))))

  (func (export "init")
    (call $publish (i32.const 0) (i64.const 0)))

  (func (export "frame") (local $hand i32) (local $now i64)
    (global.set $heap (i32.const 512))
    (local.set $hand (call $observe))
    ;; Publish transitions immediately. A sparse heartbeat lets the desktop
    ;; helper invalidate stale state if the component stops or loses access.
    (if (local.get $hand)
      (then
        (call $clock (i32.const 320))
        (if (i32.load8_u (i32.const 320))
          (then (local.set $hand (i32.const 0)))
          (else (local.set $now (i64.load (i32.const 328)))))))
    (if (i32.or (i32.ne (local.get $hand) (global.get $last))
                (i32.and (i32.ne (local.get $hand) (i32.const 0))
                         (i64.ge_u (i64.sub (local.get $now) (global.get $sent)) (i64.const 4000))))
      (then (call $publish (local.get $hand) (local.get $now)))))
)
