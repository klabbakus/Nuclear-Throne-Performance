#define init
global.b_phase = 0;
global.b_tick = 0;
global.b_total_tick = 0;
global.b_anchor_x = 0;
global.b_anchor_y = 0;
global.b_dummy = noone;
global.b_done = false;
trace("[BENCH] init");

#define clear_arena
with (projectile) instance_delete(self);
with (Effect) instance_delete(self);
with (Corpse) instance_delete(self);
with (Pickup) instance_delete(self);
with (enemy) {
    if (id != global.b_dummy) instance_delete(self);
}

#define spawn_bullets(obj, n)
var _cx = global.b_anchor_x;
var _cy = global.b_anchor_y;
for (var _i = 0; _i < n; _i += 1) {
    var _ang = (_i * 137.508) mod 360;
    var _rad = 16 + (_i mod 80);
    var _b = instance_create(_cx + lengthdir_x(_rad, _ang), _cy + lengthdir_y(_rad, _ang), obj);
    if (instance_exists(_b)) {
        _b.speed = 0.25;
        _b.direction = _ang;
        _b.team = 1;
        _b.creator = noone;
    }
}

#define spawn_crowd(obj, n, hp_val, freeze_fire)
var _cx = global.b_anchor_x;
var _cy = global.b_anchor_y;
for (var _i = 0; _i < n; _i += 1) {
    var _ang = (_i * 137.508) mod 360;
    var _rad = 24 + (_i mod 72);
    var _e = instance_create(_cx + lengthdir_x(_rad, _ang), _cy + lengthdir_y(_rad, _ang), obj);
    if (instance_exists(_e)) {
        _e.my_health = hp_val;
        _e.maxhealth = hp_val;
        if (freeze_fire) {
            _e.alarm1 = 9999;
            _e.alarm2 = 9999;
        } else {
            _e.alarm1 = 2;
            _e.alarm2 = 2;
        }
    }
}

#define log_state(tag)
trace("[BENCH] " + tag
    + " p=" + string(global.b_phase)
    + " pt=" + string(global.b_tick)
    + " t_ms=" + string(current_time)
    + " eb1=" + string(instance_number(EnemyBullet1) - instance_number(EnemyBullet2))
    + " eb2=" + string(instance_number(EnemyBullet2))
    + " gas=" + string(instance_number(ToxicGas))
    + " smoke=" + string(instance_number(Smoke))
    + " rad=" + string(instance_number(Rad))
    + " enemies=" + string(instance_number(enemy))
    + " proj=" + string(instance_number(projectile)));

#define step
if (global.b_done) exit;
global.b_total_tick += 1;

if (!instance_exists(Player) || instance_exists(GenCont)) {
    exit;
}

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

if (global.b_phase == 0) {
    clear_arena();
    global.b_phase = 1;
    global.b_tick = 0;
    log_state("START_P1_BASELINE");
    exit;
}

global.b_tick += 1;

// Phase 1: Baseline (empty room, 30 ticks)
if (global.b_phase == 1) {
    if (global.b_tick == 15) log_state("P1_BASELINE");
    if (global.b_tick >= 30) {
        clear_arena();
        spawn_bullets(EnemyBullet1, 3000);
        global.b_phase = 2;
        global.b_tick = 0;
        log_state("START_P2_RED_3000");
    }
    exit;
}

// Phase 2: 3000 Red Bullets (EnemyBullet1, 30 ticks)
if (global.b_phase == 2) {
    if (global.b_tick mod 10 == 0) log_state("P2_RED_3000");
    if (global.b_tick >= 30) {
        clear_arena();
        spawn_bullets(EnemyBullet2, 3000);
        global.b_phase = 3;
        global.b_tick = 0;
        log_state("START_P3_GREEN_3000");
    }
    exit;
}

// Phase 3: 3000 Green Bullets (EnemyBullet2, 30 ticks)
if (global.b_phase == 3) {
    if (global.b_tick mod 10 == 0) log_state("P3_GREEN_3000");
    if (global.b_tick >= 30) {
        clear_arena();
        spawn_crowd(GoldScorpion, 200, 999999, true);
        spawn_bullets(EnemyBullet2, 3000);
        global.b_phase = 4;
        global.b_tick = 0;
        log_state("START_P4_GREEN_3000_CROWD_200");
    }
    exit;
}

// Phase 4: 3000 Green Bullets overlapping 200 GoldScorpions (30 ticks)
if (global.b_phase == 4) {
    if (global.b_tick mod 10 == 0) log_state("P4_GREEN_3000_CROWD_200");
    if (global.b_tick >= 30) {
        clear_arena();
        spawn_crowd(GoldScorpion, 250, 10, false);
        global.b_phase = 5;
        global.b_tick = 0;
        log_state("START_P5_GOLDSCORP_250_EXPLODE");
    }
    exit;
}

// Phase 5: 250 GoldScorpions shooting & exploding simultaneously (35 ticks)
if (global.b_phase == 5) {
    if (global.b_tick == 8) {
        log_state("P5_KILLING_GOLDSCORP");
        with (GoldScorpion) {
            my_health = 0;
        }
    }
    if (global.b_tick mod 5 == 0) log_state("P5_GOLDSCORP_EXPLODE");
    if (global.b_tick >= 35) {
        clear_arena();
        spawn_crowd(SuperFrog, 250, 10, false);
        global.b_phase = 6;
        global.b_tick = 0;
        log_state("START_P6_SUPERFROG_250_EXPLODE");
    }
    exit;
}

// Phase 6: 250 SuperFrogs exploding into ToxicGas + green bullets (35 ticks)
if (global.b_phase == 6) {
    if (global.b_tick == 5) {
        log_state("P6_KILLING_SUPERFROG");
        with (SuperFrog) {
            my_health = 0;
        }
    }
    if (global.b_tick mod 5 == 0) log_state("P6_SUPERFROG_EXPLODE");
    if (global.b_tick >= 35) {
        log_state("BENCH_DONE");
        string_save("done", "bench_done");
        global.b_done = true;
    }
    exit;
}
