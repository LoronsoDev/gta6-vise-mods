// ImmersiveLights.asi - a VISE plugin for GTA VI 1.0.2.1: your car keeps its brake lights on while
// it stands still, as a real driver holds the brake at a red light.
// Copyright (c) 2026 LoronsoDev - MIT License (see LICENSE)
//
// Nothing to press. While your car stands still with the engine running its brake lights stay
// on; once it moves (or the engine is off, or you get out) they are the game's again.
// Optional (Handbrake=1): they also come on while you hold the handbrake, moving or not.
// Settings in plugins\ImmersiveLights\ImmersiveLights.ini and in VISE Menu; Ctrl+Shift+L
// switches it on and off.
//
// Native signatures were read from the 1.0.2.1 handlers (entity handles are 16 bytes = two
// argument slots):
//   VEHICLE::SET_VEHICLE_BRAKE_LIGHTS(handle16, bool): a request the game takes while it is made,
//     so it is repeated every frame while wanted and released with false.
//   VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING(handle16) -> bool, ENTITY::GET_ENTITY_SPEED(handle16)
//     -> float m/s.
//   VEHICLE::GET_PED_IN_VEHICLE_SEAT(handle16, i32 seat) -> handle16 (-1 = driver).
//   PAD::IS_CONTROL_PRESSED(i32 pad, u32 joaat of the control's name) -> bool.

#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "vise.h"
#include "vise_menu_ext.h"

namespace {

constexpr int kPollMs = 500;                // settings, hotkey and menu
constexpr float kStoppedMs = 0.5f;          // below this the car is standing still

struct Native { const char* name; uint64_t hash; };
Native N_PLAYER_PED  {"PLAYER::PLAYER_PED_ID",                      0x6471F11FF69D8A77ull};
Native N_VEH_USING   {"PED::GET_VEHICLE_PED_IS_USING",              0xE5D157829F6B52FEull};
Native N_SPEED       {"ENTITY::GET_ENTITY_SPEED",                   0x5ACC207E04945AEFull};
Native N_ENG_RUN     {"VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING",     0xD33613CFE552CF8Aull};
Native N_BRAKE_LIGHT {"VEHICLE::SET_VEHICLE_BRAKE_LIGHTS",          0x50DA6AD7E0691AF6ull};
Native N_PED_IN_SEAT {"VEHICLE::GET_PED_IN_VEHICLE_SEAT",          0x8F49AC9944BF22DDull};
Native N_PRESSED     {"PAD::IS_CONTROL_PRESSED",                    0x6A8DA5B50C5DE432ull};
Native* kAll[] = {&N_PLAYER_PED, &N_VEH_USING, &N_SPEED, &N_ENG_RUN, &N_BRAKE_LIGHT, &N_PED_IN_SEAT, &N_PRESSED};

// the game's id for a control: joaat of its lower-case name
constexpr uint32_t Joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; s++) {
        h += (uint8_t)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
        h += h << 10; h ^= h >> 6;
    }
    h += h << 3; h ^= h >> 11; h += h << 15;
    return h;
}
constexpr uint32_t kHandbrakeControl = Joaat("INPUT_VEH_HANDBRAKE");

const vise_host_api_v1* g_host = nullptr;
vise_handle_t g_script{};
std::atomic<bool> g_enabled{true};
std::atomic<bool> g_handbrake{false};       // also light them while the handbrake is held
std::atomic<bool> g_running{true};
bool g_broken = false;

void Log(vise_log_level_t lvl, const char* fmt, ...) {
    if (!g_host) return;
    char buf[512];
    va_list ap; va_start(ap, fmt);
    int n = _vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, ap);
    va_end(ap);
    if (n < 0) n = (int)strlen(buf);
    g_host->log(g_host->ctx, lvl, vise_str_view_t{buf, (size_t)n});
}
void Break(const char* why) {
    if (!g_broken) { g_broken = true; Log(VISE_LOG_WARN, "ImmersiveLights: turned off: %s", why); }
}

// ----------------------------------------------------------------- natives --
struct Handle {
    uint64_t lo = 0, hi = 0;
    bool valid() const { return lo || hi; }
    bool operator==(const Handle& o) const { return lo == o.lo && hi == o.hi; }
};

