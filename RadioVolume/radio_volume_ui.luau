--!nonstrict
-- radio_volume_ui.luau - the game's own look for RadioVolume.asi.
-- Copyright (c) 2026 LoronsoDev - MIT License (see LICENSE)
--
-- RadioVolume.asi (plugins/) changes the radio volume and sends
-- "radio_volume:state" { held, pad, vol, max, changed, up, down, kup, kdown, fin, fout }.
-- While the radio wheel is open this draws, under the station / song lines of the
-- game's radio panel and in the same style as its LB ---- RB station slider:
--
--            VOLUME 60%
--      (B) -------[]------- (Y)        (keyboard: [v] ... [^])
--
-- The word follows the game's language. It fades in and out with the radio wheel
-- (FadeInMs / FadeOutMs in RadioVolume.ini). It says "radio_volume:ui_ready" every
-- second, so the plugin keeps its plain overlay off while this script runs.

local UI = require("ui_kit")
local Draw = require("ui_kit_draw")
local Look = require("ui_kit_look")

-- layout in kit units (the screen is 1080 high), measured on the game's radio panel
local LABEL_CAP_TOP = 318      -- under the artist line (which ends at ~292)
local LABEL_CAP = 17           -- the song lines' cap height
local ROW_MID = 356            -- the slider row's middle
local TRACK_W = 202            -- the LB/RB track's width
local TRACK_H = 3
local THUMB_W, THUMB_H = 12, 6
local ICON_H = 22
local ICON_GAP = 17            -- icon edge to track edge, as LB/RB
local KEY_H = 20

local HELD_GRACE = 0.6         -- seconds without news before "held" is taken as over

-- The word in the game's language. GTA VI's LOCALIZATION::GET_CURRENT_LANGUAGE returns
-- the hash of the language code (joaat("es") for Spanish); GTA V-style small ids are kept
-- too. `ascii` is used while the kit draws with its own font (basic Latin only): nil
-- there shows the percentage alone.
local WORD = {
    en = { full = "VOLUME",     ascii = "VOLUME" },
    fr = { full = "VOLUME",     ascii = "VOLUME" },
    de = { full = "LAUTSTÄRKE", ascii = nil },
    it = { full = "VOLUME",     ascii = "VOLUME" },
    es = { full = "VOLUMEN",    ascii = "VOLUMEN" },
    pt = { full = "VOLUME",     ascii = "VOLUME" },
    pl = { full = "GŁOŚNOŚĆ",   ascii = nil },
    ru = { full = "ГРОМКОСТЬ",  ascii = nil },
    ko = { full = "볼륨",        ascii = nil },
    ja = { full = "音量",        ascii = nil },
    zh = { full = "音量",        ascii = nil },
    tr = { full = "SES",        ascii = "SES" },
}
local CODES = {
    en = { "en", "en-us", "en-gb", "en_us", "en_gb", "american", "english" },
    fr = { "fr", "fr-fr", "fr_fr", "french" },
    de = { "de", "de-de", "de_de", "german" },
    it = { "it", "it-it", "it_it", "italian" },
    es = { "es", "es-es", "es_es", "es-mx", "es_mx", "es-419", "mx", "mex", "spanish", "mexican" },
    pt = { "pt", "pt-br", "pt_br", "pt-pt", "br", "portuguese", "brazilian" },
    pl = { "pl", "pl-pl", "pl_pl", "polish" },
    ru = { "ru", "ru-ru", "ru_ru", "russian" },
    ko = { "ko", "ko-kr", "ko_kr", "kr", "korean" },
    ja = { "ja", "ja-jp", "ja_jp", "jp", "japanese" },
    zh = { "zh", "zh-cn", "zh-tw", "zh_cn", "zh_tw", "zh-hans", "zh-hant", "chs", "cht", "cn", "tw", "chinese", "chinesesimp", "chinesetrad" },
    tr = { "tr", "tr-tr", "tr_tr", "turkish" },
}
local GTA5_IDS = { [0] = "en", [1] = "fr", [2] = "de", [3] = "it", [4] = "es", [5] = "pt", [6] = "pl",
    [7] = "ru", [8] = "ko", [9] = "zh", [10] = "ja", [11] = "es", [12] = "zh" }
local function u32(n: number): number
    return n % 4294967296
end
local BY_HASH: { [number]: string } = {}
if type(vise.joaat) == "function" then
    for lang, list in pairs(CODES) do
        for _, code in ipairs(list) do
            local ok, h = pcall(vise.joaat, code)
            if ok and type(h) == "number" then BY_HASH[u32(h)] = lang end
        end
    end
