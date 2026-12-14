#define init
global.b_phase = -1;
global.b_tick = 0;
global.b_step = 0;
global.b_anchor_x = 10016;
global.b_anchor_y = 10016;
global.b_done = false;
trace("[DUGX] init");

#define build_extreme_dugout_arena
// Extreme SPC/Ultra-Shovel dug-out L30+ level:
// 112x112 = 12,544 Floor tiles (3584x3584 px) + ~1,800 Walls
var _cx = floor(global.b_anchor_x / 32) * 32;
var _cy = floor(global.b_anchor_y / 32) * 32;
global.b_anchor_x = _cx;
global.b_anchor_y = _cy;

with (Wall) instance_delete(self);
with (Top) instance_delete(self);
with (TopSmall) instance_delete(self);
with (Floor) instance_delete(self);
with (enemy) instance_delete(self);
with (prop) instance_delete(self);
with (WantVan) instance_delete(self);
with (VanSpawn) instance_delete(self);

var _half = 56;
for (var _gx = -_half; _gx < _half; _gx += 1) {
    for (var _gy = -_half; _gy < _half; _gy += 1) {
        instance_create(_cx + _gx * 32, _cy + _gy * 32, Floor);
    }
}

var _wh = 112;
for (var _ix = -_wh; _ix <= _wh; _ix += 1) {
    instance_create(_cx + _ix * 16, _cy - _wh * 16, Wall);
    instance_create(_cx + _ix * 16, _cy + _wh * 16, Wall);
    instance_create(_cx - _wh * 16, _cy + _ix * 16, Wall);
    instance_create(_cx + _wh * 16, _cy + _ix * 16, Wall);
}
for (var _px = -96; _px <= 96; _px += 24) {
    for (var _py = -96; _py <= 96; _py += 24) {
        if (abs(_px) <= 40 && abs(_py) <= 40) continue;
        var _bx = _cx + _px * 16;
        var _by = _cy + _py * 16;
        instance_create(_bx, _by, Wall);
        instance_create(_bx + 16, _by, Wall);
        instance_create(_bx, _by + 16, Wall);
        instance_create(_bx + 16, _by + 16, Wall);
    }
}

#define spawn_spread(obj, n, hp_val, rmin, rmax)
var _cx = global.b_anchor_x;
var _cy = global.b_anchor_y;
for (var _i = 0; _i < n; _i += 1) {
    var _ang = (_i * 137.508) mod 360;
    var _rad = rmin + ((_i * 71) mod (rmax - rmin));
    var _e = instance_create(_cx + lengthdir_x(_rad, _ang), _cy + lengthdir_y(_rad, _ang), obj);
    if (instance_exists(_e)) {
        _e.my_health = hp_val;
        _e.maxhealth = hp_val;
        _e.alarm1 = 1 + (_i mod 8);
        _e.alarm2 = 1 + (_i mod 6);
    }
}

#define log_state(tag)
trace("[DUGX] " + tag
    + " p=" + string(global.b_phase)
    + " pt=" + string(global.b_tick)
    + " freak=" + string(instance_number(PopoFreak))
    + " idpdb=" + string(instance_number(IDPDBullet))
    + " proj=" + string(instance_number(projectile))
    + " flr=" + string(instance_number(Floor))
    + " wall=" + string(instance_number(Wall))
    + " all=" + string(instance_number(all)));

#define step
if (global.b_done) exit;
global.b_step += 1;

if (global.b_phase == -1) {
    if (global.b_step == 2) {
        with (Vlambeer) instance_delete(self);
        GameCont.loops = 30;
        GameCont.hard = 200;
        GameCont.area = 1;
        GameCont.subarea = 2;
        with (Player) { my_health = 999999; maxhealth = 999999; }
        instance_create(0, 0, Vlambeer);
        global.b_phase = 0;
        trace("[DUGX] triggered 1-2 L30 level gen");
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
        var _a = (global.b_tick * 5) mod 360;
        var _tx = global.b_anchor_x + lengthdir_x(240, _a);
        var _ty = global.b_anchor_y + lengthdir_y(240, _a);
        direction = point_direction(x, y, _tx, _ty);
        speed = 4;
    }
    _px = x;
    _py = y;
}

// Fast native dodge check (zero GML loop overhead!)
for (var _d = 0; _d < 24; _d += 1) {
    var _b = collision_circle(_px, _py, 22, IDPDBullet, false, true);
    if (_b == noone) break;
    with (_b) instance_delete(self);
}

with (Portal) instance_delete(self);
with (WantVan) instance_delete(self);

if (global.b_phase == 0) {
    if (instance_number(Floor) <= 10) exit;
    build_extreme_dugout_arena();
    // 2,500 PopoFreaks: 1,800 in active firing range (120..460px) + 700 long-range (460..1650px)
    spawn_spread(PopoFreak, 1800, 99999, 120, 460);
    spawn_spread(PopoFreak, 700, 99999, 460, 1650);
    global.b_phase = 1;
    global.b_tick = 0;
    log_state("START_DUGOUT_EXTREME");
    exit;
}

global.b_tick += 1;

// Active SPC-style wall digging every 4 ticks (exercises scrFloorExploCreate / scrMakeTopSmall / position_meeting)
if (global.b_tick mod 4 == 0) {
    var _ang = (global.b_tick * 31) mod 360;
    var _dx = global.b_anchor_x + lengthdir_x(1720, _ang);
    var _dy = global.b_anchor_y + lengthdir_y(1720, _ang);
    instance_create(_dx, _dy, FloorExplo);
}

if (global.b_tick mod 15 == 0) log_state("DUGOUT_EXTREME");
if (global.b_tick >= 150) {
    log_state("DUGX_DONE");
    global.b_done = true;
}