bool Call(const Native& n, std::initializer_list<uint64_t> args, vise_native_ctx_v1& c) {
    if (g_broken) return false;
    memset(&c, 0, sizeof(c));
    c.size = sizeof(c);
    c.arg_count = (uint32_t)args.size();
    uint32_t i = 0;
    for (uint64_t a : args) c.args[i++] = a;
    vise_status_t st = g_host->invoke_native(g_host->ctx, n.hash, &c);
    if (st != VISE_OK) { Log(VISE_LOG_WARN, "ImmersiveLights: %s -> %s", n.name, vise_status_name(st)); Break("a native call failed"); return false; }
    return true;
}
float RFloat(const vise_native_ctx_v1& c) { float f; memcpy(&f, c.returns, 4); return f; }
bool Bool(const Native& n, const Handle& h) { vise_native_ctx_v1 c; return Call(n, {h.lo, h.hi}, c) && (c.returns[0] & 0xFF); }
float Float(const Native& n, const Handle& h, float fallback) {
    vise_native_ctx_v1 c;
    if (!Call(n, {h.lo, h.hi}, c)) return fallback;
    float f = RFloat(c);
    return std::isfinite(f) ? f : fallback;
}
void BrakeLights(const Handle& h, bool on) {
    vise_native_ctx_v1 c;
    Call(N_BRAKE_LIGHT, {h.lo, h.hi, on ? 1u : 0u}, c);
}

// ------------------------------------------------------------------- logic --
// A driver holds the brake while the car stands still with the engine running. handbrakeHeld is
// only ever true with the Handbrake setting on.
bool WantsBrakeLights(float speedMs, bool engineRunning, bool handbrakeHeld) {
    return engineRunning && (speedMs < kStoppedMs || handbrakeHeld);
}

Handle g_veh;          // the player's car
bool g_held = false;   // we are making the brake light request for it

void Release() {
    if (g_veh.valid() && g_held && !g_broken) BrakeLights(g_veh, false);
    g_veh = Handle{}; g_held = false;
}

// The control says nothing about who drives: as a passenger the same button is not a handbrake.
bool HoldsHandbrake(const Handle& ped, const Handle& veh) {
    vise_native_ctx_v1 c;
    if (!Call(N_PRESSED, {0, kHandbrakeControl}, c) || !(c.returns[0] & 0xFF)) return false;
    if (!Call(N_PED_IN_SEAT, {veh.lo, veh.hi, (uint64_t)(int64_t)-1}, c)) return false;
    return Handle{c.returns[0], c.returns[1]} == ped;
}

void PlayerFrame() {
    vise_native_ctx_v1 c;
    if (!Call(N_PLAYER_PED, {}, c)) return;
    Handle ped{c.returns[0], c.returns[1]};
    if (!ped.valid() || !Call(N_VEH_USING, {ped.lo, ped.hi, 0}, c)) return;
    Handle veh{c.returns[0], c.returns[1]};
    if (!(veh == g_veh)) { Release(); g_veh = veh; }
    if (!veh.valid()) return;

    float speed = Float(N_SPEED, veh, 1.f);
    bool running = Bool(N_ENG_RUN, veh);
    bool handbrake = g_handbrake.load() && running && HoldsHandbrake(ped, veh);
    if (g_broken) return;
    if (WantsBrakeLights(speed, running, handbrake)) { BrakeLights(veh, true); g_held = true; }
    else if (g_held) { BrakeLights(veh, false); g_held = false; }
}

