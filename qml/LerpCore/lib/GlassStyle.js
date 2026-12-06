.pragma library
// Liquid Glass sheet presets (Settings > Appearance > Liquid Glass). Each preset writes the glass
// sliders below; any other combination reads as "custom". Values are the settings' own units:
// blur and windowBlur in slider steps (GlassPolicy draws blur at 1.4 px per step), opacity, rim,
// liquid and frostMenuTint in 0..1 (frostMenuTint -1 = menus follow Tint).

var PRESETS = ["lerp", "wacos", "tahoe"];
var KEYS = ["blur", "opacity", "frostMenuTint", "rim", "liquid", "windowBlur"];

// Lerp: the shipped defaults (core settings/schema/defaults.json).
var DEFAULTS = { blur: 5, opacity: 0.42, frostMenuTint: 0.58, rim: 0.45, liquid: 1.0, windowBlur: 40 };

var VALUES = {
    lerp: DEFAULTS,
    // WacOS: its 6 px glass blur (6 / 1.4 -> 4) and 0.39 base tint, as in DockStyle's WacOS source.
    // Rim, refraction, menu tint and window blur have no WacOS counterpart: Lerp values.
    wacos: { blur: 4, opacity: 0.39, frostMenuTint: 0.58, rim: 0.45, liquid: 1.0, windowBlur: 40 },
    // macOS Tahoe 26.7.3 NSMenu glassBackground (tahoe-ui-pipeline.md section 2): fill 0.4, menus
    // follow Tint, key/fill highlight amount 0.5, refraction blur radius 4 at backdrop scale 0.25
    // (about 16 px at full size -> 11). Refraction strength and window blur are Lerp values.
    tahoe: { blur: 11, opacity: 0.40, frostMenuTint: -1, rim: 0.5, liquid: 1.0, windowBlur: 40 }
};

function num(v, fallback) { var n = Number(v); return v === undefined || v === null || v === "" || isNaN(n) ? fallback : n; }

function values(name) { return VALUES[name] || null; }

// Settings a preset writes.
function presetPatch(name) {
    var v = VALUES[name], o = {};
    if (!v) return o;
    for (var i = 0; i < KEYS.length; i++) o[KEYS[i]] = v[KEYS[i]];
    return o;
}

// The preset the glass settings match (missing keys read as their defaults), or "custom".
function current(glass) {
    var g = glass || {};
    for (var p = 0; p < PRESETS.length; p++) {
        var v = VALUES[PRESETS[p]], same = true;
        for (var i = 0; i < KEYS.length && same; i++) {
            var k = KEYS[i];
            if (Math.abs(num(g[k], DEFAULTS[k]) - v[k]) > 1e-3) same = false;
        }
        if (same) return PRESETS[p];
    }
    return "custom";
}

if (typeof module !== "undefined") module.exports = { PRESETS: PRESETS, KEYS: KEYS, DEFAULTS: DEFAULTS, values: values, presetPatch: presetPatch, current: current };
