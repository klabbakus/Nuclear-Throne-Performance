#define init
global.b_phase = -1;
global.b_tick = 0;
global.b_step = 0;
global.b_anchor_x = 10016;
global.b_anchor_y = 10016;
global.b_done = false;
global.b_mode = 0;
with (UberCont) {
    if ("b_mode" in self) global.b_mode = b_mode;
}
global.b_last_key = -1;
global.b_dist_moved = 0;
global.b_prev_x = 10016;
global.b_prev_y = 10016;
trace("[DUGMOVE] init mode=" + string(global.b_mode));

#define build_huge_dugout_arena
// Huge SPC/Ultra-Shovel dug-out L30+ level:
// 112x112 = 12,544 Floor tiles (3584x3584 px) + ~2,000 Walls (perimeter + remnant pillars)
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
// Remnant wall pillars only in modes 0..2; modes 10+ are fully open SPC-cleared caverns
if (global.b_mode < 10) {
    for (var _px = -96; _px <= 96; _px += 20) {
        for (var _py = -96; _py <= 96; _py += 20) {
            if (abs(_px) <= 12 && abs(_py) <= 12) continue;
            var _bx = _cx + _px * 16;
            var _by = _cy + _py * 16;
            instance_create(_bx, _by, Wall);
            instance_create(_bx + 16, _by, Wall);
            instance_create(_bx, _by + 16, Wall);
            instance_create(_bx + 16, _by + 16, Wall);
        }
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
var _px = 0;
var _py = 0;
var _spd = 0;
with (Player) { _px = x; _py = y; _spd = speed; }
trace("[DUGMOVE] " + tag
    + " mode=" + string(global.b_mode)
    + " pt=" + string(global.b_tick)
    + " px=" + string(round(_px - global.b_anchor_x))
    + " py=" + string(round(_py - global.b_anchor_y))
    + " moved=" + string(round(global.b_dist_moved))
    + " spd=" + string(_spd)
    + " freak=" + string(instance_number(PopoFreak))
    + " idpdb=" + string(instance_number(IDPDBullet))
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
        trace("[DUGMOVE] triggered 1-2 L30 level gen");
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
        global.b_prev_x = x;
        global.b_prev_y = y;
    } else {
        if (global.b_mode == 0) {
            // Mode 0: Completely stationary at center
            speed = 0;
            x = global.b_anchor_x;
            y = global.b_anchor_y;
        } else if (global.b_mode == 1) {
            // Mode 1: Real walking speed (4 px/frame) in long straight legs across huge dug-out level via mp_potential_step
            var _leg1 = floor(global.b_tick / 50) mod 4;
            var _tx1 = global.b_anchor_x + ((_leg1 == 0 || _leg1 == 1) ? 1200 : -1200);
            var _ty1 = global.b_anchor_y + ((_leg1 == 1 || _leg1 == 2) ? 1200 : -1200);
            mp_potential_step(_tx1, _ty1, 4, false);
        } else if (global.b_mode == 10) {
            // Mode 10: Open SPC-cleared huge dug-out cavern, Player completely stationary at center
            speed = 0;
            x = global.b_anchor_x;
            y = global.b_anchor_y;
        } else if (global.b_mode == 11) {
            // Mode 11: Open SPC-cleared huge dug-out cavern, Player actively moving wide across the entire arena (+/- 1400 px)
            // Uses mp_potential_step + direct step to simulate continuous full-speed player traversal + camera panning
            var _ang11 = (global.b_tick * 2.4) mod 360;
            var _rad11 = min(1400, global.b_tick * 12);
            var _tx11 = global.b_anchor_x + lengthdir_x(_rad11, _ang11);
            var _ty11 = global.b_anchor_y + lengthdir_y(_rad11, _ang11);
            var _d11 = point_direction(x, y, _tx11, _ty11);
            var _mv11 = min(16, point_distance(x, y, _tx11, _ty11));
            mp_potential_step(_tx11, _ty11, 4, false);
            x += lengthdir_x(_mv11, _d11);
            y += lengthdir_y(_mv11, _d11);
        } else if (global.b_mode == 12) {
            // Mode 12: Open huge dug-out cavern, Player moving continuously (6 px/frame, ~900px) THROUGH dense active PopoFreak swarm
            // Keeps bullet & freak density equal to stationary Mode 10 while constantly moving + panning camera + calling mp_potential_step
            var _ang12 = (global.b_tick * 3.0) mod 360;
            var _tx12 = global.b_anchor_x + lengthdir_x(260, _ang12);
            var _ty12 = global.b_anchor_y + lengthdir_y(260, _ang12);
            var _d12 = point_direction(x, y, _tx12, _ty12);
            var _mv12 = min(6, point_distance(x, y, _tx12, _ty12));
            mp_potential_step(_tx12, _ty12, 4, false);
            x += lengthdir_x(_mv12, _d12);
            y += lengthdir_y(_mv12, _d12);
            if (global.b_tick mod 4 == 0) instance_create(x, y, Dust);
        }
        global.b_dist_moved += point_distance(global.b_prev_x, global.b_prev_y, x, y);
        global.b_prev_x = x;
        global.b_prev_y = y;
    }
    _px = x;
    _py = y;
}

// Native dodge so Player doesn't trigger artificial Sleep() hitstop
for (var _d = 0; _d < 24; _d += 1) {
    var _b = collision_circle(_px, _py, 22, IDPDBullet, false, true);
    if (_b == noone) break;
    with (_b) instance_delete(self);
}

with (Portal) instance_delete(self);
with (WantVan) instance_delete(self);

if (global.b_phase == 0) {
    if (instance_number(Floor) <= 10) exit;
    build_huge_dugout_arena();
    // 2,500 PopoFreaks distributed across the entire huge dug-out arena
    spawn_spread(PopoFreak, 1500, 99999, 120, 600);
    spawn_spread(PopoFreak, 1000, 99999, 600, 1650);
    global.b_phase = 1;
    global.b_tick = 0;
    log_state("START");
    exit;
}

global.b_tick += 1;

if (global.b_tick mod 4 == 0) {
    var _ang = (global.b_tick * 31) mod 360;
    var _dx = global.b_anchor_x + lengthdir_x(1720, _ang);
    var _dy = global.b_anchor_y + lengthdir_y(1720, _ang);
    instance_create(_dx, _dy, FloorExplo);
}

if (global.b_tick mod 25 == 0) log_state("TICK");
if (global.b_tick >= 150) {
    log_state("DONE");
    global.b_done = true;
}