bool GameInFront() {
    HWND fg = GetForegroundWindow(); DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

// ---------------------------------------------------------------- settings --
// plugins\ImmersiveLights\ImmersiveLights.ini, written with the defaults the first time and
// read again whenever it changes (a couple of seconds, game running).
char g_iniPath[MAX_PATH] = {};
FILETIME g_iniTime = {};

const char kDefaultIni[] =
"; ImmersiveLights - your car keeps its brake lights on while it stands still (VISE plugin by LoronsoDev)\r\n"
"; Edit and save while the game runs: changes apply within about 2 seconds.\r\n"
"; With VISE Menu installed the same setting is under Extensions & Custom Menus.\r\n"
"\r\n"
"[ImmersiveLights]\r\n"
"; 1 = on, 0 = off (Ctrl+Shift+L toggles in game)\r\n"
"Enabled=1\r\n"
"; 1 = the brake lights also come on while you hold the handbrake, moving or not\r\n"
"Handbrake=0\r\n";

bool IniB(const char* key, bool def) {
    char buf[64];
    GetPrivateProfileStringA("ImmersiveLights", key, "", buf, sizeof(buf), g_iniPath);
    if (!buf[0]) return def;
    char* end = nullptr;
    float v = strtof(buf, &end);
    if (end == buf || !std::isfinite(v)) return def;
    return v >= 0.5f;
}

void SyncMenu();
void LoadSettings(bool first) {
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (!GetFileAttributesExA(g_iniPath, GetFileExInfoStandard, &fa)) {
        if (!first) return;
        FILE* f = nullptr;
        if (fopen_s(&f, g_iniPath, "wb") == 0 && f) { fwrite(kDefaultIni, 1, sizeof(kDefaultIni) - 1, f); fclose(f); }
        if (!GetFileAttributesExA(g_iniPath, GetFileExInfoStandard, &fa)) return;
    }
    if (!first && CompareFileTime(&fa.ftLastWriteTime, &g_iniTime) == 0) return;
    g_iniTime = fa.ftLastWriteTime;
    g_enabled = IniB("Enabled", true);
    g_handbrake = IniB("Handbrake", false);
    SyncMenu();
}

void InitSettingsPath() {
    HMODULE self = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)&InitSettingsPath, &self)) return;
    char path[MAX_PATH];
    if (!GetModuleFileNameA(self, path, MAX_PATH)) return;
    char* slash = strrchr(path, '\\'); if (!slash) return;
    *(slash + 1) = 0;
    // VISE loads plugins from shadow copies in plugins\.vise-hot (for hot reload): the
    // settings belong next to the real plugin, so step out of that folder
    size_t len = strlen(path);
    const char kHot[] = "\\.vise-hot\\";
    if (len >= sizeof(kHot) - 1 && _stricmp(path + len - (sizeof(kHot) - 1), kHot) == 0)
        path[len - (sizeof(kHot) - 2)] = 0;                // keep the backslash before ".vise-hot"
    char dir[MAX_PATH]; sprintf_s(dir, "%sImmersiveLights", path);
    CreateDirectoryA(dir, nullptr);
    sprintf_s(g_iniPath, "%s\\ImmersiveLights.ini", dir);
}

// ------------------------------------------------------------- VISE menu --
// A submenu under "Extensions & Custom Menus" in VISE Menu (F4 / Insert). Menu callbacks
// run on the overlay thread: they only write the ini and ask the script thread to reload,
// so the menu and the file always agree. Without vise-menu.asi nothing of this runs.
const vise_menu_ext_v1* g_menu = nullptr;
bool g_menuOn = false;
int g_menuTries = 0;
std::atomic<bool> g_reloadNow{false};
vise_menu_ext_handle_t g_mDummy = 0;   // rows nobody changes later (the API needs a handle out)
const char kPage[] = "loronsodev_immersivelights";
vise_menu_ext_handle_t g_mSub = 0, g_mEnabled = 0, g_mHandbrake = 0;

void IniPutI(const char* key, int v) {
    char b[32]; sprintf_s(b, "%d", v);
    if (g_iniPath[0]) WritePrivateProfileStringA("ImmersiveLights", key, b, g_iniPath);
    g_reloadNow = true;
}
void VISE_CALL OnEnabled(void*, int32_t v) { IniPutI("Enabled", v ? 1 : 0); }
void VISE_CALL OnHandbrake(void*, int32_t v) { IniPutI("Handbrake", v ? 1 : 0); }

const vise_menu_ext_v1* ResolveMenu() {
    HMODULE m = GetModuleHandleW(L"vise-menu.asi");
    if (!m) return nullptr;
    auto get = reinterpret_cast<vise_menu_get_ext_v1_fn>(GetProcAddress(m, "vise_menu_get_ext_v1"));
    const vise_menu_ext_v1* ext = get ? get() : nullptr;
    if (!vise_menu_ext_compatible(ext) || !vise_menu_ext_has_value_items(ext)) return nullptr;
    return ext;
}

void TryAttachMenu() {
    if (g_menuOn || g_menuTries > 60) return;      // vise-menu loads after us: try for about a minute
    g_menuTries++;
    const vise_menu_ext_v1* m = ResolveMenu();
    if (!m) return;
    if (m->register_submenu(kPage, "Immersive Lights", "Your car keeps its brake lights on while it stands still (LoronsoDev). Saved to ImmersiveLights.ini.", &g_mSub) != VISE_OK) return;
    g_menu = m;
    m->register_header(kPage, "Lights", &g_mDummy);
    m->register_toggle(kPage, "Brake lights when stopped", "Your car standing still with the engine running keeps its brake lights on, as if you held the brake (also Ctrl+Shift+L).",
                       g_enabled ? 1 : 0, OnEnabled, nullptr, &g_mEnabled);
    m->register_toggle(kPage, "Also with the handbrake", "The brake lights also come on while you hold the handbrake, moving or not.",
                       g_handbrake ? 1 : 0, OnHandbrake, nullptr, &g_mHandbrake);
    g_menuOn = true;
    Log(VISE_LOG_INFO, "ImmersiveLights: submenu added to VISE Menu (Extensions & Custom Menus)");
}

