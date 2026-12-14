#define init
global.b_phase = -1;
global.b_tick = 0;
global.b_step = 0;
global.b_anchor_x = 10016;
global.b_anchor_y = 10016;
global.b_done = false;
trace("[DUGOUT] init");

#define build_huge_dugout_arena
// Carve out a massive 3072x3072 px (96x96 = 9,216 Floor tiles + ~1,500 Walls)
// simulating an L30 level massively dug out by Super Plasma Cannon / Ultra Shovel!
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

// 96x96 = 9,216 Floor tiles (32x32 each = 3072x3072 px)
var _half = 48;
for (var _gx = -_half; _gx < _half; _gx += 1) {
    for (var _gy = -_half; _gy < _half; _gy += 1) {
        instance_create(_cx + _gx * 32, _cy + _gy * 32, Floor);
    }
}

// Perimeter of 16x16 Wall tiles around 3072x3072 arena (~772 Walls)
// + outer wall chunks (~600 Walls) leaving open sightlines in the dug-out center
var _wh = 96;
for (var _ix = -_wh; _ix <= _wh; _ix += 1) {
    instance_create(_cx + _ix * 16, _cy - _wh * 16, Wall);
    instance_create(_cx + _ix * 16, _cy + _wh * 16, Wall);
    instance_create(_cx - _wh * 16, _cy + _ix * 16, Wall);
    instance_create(_cx + _wh * 16, _cy + _ix * 16, Wall);
}
for (var _px = -84; _px <= 84; _px += 21) {
    for (var _py = -84; _py <= 84; _py += 21) {
        if (abs(_px) <= 36 && abs(_py) <= 36) continue;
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
    var _ex = _cx + lengthdir_x(_rad, _ang);
    var _ey = _cy + lengthdir_y(_rad, _ang);
    var _e = instance_create(_ex, _ey, obj);
    if (instance_exists(_e)) {
        _e.my_health = hp_val;
        _e.maxhealth = hp_val;
        _e.alarm1 = 1 + (_i mod 8);
        _e.alarm2 = 1 + (_i mod 6);
    }
}

#define log_state(tag)
trace("[DUGOUT] " + tag
    + " area=" + string(GameCont.area) + "-" + string(GameCont.subarea)
    + " p=" + string(global.b_phase)
    + " pt=" + string(global.b_tick)
    + " t_ms=" + string(current_time)
    + " freak=" + string(instance_number(PopoFreak))
    + " idpdb=" + string(instance_number(IDPDBullet))
    + " proj=" + string(instance_number(projectile))
    + " flr=" + string(instance_number(Floor))
    + " wall=" + string(instance_number(Wall))
    + " all=" + string(instance_number(all)));

#define step
if (global.b_done) exit;
global.b_step += 1;

// Step 2: trigger real 1-2 L30 generation via Vlambeer_Create_0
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
        trace("[DUGOUT] triggered 1-2 L30 level gen");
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
        // Actively move Player around a 220px radius loop (exercises player movement, wall checks, camera, LOS)
        var _a = (global.b_tick * 5) mod 360;
        var _tx = global.b_anchor_x + lengthdir_x(220, _a);
        var _ty = global.b_anchor_y + lengthdir_y(220, _a);
        direction = point_direction(x, y, _tx, _ty);
        speed = 4;
    }
    _px = x;
    _py = y;
}

// Simulate player dodging bullets right before contact so we measure real simulation lag, not Player hitstop Sleep()
with (IDPDBullet) {
    if (point_distance(x, y, _px, _py) < 22) instance_delete(self);
}

with (Portal) instance_delete(self);
with (WantVan) instance_delete(self);

if (global.b_phase == 0) {
    if (instance_number(Floor) <= 10) exit;
    build_huge_dugout_arena();
    // Phase 1: 800 PopoFreaks (500 in firing range 120..440px, 300 long-range 450..1400px)
    spawn_spread(PopoFreak, 500, 99999, 120, 440);
    spawn_spread(PopoFreak, 300, 99999, 450, 1400);
    global.b_phase = 1;
    global.b_tick = 0;
    log_state("START_P1_DUGOUT_800_FREAKS");
    exit;
}

global.b_tick += 1;

// Periodically trigger wall-digging FloorExplo on perimeter/outer walls (exercises scrFloorExploCreate/scrMakeTopSmall!)
if (global.b_tick mod 12 == 0) {
    var _ang = (global.b_tick * 29) mod 360;
    var _dx = global.b_anchor_x + lengthdir_x(1480, _ang);
    var _dy = global.b_anchor_y + lengthdir_y(1480, _ang);
    instance_create(_dx, _dy, FloorExplo);
}

if (global.b_phase == 1) {
    if (global.b_tick mod 10 == 0) log_state("P1_DUGOUT");
    if (global.b_tick >= 70) {
        // Phase 2: 1,800 PopoFreaks total (1,200 in active firing range + 600 long-range across 3072x3072 dug-out!)
        spawn_spread(PopoFreak, 700, 99999, 120, 460);
        spawn_spread(PopoFreak, 300, 99999, 460, 1450);
        global.b_phase = 2;
        global.b_tick = 0;
        log_state("START_P2_DUGOUT_1800_FREAKS");
    }
    exit;
}

if (global.b_phase == 2) {
    if (global.b_tick mod 10 == 0) log_state("P2_DUGOUT_HEAVY");
    if (global.b_tick >= 90) {
        log_state("DUGOUT_DONE");
        global.b_done = true;
    }
    exit;
}
