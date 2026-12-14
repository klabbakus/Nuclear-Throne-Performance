#define init
global.b_phase = -1;
global.b_tick = 0;
global.b_step = 0;
global.b_anchor_x = 10016;
global.b_anchor_y = 10016;
global.b_done = false;
trace("[T2X] init");

#define spawn_ring(obj, n, hp_val, rmin, rmax)
var _cx = global.b_anchor_x;
var _cy = global.b_anchor_y;
for (var _i = 0; _i < n; _i += 1) {
    var _ang = (_i * 137.508) mod 360;
    var _rad = rmin + ((_i * 41) mod (rmax - rmin));
    var _e = instance_create(_cx + lengthdir_x(_rad, _ang), _cy + lengthdir_y(_rad, _ang), obj);
    if (instance_exists(_e)) {
        _e.my_health = hp_val;
        _e.maxhealth = hp_val;
        _e.alarm1 = 1 + (_i mod 8);
        _e.alarm2 = 1 + (_i mod 6);
    }
}

#define open_extreme_throne2_arena
// Huge blown-open L30+ 0-1 arena: 48x48 = 2,304 Floor tiles (1536x1536 px) with NO enclosing walls!
var _cx = floor(global.b_anchor_x / 32) * 32;
var _cy = floor(global.b_anchor_y / 32) * 32;
global.b_anchor_x = _cx;
global.b_anchor_y = _cy;
with (Wall) instance_delete(self);
with (Top) instance_delete(self);
with (TopSmall) instance_delete(self);
with (Floor) instance_delete(self);
for (var _gx = -24; _gx < 24; _gx += 1) {
    for (var _gy = -24; _gy < 24; _gy += 1) {
        instance_create(_cx + _gx * 32, _cy + _gy * 32, Floor);
    }
}

#define log_state(tag)
trace("[T2X] " + tag
    + " p=" + string(global.b_phase)
    + " pt=" + string(global.b_tick)
    + " n2=" + string(instance_number(Nothing2))
    + " freak=" + string(instance_number(PopoFreak))
    + " idpdb=" + string(instance_number(IDPDBullet))
    + " eb1=" + string(instance_number(EnemyBullet1))
    + " proj=" + string(instance_number(projectile))
    + " flr=" + string(instance_number(Floor))
    + " all=" + string(instance_number(all)));

#define step
if (global.b_done) exit;
global.b_step += 1;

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
        trace("[T2X] triggered 0-1 L30 level gen");
    }
    exit;
}

if (!instance_exists(Player) || instance_exists(GenCont)) exit;

var _px = global.b_anchor_x;
var _py = global.b_anchor_y;
with (Player) {
    my_health = 999999;
    maxhealth = 999999;
    nexthurt = current_frame + 100;
    if (global.b_phase == 0) {
        global.b_anchor_x = x;
        global.b_anchor_y = y;
    } else {
        var _a = (global.b_tick * 6) mod 360;
        x = global.b_anchor_x + lengthdir_x(110, _a);
        y = global.b_anchor_y + lengthdir_y(110, _a);
        speed = 0;
    }
    _px = x;
    _py = y;
}

// Fast native dodge check (zero GML loop overhead!)
for (var _d = 0; _d < 24; _d += 1) {
    var _b = collision_circle(_px, _py, 22, projectile, false, true);
    if (_b == noone) break;
    with (_b) instance_delete(self);
}

with (Portal) instance_delete(self);

if (global.b_phase == 0) {
    if (instance_number(Floor) <= 10) exit;
    open_extreme_throne2_arena();
    if (instance_exists(BecomeNothing2)) {
        with (BecomeNothing2) { instance_create(x, y, Nothing2); instance_delete(self); }
    }
    for (var _k = 0; _k < 5; _k += 1) {
        var _ang = _k * 72;
        instance_create(global.b_anchor_x + lengthdir_x(240, _ang), global.b_anchor_y + lengthdir_y(240, _ang), Nothing2);
    }
    with (Nothing2) { my_health = 999999; maxhealth = 999999; alarm1 = 2; }
    // Spawn 1,600 PopoFreaks across the huge open 0-1 arena
    spawn_ring(PopoFreak, 1200, 99999, 130, 440);
    spawn_ring(PopoFreak, 400, 99999, 440, 720);
    global.b_phase = 1;
    global.b_tick = 0;
    log_state("START_T2_EXTREME");
    exit;
}

global.b_tick += 1;
with (Nothing2) { my_health = 999999; maxhealth = 999999; }

if (global.b_tick mod 15 == 0) log_state("T2_EXTREME");
if (global.b_tick >= 150) {
    log_state("T2X_DONE");
    global.b_done = true;
}