void SyncMenu() {
    if (!g_menuOn || !g_menu) return;
    if (g_mEnabled) g_menu->set_toggle_state(g_mEnabled, g_enabled ? 1 : 0);
    if (g_mHandbrake) g_menu->set_toggle_state(g_mHandbrake, g_handbrake ? 1 : 0);
}

void DetachMenu() {
    if (g_menuOn && g_menu && g_mSub) g_menu->unregister_submenu(g_mSub);
    g_menuOn = false; g_menu = nullptr;
}

int g_iniTick = 0;
void VISE_CALL Script(void*) {
    bool toggleWas = false;
    ULONGLONG lastStep = 0;
    while (g_running.load()) {
        g_host->script_wait(g_host->ctx, 0);
        if (!g_broken) {
            if (g_enabled.load()) PlayerFrame();
            else if (g_veh.valid()) Release();
        }

        ULONGLONG now = GetTickCount64();
        if (now - lastStep < (ULONGLONG)kPollMs) continue;
        lastStep = now;
        if (!g_menuOn && (g_iniTick % 2) == 0) TryAttachMenu();
        if (g_iniPath[0] && (g_reloadNow.exchange(false) || ++g_iniTick >= 4)) { g_iniTick = 0; LoadSettings(false); }
        bool toggle = GameInFront() && (GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                      (GetAsyncKeyState(VK_SHIFT) & 0x8000) && (GetAsyncKeyState('L') & 0x8000);
        if (toggle && !toggleWas) {
            g_enabled = !g_enabled.load();
            Log(VISE_LOG_INFO, "ImmersiveLights: %s", g_enabled.load() ? "on" : "off");
            IniPutI("Enabled", g_enabled.load() ? 1 : 0);
        }
        toggleWas = toggle;
    }
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    if (!vise_host_compatible(host) || !info) return VISE_ERR_ABI_MISMATCH;
    g_host = host;
    info->size = sizeof(*info);
    info->abi_major = VISE_ABI_MAJOR; info->abi_minor = VISE_ABI_MINOR;
    static const char kName[] = "Immersive Lights", kVer[] = "1.0.1", kAuthor[] = "LoronsoDev";
    info->name = {kName, sizeof(kName) - 1}; info->version = {kVer, sizeof(kVer) - 1}; info->author = {kAuthor, sizeof(kAuthor) - 1};

    // the hashes above were read for 1.0.2.1 and are called by hash; the names only serve this
    // check. Some VISE setups name a native differently (or not at all): note it and go on, a
    // native the game really lacks fails on its first call and turns the mod off cleanly
    for (Native* n : kAll) {
        uint64_t h = 0;
        if (host->resolve_native_name(host->ctx, {n->name, strlen(n->name)}, &h) != VISE_OK || h != n->hash)
            Log(VISE_LOG_INFO, "ImmersiveLights: VISE's native map does not list %s as 0x%016llX; using the hash", n->name, (unsigned long long)n->hash);
    }
    vise_target_image_info_v1 ti{}; ti.size = sizeof(ti);
    if (host->target_image(host->ctx, &ti) == VISE_OK && ti.build.len &&
        !(ti.build.len == 7 && memcmp(ti.build.data, "1.0.2.1", 7) == 0)) {
        Log(VISE_LOG_WARN, "ImmersiveLights: game build is not 1.0.2.1; not starting");
        return VISE_ERR_NOT_SUPPORTED;
    }
    InitSettingsPath();
    if (g_iniPath[0]) LoadSettings(true);
    if (host->register_script(host->ctx, Script, nullptr, &g_script) != VISE_OK) return VISE_ERR_UNAVAILABLE;
    Log(VISE_LOG_INFO, "ImmersiveLights 1.0.1 loaded (Ctrl+Shift+L toggles)");
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    g_running = false;
    DetachMenu();
    if (host && vise_handle_valid(g_script)) host->unregister_script(host->ctx, g_script);
    g_host = nullptr;
}
