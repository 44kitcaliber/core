.pragma library
// Dock appearance sources, mixed per category. Each category (shader, tint, rim, geometry) follows
// one source: "lerp" (the original Lerp Dock), "wacos" (WacOS's Dock glass), "tahoe" (measured on
// macOS Tahoe 26.7.3) or "custom" (the dock.custom* settings). Lengths are logical pixels.
// -1 means "inherit": the compositor's global decoration:lerp_liquid value, or the glass Tint.

var SOURCES = ["lerp", "wacos", "tahoe", "custom"];
var CATEGORIES = ["shader", "tint", "rim", "geometry"];
var STYLE_KEYS = { shader: "styleShader", tint: "styleTint", rim: "styleRim", geometry: "styleGeometry" };

function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, v)); }
function num(v, fallback) { var n = Number(v); return v === undefined || v === null || v === "" || isNaN(n) ? fallback : n; }

function sourceOf(dock, category) {
    var v = dock ? dock[STYLE_KEYS[category]] : undefined;
    return SOURCES.indexOf(v) >= 0 ? v : "lerp";
}

// The top-level "Dock style": the shared source, or "mixed" when categories differ.
function overall(dock) {
    var first = sourceOf(dock, CATEGORIES[0]);
    for (var i = 1; i < CATEGORIES.length; i++)
        if (sourceOf(dock, CATEGORIES[i]) !== first) return "mixed";
    return first;
}

// Edge-lens band and pull of the glassBackground filter, as WacOS reads them from the Tahoe layer
// tree: InnerRefractionHeight = 0.25 x H (20 px cap), InnerRefractionAmount = 0.8 x H (60 px cap).
function lensBezel(h) { return clamp(0.25 * h, 4, 20); }
function lensThickness(h) { return Math.min(0.8 * h, 60); }

// --- shader: blur, thickness, bezel, dispersion, profile ("inherit" | "convex" | "squircle")
var LERP_SHADER = { blur: -1, thickness: -1, bezel: -1, dispersion: -1, profile: "inherit" };

function shader(source, env, custom) {
    var h = num(env && env.h, 69);
    if (source === "wacos")
        return { blur: 6, thickness: lensThickness(h), bezel: lensBezel(h), dispersion: 0.10, profile: "squircle" };
    if (source === "tahoe")
        // glassBackground: inputBlurRadius 3 on a 0.5-scale backdrop; no dispersion inputs.
        return { blur: 6, thickness: lensThickness(h), bezel: lensBezel(h), dispersion: 0, profile: "squircle" };
    if (source === "custom") {
        var c = custom || {};
        return {
            blur: num(c.customBlur, 6), thickness: num(c.customThickness, lensThickness(h)), bezel: num(c.customBezel, lensBezel(h)),
            dispersion: num(c.customDispersion, 0), profile: c.customProfile === "convex" ? "convex" : "squircle"
        };
    }
    return LERP_SHADER;
}

// --- tint: tint (-1 follows the glass Tint), tintColor ("" = compositor/auto), saturation, veil, grain
function wacosTint(env) {
    var k = clamp(num(env && env.tintK, 0.5), 0, 1);
    var a = 0.39;
    a = k < 0.5 ? a * 2 * k : a + (1 - a) * (k - 0.5) * 1.4;
    if (env && env.iconStyle === "tinted") a += (1 - a) * 0.25;
    return clamp(a, 0, 1);
}

function tint(source, env, custom) {
    var dark = !env || env.dark !== false;
    var userColor = env && env.userTintColor ? env.userTintColor : "";
    if (source === "wacos")
        return {
            tint: wacosTint(env),
            tintColor: userColor || (dark ? "#47474a" : "#8f8f91"),
            saturation: env && env.frost ? 1.65 : 1.8,
            veil: 0.05 * Math.min(1, 2 * clamp(num(env && env.tintK, 0.5), 0, 1)),
            grain: 0.0125
        };
    if (source === "tahoe")
        // Face colour matrix: saturation 1.06 dark / 1.05 light; the 10% fill follows the glass Tint.
        return { tint: -1, tintColor: "", saturation: dark ? 1.06 : 1.05, veil: 0, grain: 0 };
    if (source === "custom") {
        var c = custom || {};
        return {
            tint: num(c.customTint, -1), tintColor: typeof c.customTintColor === "string" ? c.customTintColor : "",
            saturation: num(c.customSaturation, -1), veil: num(c.customVeil, 0), grain: num(c.customGrain, -1)
        };
    }
    return { tint: -1, tintColor: "", saturation: -1, veil: 0, grain: -1 };
}

