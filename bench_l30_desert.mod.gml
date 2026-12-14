// A generated 1-2 L30. Keep terrain, AI, props, projectiles and normal enemy drops.
#define init
global.b_phase = -1;
global.b_tick = 0;
global.b_x = [];
global.b_y = [];
global.b_native = 0;
global.b_added = 0;
global.b_layout = 0;
global.b_peak = 0;
global.b_shots = 0;
global.b_start_kills = 0;
global.b_old_floor = noone;
trace("[DESERT] INIT");

// Sample the actual room once, outside the measured interval. Farthest-point
// sampling spreads six encounters across the walkable parts of the level.
#define survey
var _xs = [];
var _ys = [];
var _dist = [];
var _px = Player.x;
var _py = Player.y;
var _hash = 0;
with (Floor) {
    _hash = (_hash + ((x * 31 + y * 17) * (x * 13 + y * 47)) mod 1000003) mod 1000003;
    if (collision_rectangle(x - 9, y - 9, x + 9, y + 9, Wall, false, false) == noone) {
        array_push(_xs, x);
        array_push(_ys, y);
        array_push(_dist, point_distance(x, y, _px, _py));
    }
}
global.b_layout = _hash;
var _n = array_length(_xs);
for (var _k = 0; _k < 6; _k += 1) {
    var _best = -1;
    var _span = 0;
    for (var _i = 0; _i < _n; _i += 1) {
        if (_dist[_i] > _span) {
            _best = _i;
            _span = _dist[_i];
        }
    }
    if (_best < 0) break;
    var _x = _xs[_best];
    var _y = _ys[_best];
    array_push(global.b_x, _x);
    array_push(global.b_y, _y);
    for (var _j = 0; _j < _n; _j += 1) {
        _dist[_j] = min(_dist[_j], point_distance(_x, _y, _xs[_j], _ys[_j]));
    }
}

// Top up only if the generated population is small. Use distinct floor sites
// near the encounters, never the player spawn or a stack at one coordinate.
global.b_native = instance_number(GoldScorpion);
if (array_length(global.b_x) != 6) exit;
for (var _s = 0; _s < 12 - global.b_native; _s += 1) {
    var _site = _s mod array_length(global.b_x);
    var _pick = -1;
    var _score = 999999;
    for (var _f = 0; _f < _n; _f += 1) {
        var _d = point_distance(_xs[_f], _ys[_f], global.b_x[_site], global.b_y[_site]);
        if (_d < 64 || abs(_d - 112) >= _score) continue;
        if (point_distance(_xs[_f], _ys[_f], _px, _py) < 96) continue;
        if (position_meeting(_xs[_f], _ys[_f], enemy)) continue;
        _pick = _f;
        _score = abs(_d - 112);
    }
    if (_pick < 0) break;
    var _g = instance_create(_xs[_pick], _ys[_pick], GoldScorpion);
    if (instance_exists(_g)) global.b_added += 1;
    _n -= 1;
    _xs[_pick] = _xs[_n];
    _ys[_pick] = _ys[_n];
}

// Find a live target. Prefer nearby Golden Scorpions with a clear line,
// then other visible enemies, then a target behind destructible terrain.
#define desert_fire
var _px = Player.x;
var _py = Player.y;
var _target = noone;
var _best = 999999;
with (enemy) {
    if (my_health > 0) {
        var _distance = point_distance(_px, _py, x, y);
        var _score = _distance;
        if (object_index == GoldScorpion && _distance <= 240) _score -= 240;
        if (_score < _best) {
            if (collision_line(_px, _py, x, y, Wall, false, false) != noone) _score += 10000;
            if (_score < _best) {
                _best = _score;
                _target = id;
            }
        }
    }
}
if (!instance_exists(_target)) exit;
with (Player) {
    // Benchmark cadence overrides the cooldown and energy budget. The game
    // handles the shot, collisions, damage, deaths and drops.
    wep = wep_super_plasma_cannon;
    var _type = weapon_get_type(wep);
    ammo[_type] = typ_amax[_type];
    reload = 0;
    wkick = 0;
    can_shoot = 1;
    gunangle = point_direction(x, y, _target.x, _target.y);
    var _before = instance_number(PlasmaHuge);
    player_fire(gunangle);
    if (instance_number(PlasmaHuge) > _before) global.b_shots += 1;
}