end
local function lang_of(id: number?): string?
    if id == nil then return nil end
    return GTA5_IDS[id] or BY_HASH[u32(id)]
end
local FALLBACK = WORD.en

local state = { held = false, pad = true, vol = -1, max = 10, at = -100,
    up = "btn_y", down = "btn_b", kup = "Up", kdown = "Down", fin = 0.15, fout = 0.20 }
local alpha = 0
local lang_id: number? = nil
local lang_checked_at = -100

-- game time, summed from the ticks (stops while the game is paused)
local game_time = 0
local function now(): number
    return game_time
end

local function field(p, name: string)
    if type(p) == "table" then return p[name] end
    if type(p) == "string" then
        local q = string.match(p, '"' .. name .. '"%s*:%s*"([^"]*)"')
        if q ~= nil then return q end
        local v = string.match(p, '"' .. name .. '"%s*:%s*([%w%-%.]+)')
        if v == "true" then return true elseif v == "false" then return false end
        return tonumber(v)
    end
    return nil
end

vise.events.on("radio_volume:state", function(p)
    local held = field(p, "held")
    if held == nil then return end
    state.held = held == true
    if state.held then state.pad = field(p, "pad") == true end
    state.vol = field(p, "vol") or state.vol
    state.max = field(p, "max") or state.max
    for _, k in ipairs({ "up", "down", "kup", "kdown" }) do
        local v = field(p, k)
        if type(v) == "string" and v ~= "" then state[k] = v end
    end
    local fin, fout = field(p, "fin"), field(p, "fout")
    if type(fin) == "number" then state.fin = math.max(fin, 0) / 1000 end
    if type(fout) == "number" then state.fout = math.max(fout, 0) / 1000 end
    state.at = now()
end)

-- the game's language, asked on the script tick every few seconds (it can change in the settings)
local function poll_language()
    local t = now()
    if t - lang_checked_at < 5 then return end
    lang_checked_at = t
    if not (vise.native and vise.native.available and vise.native.available() == true) then return end
    local ok, id = pcall(vise.native.call, "LOCALIZATION::GET_CURRENT_LANGUAGE", "->i32")
    if ok and type(id) == "number" and id ~= lang_id then
        lang_id = id
        local lang = lang_of(id)
        vise.log(string.format("radio_volume_ui: game language id %d (%s)", id,
            if lang then lang .. ", " .. WORD[lang].full else "unknown, English"))
    end
end

local function label_text(pct: number): string
    local lang = lang_of(lang_id)
    local w = (lang ~= nil and WORD[lang]) or FALLBACK
    local word = if Draw.font_source() == "game" then w.full else w.ascii
    if word == nil then return string.format("%d%%", pct) end
    return string.format("%s %d%%", word, pct)
end

local function tint(c: { number }, a: number): { number }
    return { c[1], c[2], c[3], c[4] * a }
end

-- a keyboard key in the same size as a pad button: a thin frame with an arrow
-- for the arrow keys, or the key's name for any other key
local SHORT = { PageUp = "PGUP", PageDown = "PGDN", Insert = "INS", Delete = "DEL", Subtract = "-", Add = "+",
    NumpadPlus = "+", NumpadMinus = "-", Space = "SPACE", Home = "HOME", End = "END", Tab = "TAB" }
local ARROW = { Up = 180, Down = 0, Left = 90, Right = 270 }
local function key_width(name: string): number
    if ARROW[name] ~= nil then return KEY_H end
    local label = SHORT[name] or string.upper(name)
    local size = Draw.cap_size(KEY_H * 0.45, "heavy")
    return math.max(KEY_H, Draw.measure(label, size, "heavy") + KEY_H * 0.6)
end
local function key(x: number, mid: number, name: string, a: number): number
    local w = key_width(name)
    local white = { 255, 255, 255, a }
    Draw.frame(x, mid - KEY_H / 2, w, KEY_H, 1.5, white)
    local turn = ARROW[name]
    if turn ~= nil then
        local s = KEY_H * 0.42
        Draw.shape("tri_down", x + (w - s) / 2, mid - s / 2, s, s, white, if turn ~= 0 then turn else nil)
    else
        local label = SHORT[name] or string.upper(name)
        local cap = KEY_H * 0.45
        Draw.text(label, x + w / 2, mid - cap / 2, { size = Draw.cap_size(cap, "heavy"), face = "heavy",
            color = white, align = "center", capline = true })
    end
    return w
end

