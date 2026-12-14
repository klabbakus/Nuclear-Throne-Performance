// /loadmod trik mode.mod.gml
// The bridge returns 2 only after it has handled this mod's request.
#define init
global.trik_enabled = mod_script_exists("mod", mod_current, "trik_enable_v1") == 2;
if global.trik_enabled {
    trace("trik mode enabled");
} else {
    trace("trik mode inactive. Check version.dll and your game version.");
}

#define cleanup
if global.trik_enabled {
    if mod_script_exists("mod", mod_current, "trik_disable_v1") == 2 {
        trace("trik mode disabled");
    } else {
        trace("Restart Nuclear Throne to finish disabling trik mode.");
    }
}

// These markers let the bridge verify this mod is actually loaded.
#define trik_enable_v1
return true;

#define trik_disable_v1
return true;
