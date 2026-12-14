#define init
global.b_phase = -1;
global.b_tick = 0;
global.b_step = 0;
global.b_anchor_x = 10016;
global.b_anchor_y = 10016;
global.b_done = false;
trace("[T2] init");

#define spawn_ring(obj, n, hp_val, rmin, rmax)
var _cx = global.b_anchor_x;
var _cy = global.b_anchor_y;
for (var _i = 0; _i < n; _i += 1) {
    var _ang = (_i * 137.508) mod 360;
    var _rad = rmin + ((_i * 37) mod (rmax - rmin));
    var _e = instance_create(_cx + lengthdir_x(_rad, _ang), _cy + lengthdir_y(_rad, _ang), obj);
    if (instance_exists(_e)) {
        _e.my_health = hp_val;
        _e.maxhealth = hp_val;
        _e.alarm1 = 1 + (_i mod 8);
        _e.alarm2 = 1 + (_i mod 6);
    }
}

#define open_throne2_arena
// Simulate L30 Throne II arena after initial walls are blasted open by Throne II / SPC:
// keep an open island of Floor tiles around (10016, 10016) with NO enclosing walls so
// bullets fly freely across the huge open 0-1 void!
var _cx = floor(global.b_anchor_x / 32) * 32;
var _cy = floor(global.b_anchor_y / 32) * 32;
global.b_anchor_x = _cx;
global.b_anchor_y = _cy;
with (Wall) instance_delete(self);
with (Top) instance_delete(self);
with (TopSmall) instance_delete(self);
with (Floor) instance_delete(self);
// Create an open 24x24 Floor island (768x768 px, 576 Floors) surrounded by open void (no walls!)
for (var _gx = -12; _gx < 12; _gx += 1) {
    for (var _gy = -12; _gy < 12; _gy += 1) {
        instance_create(_cx + _gx * 32, _cy + _gy * 32, Floor);
    }
}

#define log_state(tag)
trace("[T2] " + tag
    + " area=" + string(GameCont.area) + "-" + string(GameCont.subarea)
    + " p=" + string(global.b_phase)
    + " pt=" + string(global.b_tick)
    + " t_ms=" + string(current_time)
    + " n2=" + string(instance_number(Nothing2))
    + " freak=" + string(instance_number(PopoFreak))
    + " idpdb=" + string(instance_number(IDPDBullet))
    + " t2ball=" + string(instance_number(Throne2Ball))
    + " eb1=" + string(instance_number(EnemyBullet1))
    + " eb4=" + string(instance_number(EnemyBullet4))
    + " bgb=" + string(instance_number(BigGuardianBullet))
    + " proj=" + string(instance_number(projectile))
    + " flr=" + string(instance_number(Floor))
    + " wall=" + string(instance_number(Wall))
    + " all=" + string(instance_number(all)));

#define step
if (global.b_done) exit;
global.b_step += 1;

// Step 2: trigger real 0-1 L30 generation via Vlambeer_Create_0
if (global.b_phase == -1) {
    if (global.b_step == 2) {
        with (Vlambeer) instance_delete(self);
        GameCont.loops = 30;
        GameCont.hard = 200;
        GameCont.area = 0;
        GameCont.subarea = 1;
        with (Player) { my_health = 999999; maxhealth = 999999; }
        instance_create(0, 0, Vlambeer);
        global.b_phase = 0;
        trace("[T2] triggered 0-1 L30 level gen");
    }
    exit;
}

if (!instance_exists(Player) || instance_exists(GenCont)) exit;

// Keep player invincible and orbiting so AI/aiming/bullets stay active
with (Player) {
    my_health = 999999;
    maxhealth = 999999;
    nexthurt = current_frame + 100;
    if (global.b_phase == 0) {
        global.b_anchor_x = x;
        global.b_anchor_y = y;
    } else {
        var _a = (global.b_tick * 6) mod 360;
        x = global.b_anchor_x + lengthdir_x(96, _a);
        y = global.b_anchor_y + lengthdir_y(96, _a);
        speed = 0;
    }
}

with (Portal) instance_delete(self);

if (global.b_phase == 0) {
    if (instance_number(Floor) <= 10) exit;
    open_throne2_arena();
    // Convert BecomeNothing2 into active Nothing2
    if (instance_exists(BecomeNothing2)) {
        with (BecomeNothing2) {
            instance_create(x, y, Nothing2);
            instance_delete(self);
        }
    }
    if (!instance_exists(Nothing2)) {
        instance_create(global.b_anchor_x + 140, global.b_anchor_y - 140, Nothing2);
    }
    // Add 1 extra Nothing2 + 300 PopoFreaks in Phase 1
    var _n2 = instance_create(global.b_anchor_x - 160, global.b_anchor_y + 140, Nothing2);
    with (Nothing2) {
        my_health = 999999;
        maxhealth = 999999;
        alarm1 = 2;
    }
    spawn_ring(PopoFreak, 300, 99999, 120, 360);
    global.b_phase = 1;
    global.b_tick = 0;
    log_state("START_P1_THRONE2_300_FREAKS");
    exit;
}

global.b_tick += 1;

with (Nothing2) {
    my_health = 999999;
    maxhealth = 999999;
}

if (global.b_phase == 1) {
    if (global.b_tick mod 10 == 0) log_state("P1_THRONE2");
    if (global.b_tick >= 70) {
        // Phase 2: Heavy L30 Throne II — 4 Nothing2s + 700 PopoFreaks across open arena
        var _n2a = instance_create(global.b_anchor_x - 220, global.b_anchor_y - 200, Nothing2);
        if (instance_exists(_n2a)) { _n2a.my_health = 999999; _n2a.maxhealth = 999999; _n2a.alarm1 = 2; }
        var _n2b = instance_create(global.b_anchor_x + 220, global.b_anchor_y + 200, Nothing2);
        if (instance_exists(_n2b)) { _n2b.my_health = 999999; _n2b.maxhealth = 999999; _n2b.alarm1 = 4; }
        spawn_ring(PopoFreak, 400, 99999, 100, 380);
        global.b_phase = 2;
        global.b_tick = 0;
        log_state("START_P2_THRONE2_700_FREAKS");
    }
    exit;
}

if (global.b_phase == 2) {
    if (global.b_tick mod 10 == 0) log_state("P2_THRONE2_HEAVY");
    if (global.b_tick >= 90) {
        log_state("T2_DONE");
        global.b_done = true;
    }
    exit;
}