-- The game's own button pictures take the fade as a tint. The kit's drawn stand-ins
-- (used while VISE has not got the game's icons) fade only their face, so those are
-- drawn here the same way, with every part faded.
local DISC = { btn_a = "A", btn_b = "B", btn_x = "X", btn_y = "Y" }
local PILL = { btn_lb = "LB", btn_rb = "RB" }
local function button(name: string, x: number, mid: number, a: number): number
    local bw, bh = Draw.button_size(name, ICON_H)
    local y = mid - bh / 2
    local ink, face = { 28, 28, 33, a }, { 249, 249, 249, a }
    local ring = bh / 15
    if Draw.font_source() == "game" or (DISC[name] == nil and PILL[name] == nil) then
        Draw.icon(name, x, y, bw, bh, { 255, 255, 255, a })
    elseif PILL[name] ~= nil then
        Draw.round_rect(x, y, bw, bh, bh * 0.3, ink)
        Draw.round_rect(x + ring, y + ring, bw - ring * 2, bh - ring * 2, bh * 0.25, face)
        Draw.text(PILL[name], x + bw / 2, y + bh * 0.16, { size = bh * 0.72, face = "heavy", color = ink, align = "center" })
    else
        Draw.shape("circle", x, y, bw, bh, ink)
        Draw.shape("circle", x + ring, y + ring, bw - ring * 2, bh - ring * 2, face)
        local size = bh * 0.66
        Draw.text(DISC[name], x + bw / 2, mid - size * 0.55, { size = size, face = "heavy", color = ink, align = "center" })
    end
    return bw
end

local function icon_width(pad: boolean, name: string): number
    if not pad then return key_width(name) end
    local bw = Draw.button_size(name, ICON_H)
    return bw
end

UI.hud(function(dt: number)
    -- fade with the wheel: in while it is open, out from the moment it closes
    local open = state.held and now() - state.at <= HELD_GRACE and state.vol >= 0
    if open then
        alpha = if state.fin <= 0 then 1 else math.min(1, alpha + dt / state.fin)
    else
        alpha = if state.fout <= 0 then 0 else math.max(0, alpha - dt / state.fout)
    end
    if alpha <= 0 or state.vol < 0 then return end
    local a = alpha

    local cx = Draw.width() / 2
    local pct = math.floor(state.vol * 100 / math.max(state.max, 1) + 0.5)

    -- label, in the song lines' face and size, with the game's dark edge round the words
    local size = Draw.cap_size(LABEL_CAP, "heavy")
    local text = label_text(pct)
    local o, tr = Look.hints.outline * LABEL_CAP / Look.hints.cap, Look.hints.tracking
    local oc = Look.colors.outline
    local edge = { oc[1], oc[2], oc[3], (oc[4] or 1) * a }
    for _, d in ipairs({ { -o, -o }, { o, -o }, { -o, o }, { o, o }, { 0, -o }, { 0, o }, { -o, 0 }, { o, 0 } }) do
        Draw.text(text, cx + d[1], LABEL_CAP_TOP + d[2], { size = size, face = "heavy", color = edge, align = "center",
            capline = true, tracking = tr })
    end
    Draw.text(text, cx, LABEL_CAP_TOP, { size = size, face = "heavy", color = { 255, 255, 255, a }, align = "center",
        capline = true, tracking = tr })

    -- slider row: [down] ---[]--- [up], like LB ---- RB
    local tx = cx - TRACK_W / 2
    Draw.rect(tx, ROW_MID - TRACK_H / 2, TRACK_W, TRACK_H, tint({ 120, 120, 120, 0.9 }, a))
    local t = math.clamp(state.vol / math.max(state.max, 1), 0, 1)
    Draw.rect(tx + t * (TRACK_W - THUMB_W), ROW_MID - THUMB_H / 2, THUMB_W, THUMB_H, { 255, 255, 255, a })

    local down_name = if state.pad then state.down else state.kdown
    local up_name = if state.pad then state.up else state.kup
    local left_x = tx - ICON_GAP - icon_width(state.pad, down_name)
    local right_x = tx + TRACK_W + ICON_GAP
    if state.pad then
        button(down_name, left_x, ROW_MID, a)
        button(up_name, right_x, ROW_MID, a)
    else
        key(left_x, ROW_MID, down_name, a)
        key(right_x, ROW_MID, up_name, a)
    end
end)

local beat = 0
vise.on_tick(function(dt: number)
    game_time += dt
    poll_language()
    UI.tick(dt)
    beat += dt
    if beat >= 1 then
        beat = 0
        vise.events.emit("radio_volume:ui_ready")
    end
end)

vise.log("radio_volume_ui: ready (volume slider under the game's radio panel)")
