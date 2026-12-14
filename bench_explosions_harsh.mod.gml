#define init
global.b_phase = 0;
global.b_tick = 0;
global.b_anchor_x = 0;
global.b_anchor_y = 0;
global.b_dummy = noone;
global.b_done = false;
trace("[EXPLO_HARSH] init");

#define clear_arena
with (projectile) instance_delete(self);
with (Explosion) instance_delete(self);
with (SmallExplosion) instance_delete(self);
with (GreenExplosion) instance_delete(self);
with (MeatExplosion) instance_delete(self);
with (PopoExplosion) instance_delete(self);
with (GroundFlame) instance_delete(self);
with (Effect) instance_delete(self);
with (Corpse) instance_delete(self);
with (Pickup) instance_delete(self);
with (enemy) {
    if (id != global.b_dummy) instance_delete(self);
}

#define spawn_ring(obj, n, spread)
var _cx = global.b_anchor_x;
var _cy = global.b_anchor_y;
for (var _i = 0; _i < n; _i += 1) {
    var _ang = (_i * 137.508) mod 360;
    var _rad = 16 + (_i mod spread);
    instance_create(_cx + lengthdir_x(_rad, _ang), _cy + lengthdir_y(_rad, _ang), obj);
}

#define spawn_snipers(n, spread)
var _cx = global.b_anchor_x;
var _cy = global.b_anchor_y;
for (var _i = 0; _i < n; _i += 1) {
    var _ang = (_i * 137.508) mod 360;
    var _rad = 16 + (_i mod spread);
    var _e = instance_create(_cx + lengthdir_x(_rad, _ang), _cy + lengthdir_y(_rad, _ang), Sniper);
    if (instance_exists(_e)) {
        _e.my_health = 10;
        _e.maxhealth = 10;
        _e.alarm1 = 2;
        _e.alarm2 = 2;
    }
}

#define log_state(tag)
trace("[EXPLO_HARSH] " + tag
    + " p=" + string(global.b_phase)
    + " pt=" + string(global.b_tick)
    + " t_ms=" + string(current_time)
    + " sniper=" + string(instance_number(Sniper))
    + " explo=" + string(instance_number(Explosion))
    + " sm_ex=" + string(instance_number(SmallExplosion))
    + " gr_ex=" + string(instance_number(GreenExplosion))
    + " mt_ex=" + string(instance_number(MeatExplosion))
    + " pp_ex=" + string(instance_number(PopoExplosion))
    + " smoke=" + string(instance_number(Smoke))
    + " wall=" + string(instance_number(Wall)));

#define step
if (global.b_done) exit;
if (!instance_exists(Player) || instance_exists(GenCont)) exit;

with (Player) {
    my_health = 999999;
    maxhealth = 999999;
    nexthurt = current_frame + 100;
    if (global.b_phase == 0) {
        global.b_anchor_x = x;
        global.b_anchor_y = y;
    } else {
        x = global.b_anchor_x;
        y = global.b_anchor_y;
        speed = 0;
    }
}

with (Portal) instance_delete(self);

if (!instance_exists(global.b_dummy)) {
    global.b_dummy = instance_create(global.b_anchor_x + 500, global.b_anchor_y + 500, Bandit);
    if (instance_exists(global.b_dummy)) {
        global.b_dummy.my_health = 999999;
        global.b_dummy.maxhealth = 999999;
        global.b_dummy.alarm1 = 99999;
        global.b_dummy.alarm2 = 99999;
    }
}

// Phase 1: 800 Snipers + 200 Walls -> killed simultaneously!
if (global.b_phase == 0) {
    clear_arena();
    spawn_ring(Wall, 200, 220);
    spawn_snipers(800, 220);
    global.b_phase = 1;
    global.b_tick = 0;
    log_state("START_P1_SNIPER_800");
    exit;
}

global.b_tick += 1;

if (global.b_phase == 1) {
    if (global.b_tick == 5) {
        log_state("P1_KILLING_800_SNIPERS");
        with (Sniper) my_health = 0;
    }
    if (global.b_tick mod 4 == 0) log_state("P1_SNIPER");
    if (global.b_tick >= 32) {
        clear_arena();
        spawn_ring(Wall, 200, 320);
        spawn_ring(Explosion, 1200, 320);
        spawn_ring(SmallExplosion, 800, 320);
        global.b_phase = 2;
        global.b_tick = 0;
        log_state("START_P2_EXPLO_2000");
    }
    exit;
}

// Phase 2: 1200 Explosion + 800 SmallExplosion + 200 Walls across 320px (zero hitstop, pure compute!)
if (global.b_phase == 2) {
    if (global.b_tick mod 4 == 0) log_state("P2_EXPLO");
    if (global.b_tick >= 32) {
        clear_arena();
        spawn_ring(EnemyBullet1, 300, 320);
        spawn_ring(GreenExplosion, 800, 320);
        spawn_ring(MeatExplosion, 800, 320);
        spawn_ring(PopoExplosion, 800, 320);
        global.b_phase = 3;
        global.b_tick = 0;
        log_state("START_P3_MIXED_2400");
    }
    exit;
}

// Phase 3: 2400 Green/Meat/Popo Explosions + 300 projectiles (pure compute!)
if (global.b_phase == 3) {
    if (global.b_tick mod 4 == 0) log_state("P3_MIXED");
    if (global.b_tick >= 32) {
        log_state("EXPLO_HARSH_DONE");
        global.b_done = true;
    }
    exit;
}
