#define init
global.b_phase = 0;
global.b_tick = 0;
global.b_total_tick = 0;
global.b_anchor_x = 0;
global.b_anchor_y = 0;
global.b_dummy = noone;
global.b_done = false;
trace("[HARSH] init");

#define clear_arena
with (projectile) instance_delete(self);
with (Effect) instance_delete(self);
with (Corpse) instance_delete(self);
with (Pickup) instance_delete(self);
with (enemy) {
    if (id != global.b_dummy) instance_delete(self);
}

#define spawn_crowd(obj, n, hp_val, spread)
var _cx = global.b_anchor_x;
var _cy = global.b_anchor_y;
for (var _i = 0; _i < n; _i += 1) {
    var _ang = (_i * 137.508) mod 360;
    var _rad = 20 + (_i mod spread);
    var _e = instance_create(_cx + lengthdir_x(_rad, _ang), _cy + lengthdir_y(_rad, _ang), obj);
    if (instance_exists(_e)) {
        _e.my_health = hp_val;
        _e.maxhealth = hp_val;
        _e.alarm1 = 2;
        _e.alarm2 = 2;
    }
}

#define log_state(tag)
trace("[HARSH] " + tag
    + " p=" + string(global.b_phase)
    + " pt=" + string(global.b_tick)
    + " t_ms=" + string(current_time)
    + " eb2=" + string(instance_number(EnemyBullet2))
    + " gas=" + string(instance_number(ToxicGas))
    + " exploder=" + string(instance_number(Exploder))
    + " superfrog=" + string(instance_number(SuperFrog))
    + " ballmom=" + string(instance_number(FrogQueen))
    + " rad=" + string(instance_number(Rad))
    + " proj=" + string(instance_number(projectile)));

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

if (global.b_phase == 0) {
    clear_arena();
    spawn_crowd(GoldScorpion, 500, 10, 96);
    global.b_phase = 1;
    global.b_tick = 0;
    log_state("START_P1_GOLDSCORP_500");
    exit;
}

global.b_tick += 1;

// Phase 1: 500 GoldScorpions firing & exploding simultaneously (~34,000+ EnemyBullet2!)
if (global.b_phase == 1) {
    if (global.b_tick == 6) {
        log_state("P1_KILLING_500_GOLDSCORP");
        with (GoldScorpion) my_health = 0;
    }
    if (global.b_tick mod 5 == 0) log_state("P1_GOLDSCORP_500");
    if (global.b_tick >= 30) {
        clear_arena();
        spawn_crowd(FrogQueen, 4, 500, 64);
        spawn_crowd(Exploder, 300, 30, 88);
        spawn_crowd(SuperFrog, 150, 15, 88);
        global.b_phase = 2;
        global.b_tick = 0;
        log_state("START_P2_BALLMOM_FROG_TRANSFORM");
    }
    exit;
}

// Phase 2: 4 Ballmoms + 300 Exploders + 150 SuperFrogs -> Exploders hit ToxicGas & transform into SuperFrogs!
if (global.b_phase == 2) {
    if (global.b_tick == 8) {
        log_state("P2_KILLING_SUPERFROGS_FIRST");
        with (SuperFrog) my_health = 0;
    }
    if (global.b_tick == 22) {
        log_state("P2_KILLING_REMAINING_FROGS");
        with (SuperFrog) my_health = 0;
        with (Exploder) my_health = 0;
    }
    if (global.b_tick mod 5 == 0) log_state("P2_FROG_STORM");
    if (global.b_tick >= 40) {
        clear_arena();
        spawn_crowd(GoldScorpion, 300, 10, 96);
        spawn_crowd(SuperFrog, 250, 10, 96);
        spawn_crowd(Exploder, 200, 30, 96);
        global.b_phase = 3;
        global.b_tick = 0;
        log_state("START_P3_COMBINED_L30_CHAOS");
    }
    exit;
}

// Phase 3: 300 GoldScorpions + 250 SuperFrogs + 200 Exploders exploding together!
if (global.b_phase == 3) {
    if (global.b_tick == 6) {
        log_state("P3_KILLING_ALL");
        with (GoldScorpion) my_health = 0;
        with (SuperFrog) my_health = 0;
    }
    if (global.b_tick == 20) {
        log_state("P3_KILLING_TRANSFORMED");
        with (SuperFrog) my_health = 0;
        with (Exploder) my_health = 0;
    }
    if (global.b_tick mod 5 == 0) log_state("P3_COMBINED_CHAOS");
    if (global.b_tick >= 40) {
        log_state("HARSH_DONE");
        global.b_done = true;
    }
    exit;
}