#define record_area(tag)
trace("[DESERT] " + tag
    + " tick=" + string(global.b_tick)
    + " area=" + string(GameCont.area) + "-" + string(GameCont.subarea)
    + " loop=" + string(GameCont.loops)
    + " hard=" + string(GameCont.hard)
    + " seed=30102 layout=" + string(global.b_layout)
    + " sites=" + string(array_length(global.b_x))
    + " floor=" + string(instance_number(Floor))
    + " walls=" + string(instance_number(Wall))
    + " enemies=" + string(instance_number(enemy))
    + " native=" + string(global.b_native)
    + " added=" + string(global.b_added)
    + " gold=" + string(instance_number(GoldScorpion))
    + " blood=" + string(GameCont.crown == crwn_blood)
    + " laser=" + string(skill_get(mut_laser_brain))
    + " scarier=" + string(skill_get(mut_scarier_face))
    + " shots=" + string(global.b_shots)
    + " kills=" + string(GameCont.kills - global.b_start_kills)
    + " proj=" + string(instance_number(projectile))
    + " peak=" + string(global.b_peak)
    + " x=" + string(round(Player.x)) + " y=" + string(round(Player.y)));

#define step
if (global.b_phase == 2) exit;
if (global.b_phase == -1) {
    if (!instance_exists(Player) || instance_exists(GenCont)) exit;
    if (instance_exists(Floor)) global.b_old_floor = Floor.id;
    with (Vlambeer) instance_delete(self);
    game_set_seed(30102);
    // Same difficulty delta as the bundled debug mod's goto from the opening desert.
    GameCont.hard += (30 - GameCont.loops) * 16 + 2 - GameCont.subarea;
    GameCont.loops = 30;
    GameCont.area = 1;
    GameCont.subarea = 2;
    // Apply the crown and mutations before the generator populates the room.
    GameCont.crown = crwn_blood;
    if (!instance_exists(Crown)) instance_create(Player.x, Player.y, Crown);
    skill_set(mut_laser_brain, true);
    skill_set(mut_scarier_face, true);
    with (Player) { my_health = 999999; maxhealth = 999999; }
    global.b_phase = 0;
    trace("[DESERT] GENERATE blood=" + string(GameCont.crown == crwn_blood));
    instance_create(0, 0, Vlambeer);
    exit;
}
if (instance_exists(GenCont)) {
    // A generation pass is in progress. Wait for the new room to settle.
    global.b_old_floor = noone;
    exit;
}
if (!instance_exists(Player)) exit;
with (Player) {
    my_health = 999999;
    maxhealth = 999999;
    nexthurt = current_frame + 100;
}
if (global.b_phase == 0) {
    // A deferred transition can leave the original room visible for a step.
    if (instance_exists(global.b_old_floor)) exit;
    if (instance_number(Floor) <= 10 || instance_number(enemy) == 0) exit;
    survey();
    global.b_start_kills = GameCont.kills;
    if (array_length(global.b_x) != 6 || instance_number(GoldScorpion) == 0) {
        record_area("SETUP_FAILED");
        global.b_phase = 2;
        exit;
    }
    global.b_phase = 1;
    record_area("BEGIN");
    exit;
}

// Start each 60-tick leg on a different open tile. Normal movement between
// jumps lets the camera, enemies and line-of-sight queries follow the player.
var _leg = floor(global.b_tick / 60);
var _dest = (_leg + 1) mod 6;
with (Player) {
    if (global.b_tick mod 60 == 0) {
        x = global.b_x[_leg];
        y = global.b_y[_leg];
        speed = 0;
    }
    mp_potential_step(global.b_x[_dest], global.b_y[_dest], 4, false);
}
// Two aimed shots per site, with 25 ticks for the last shot to resolve.
if (global.b_tick mod 30 == 5) desert_fire();
global.b_tick += 1;
global.b_peak = max(global.b_peak, instance_number(projectile));
if (global.b_tick mod 60 == 0) record_area("LEG");
if (global.b_tick >= 360) {
    record_area("DESERT_DONE");
    global.b_phase = 2;
}
