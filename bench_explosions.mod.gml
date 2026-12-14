#define init
global.b_phase = 0;
global.b_tick = 0;
global.b_total_tick = 0;
global.b_anchor_x = 0;
global.b_anchor_y = 0;
global.b_dummy = noone;
global.b_done = false;
trace("[EXPLO] init");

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
    var _rad = 12 + (_i mod spread);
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
trace("[EXPLO] " + tag
    + " p=" + string(global.b_phase)
    + " pt=" + string(global.b_tick)
    + " t_ms=" + string(current_time)
    + " sniper=" + string(instance_number(Sniper))
    + " explo=" + string(instance_number(Explosion))
    + " sm_ex=" + string(instance_number(SmallExplosion))
    + " gr_ex=" + string(instance_number(GreenExplosion))
    + " mt_ex=" + string(instance_number(MeatExplosion))
    + " pp_ex=" + string(instance_number(PopoExplosion))
    + " flame=" + string(instance_number(GroundFlame))
    + " smoke=" + string(instance_number(Smoke))
    + " wall=" + string(instance_number(Wall)));

#define step
if (global.b_done) exit;
global.b_total_tick += 1;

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
    global.b_dummy = instance_create(global.b_anchor_x + 400, global.b_anchor_y + 400, Bandit);
    if (instance_exists(global.b_dummy)) {
        global.b_dummy.my_health = 999999;
        global.b_dummy.maxhealth = 999999;
        global.b_dummy.alarm1 = 99999;
        global.b_dummy.alarm2 = 99999;
    }
}

// Phase 0 -> 1: 300 Snipers killed simultaneously (Sniper_Destroy -> Explosion + GroundFlame + chain walls/hits)
if (global.b_phase == 0) {
    clear_arena();
    spawn_snipers(300, 120);
    global.b_phase = 1;
    global.b_tick = 0;
    log_state("START_P1_SNIPER_300");
    exit;
}

global.b_tick += 1;

if (global.b_phase == 1) {
    if (global.b_tick == 6) {
        log_state("P1_KILLING_300_SNIPERS");
        with (Sniper) my_health = 0;
    }
    if (global.b_tick == 20) {
        // Second wave of 300 snipers dying right in the rubble
        spawn_snipers(300, 120);
    }
    if (global.b_tick == 24) {
        log_state("P1_KILLING_WAVE2_SNIPERS");
        with (Sniper) my_health = 0;
    }
    if (global.b_tick mod 4 == 0) log_state("P1_SNIPER");
    if (global.b_tick >= 44) {
        clear_arena();
        spawn_ring(Bandit, 150, 140);
        with (Bandit) {
            if (id != global.b_dummy) {
                my_health = 99999;
                maxhealth = 99999;
                alarm1 = 99999;
                alarm2 = 99999;
            }
        }
        spawn_ring(Explosion, 350, 140);
        spawn_ring(SmallExplosion, 350, 140);
        global.b_phase = 2;
        global.b_tick = 0;
        log_state("START_P2_EXPLO_STORM");
    }
    exit;
}

// Phase 2: 350 Explosion + 350 SmallExplosion + 150 Bandits + Walls (two waves)
if (global.b_phase == 2) {
    if (global.b_tick == 12) {
        spawn_ring(Explosion, 350, 140);
        spawn_ring(SmallExplosion, 350, 140);
        log_state("P2_WAVE2_EXPLO");
    }
    if (global.b_tick mod 4 == 0) log_state("P2_EXPLO");
    if (global.b_tick >= 36) {
        clear_arena();
        spawn_ring(Bandit, 150, 140);
        with (Bandit) {
            if (id != global.b_dummy) {
                my_health = 99999;
                maxhealth = 99999;
                alarm1 = 99999;
                alarm2 = 99999;
            }
        }
        spawn_ring(EnemyBullet1, 200, 140);
        spawn_ring(GreenExplosion, 250, 140);
        spawn_ring(MeatExplosion, 250, 140);
        spawn_ring(PopoExplosion, 250, 140);
        global.b_phase = 3;
        global.b_tick = 0;
        log_state("START_P3_MIXED_EXPLO");
    }
    exit;
}

// Phase 3: GreenExplosion + MeatExplosion + PopoExplosion + Projectiles + Bandits
if (global.b_phase == 3) {
    if (global.b_tick == 12) {
        spawn_ring(EnemyBullet1, 200, 140);
        spawn_ring(GreenExplosion, 250, 140);
        spawn_ring(MeatExplosion, 250, 140);
        spawn_ring(PopoExplosion, 250, 140);
        log_state("P3_WAVE2_MIXED");
    }
    if (global.b_tick mod 4 == 0) log_state("P3_MIXED");
    if (global.b_tick >= 36) {
        log_state("EXPLO_DONE");
        global.b_done = true;
    }
    exit;
}