// --- rim: compositor rim (-1 inherit), dark outline alpha, top/bottom highlight alpha, menuBorder
function rim(source, env, custom) {
    var dark = !env || env.dark !== false;
    var frost = env && env.frost;
    if (source === "wacos") {
        var spec = frost ? 1 : 0.3;
        return {
            rim: -1,
            outline: frost ? (dark ? 0.38 : 0.10) : (dark ? 0.18 : 0.03),
            highlight: (dark ? 0.24 : 0.42) * spec,
            menuBorder: false
        };
    }
    if (source === "tahoe")
        // No stroke on the Dock's SDF element; its key/fill highlight is the compositor rim.
        return { rim: -1, outline: 0, highlight: 0, menuBorder: false };
    if (source === "custom") {
        var c = custom || {};
        return { rim: num(c.customRim, -1), outline: num(c.customOutline, 0), highlight: num(c.customHighlight, 0), menuBorder: c.customMenuBorder === true };
    }
    return { rim: -1, outline: 0, highlight: 0, menuBorder: true };
}

// --- geometry: sizes written to the Dock settings when a source is picked, plus padding rules.
var PRESET_SIZES = {
    lerp: { iconSize: 52, spacing: 6, margin: 6, cornerRadius: 18 },
    wacos: { iconSize: 48, spacing: 3, margin: 5, cornerRadius: 19 },
    // Default Dock: 64 pt icons on 68 pt tiles, 10 pt padding, 5 pt above the screen edge, radius 28.
    tahoe: { iconSize: 64, spacing: 4, margin: 5, cornerRadius: 28 }
};

function presetSizes(source) { return PRESET_SIZES[source] || null; }

function pads(source, iconSize, custom) {
    var s = num(iconSize, 52);
    if (source === "wacos")
        return { h: Math.round(s * 0.125), top: Math.round(s * 0.156), bottom: Math.round(s * 0.148) };
    if (source === "tahoe")
        return { h: Math.round(s * 10 / 64), top: Math.round(s * 10 / 64), bottom: Math.round(s * 10 / 64) };
    if (source === "custom") {
        var c = custom || {};
        return { h: num(c.customPadH, 10), top: num(c.customPadTop, 8), bottom: num(c.customPadBottom, 9) };
    }
    return { h: 10, top: 8, bottom: 9 };
}

// Settings that picking `source` for `category` writes. "custom" is prefilled from `from` (the
// source selected before), resolved in `env`; env.lerp may carry estimates of the global values.
function pickPatch(category, source, from, env, dock) {
    var o = {};
    o[STYLE_KEYS[category]] = source;
    if (category === "geometry" && source !== "custom") {
        var sizes = presetSizes(source);
        for (var k in sizes) o[k] = sizes[k];
    }
    if (source === "custom" && from !== "custom") {
        var pre = prefill(category, from, env, dock);
        for (var p in pre) o[p] = pre[p];
    }
    return o;
}

function prefill(category, from, env, dock) {
    var lerp = (env && env.lerp) || {};
    if (category === "shader") {
        var s = shader(from, env, dock);
        var t = shader("tahoe", env);
        return {
            customBlur: s.blur >= 0 ? s.blur : num(lerp.blur, t.blur),
            customThickness: s.thickness >= 0 ? s.thickness : num(lerp.thickness, t.thickness),
            customBezel: s.bezel >= 0 ? s.bezel : num(lerp.bezel, t.bezel),
            customDispersion: s.dispersion >= 0 ? s.dispersion : num(lerp.dispersion, 0),
            customProfile: s.profile === "squircle" ? "squircle" : "convex"
        };
    }
    if (category === "tint") {
        var m = tint(from, env, dock);
        return {
            customTint: m.tint, customTintColor: m.tintColor,
            customSaturation: m.saturation >= 0 ? m.saturation : num(lerp.saturation, 1),
            customVeil: m.veil, customGrain: m.grain >= 0 ? m.grain : num(lerp.grain, 0)
        };
    }
    if (category === "rim") {
        var r = rim(from, env, dock);
        return {
            customRim: r.rim >= 0 ? r.rim : num(lerp.rim, 1), customOutline: r.outline,
            customHighlight: r.highlight, customMenuBorder: r.menuBorder
        };
    }
    var size = dock && dock.iconSize !== undefined ? dock.iconSize : 52;
    var p = pads(from, size, dock);
    return { customPadH: p.h, customPadTop: p.top, customPadBottom: p.bottom };
}

// Top-level preset: every category follows `source`.
function presetPatch(source, env, dock) {
    var o = {};
    for (var i = 0; i < CATEGORIES.length; i++) {
        var c = CATEGORIES[i];
        var part = pickPatch(c, source, sourceOf(dock, c), env, dock);
        for (var k in part) o[k] = part[k];
    }
    return o;
}

if (typeof module !== "undefined" && module.exports) {
    module.exports = {
        SOURCES: SOURCES, CATEGORIES: CATEGORIES, STYLE_KEYS: STYLE_KEYS,
        sourceOf: sourceOf, overall: overall, shader: shader, tint: tint, rim: rim,
        presetSizes: presetSizes, pads: pads, pickPatch: pickPatch, prefill: prefill, presetPatch: presetPatch,
        lensBezel: lensBezel, lensThickness: lensThickness, wacosTint: wacosTint
    };
}
