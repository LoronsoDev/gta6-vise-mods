// RadioVolume.asi - a VISE plugin for GTA VI 1.0.2.1: change the in-car radio volume without a menu.
// Copyright (c) 2026 LoronsoDev - MIT License (see LICENSE)
//
// Same idea as SpurgtFuglen's Radio Volume Control (MIT), rebuilt for VISE so it
// draws through VISE's overlay instead of hooking D3D12 itself (that hook
// crashed larp-more-better 0.7.0 together with Streamline + the VISE overlay).
//
//   Hold Q (keyboard) or D-Pad Left (pad) - the game's radio-wheel button -
//   then Up/Down (keyboard) or Y/B (pad) to step the volume 0..10.
//
// Volume = the game's master media volume, an int32 0..10 at
//   larp-image-<hash>.dll + 0x9F15E98   (game build 1.0.2.1)
// Gate   = a byte that is 1 while the radio wheel is open, at + 0x9E2FF10.
// Offsets from SpurgtFuglen/Radio-Volume-Control docs/offsets.md.
//
// Safety: every write is preceded by a read that must give 0..10 with the gate
// byte at exactly 1. Any out-of-range read turns the plugin off for the session
// (logged in vise.log); nothing is written at load.

#include <windows.h>
#include <psapi.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cctype>
#include "vise.h"
#include "vise_menu_ext.h"

namespace {

constexpr uintptr_t kVolumeOffset = 0x9F15E98;
constexpr uintptr_t kWheelOffset  = 0x9E2FF10;
constexpr int       kVolMin = 0, kVolMax = 10;
// The game's own settings (build 1.0.2.1). It copies them over the live volume whenever settings
// are applied, so a change has to go in there too, or it is gone at the next start.
constexpr uintptr_t kSettingsOffset = 0xAAD3CE0, kSettingsVtable = 0x6194CC0;
constexpr uintptr_t kSettingsState = 0x840;              // 2 = loaded
constexpr uintptr_t kInUseVolume = 0x88C, kMenuVolume = 0xF84;   // settings in use, and the settings menu's copy
constexpr uintptr_t kSaveWanted = 0x2489;                // 1: the game saves its settings on its next update
constexpr ULONGLONG kPopupMs = 1800, kFadeMs = 400;

// ---------------------------------------------------------------- settings --
// plugins\RadioVolume\RadioVolume.ini: written with the defaults on first run,
// read again whenever it changes (about every 2 seconds, game running).
struct PadButton { const char* name; int sdl; const char* icon; };
const PadButton kPadButtons[] = {
    {"A", 0, "btn_a"}, {"B", 1, "btn_b"}, {"X", 2, "btn_x"}, {"Y", 3, "btn_y"},
    {"View", 4, "btn_view"}, {"Back", 4, "btn_view"}, {"Menu", 6, "btn_menu"}, {"Start", 6, "btn_menu"},
    {"LS", 7, "btn_l3"}, {"L3", 7, "btn_l3"}, {"RS", 8, "btn_r3"}, {"R3", 8, "btn_r3"},
    {"LB", 9, "btn_lb"}, {"RB", 10, "btn_rb"},
    {"DPadUp", 11, "btn_dpad_up"}, {"DPadDown", 12, "btn_dpad_down"},
    {"DPadLeft", 13, "btn_dpad_left"}, {"DPadRight", 14, "btn_dpad_right"},
};
struct Key { const char* name; int vk; };
const Key kKeys[] = {
    {"Up", VK_UP}, {"Down", VK_DOWN}, {"Left", VK_LEFT}, {"Right", VK_RIGHT},
    {"PageUp", VK_PRIOR}, {"PageDown", VK_NEXT}, {"Home", VK_HOME}, {"End", VK_END},
    {"Insert", VK_INSERT}, {"Delete", VK_DELETE}, {"Add", VK_ADD}, {"Subtract", VK_SUBTRACT},
    {"NumpadPlus", VK_ADD}, {"NumpadMinus", VK_SUBTRACT}, {"Tab", VK_TAB}, {"Space", VK_SPACE},
    {"Shift", VK_SHIFT}, {"Ctrl", VK_CONTROL}, {"Alt", VK_MENU},
    {"F1", VK_F1}, {"F2", VK_F2}, {"F3", VK_F3}, {"F4", VK_F4}, {"F5", VK_F5}, {"F6", VK_F6},
    {"F7", VK_F7}, {"F8", VK_F8}, {"F9", VK_F9}, {"F10", VK_F10}, {"F11", VK_F11}, {"F12", VK_F12},
};

struct Bind { int code; char name[16]; char icon[20]; };
Bind g_padHold, g_padUp, g_padDown, g_keyHold, g_keyUp, g_keyDown;
// fixed: the hold is the game's own radio-wheel button / key, so it is not a setting
constexpr ULONGLONG kRepeatMs = 160;
constexpr int g_fadeInMs = 150, g_fadeOutMs = 200;
// the game's media volume has 11 levels (0..10): one press moves one level (10 %), like its slider
constexpr int g_step = 1;
char g_iniPath[MAX_PATH] = {};
FILETIME g_iniTime = {};
ULONGLONG g_iniCheckAt = 0;

const char kDefaultIni[] =
"; RadioVolume - change the in-car radio volume without a menu (VISE plugin by LoronsoDev)\r\n"
"; Hold the radio-wheel button (D-Pad Left / Q) and press volume up / down.\r\n"
"; Edit and save while the game runs: changes apply within about 2 seconds.\r\n"
"; With VISE Menu installed the same settings are under Extensions & Custom Menus.\r\n"
"\r\n"
"[RadioVolume]\r\n"
"; Controller buttons: A B X Y LB RB LS RS View Menu DPadUp DPadDown DPadLeft DPadRight\r\n"
"PadUp=Y\r\n"
"PadDown=B\r\n"
"\r\n"
"; Keyboard keys: A-Z 0-9 Up Down Left Right PageUp PageDown Home End Insert Delete Add Subtract F1-F12\r\n"
"KeyUp=Up\r\n"
"KeyDown=Down\r\n";

bool ParsePad(const char* v, Bind& b) {
    for (const PadButton& p : kPadButtons)
        if (_stricmp(v, p.name) == 0) { b.code = p.sdl; strcpy_s(b.name, p.name); strcpy_s(b.icon, p.icon); return true; }
    return false;
}
bool ParseKey(const char* v, Bind& b) {
    int vk = 0;
    if (v[0] && !v[1] && ((v[0] >= 'A' && v[0] <= 'Z') || (v[0] >= 'a' && v[0] <= 'z') || (v[0] >= '0' && v[0] <= '9')))
        vk = (unsigned char)toupper((unsigned char)v[0]);
    else for (const Key& k : kKeys) if (_stricmp(v, k.name) == 0) { vk = k.vk; break; }
    if (!vk) return false;
    b.code = vk; strcpy_s(b.name, v); if (!v[1]) b.name[0] = (char)toupper((unsigned char)b.name[0]);
    b.icon[0] = 0;
    return true;
}
void ReadBind(const char* key, const char* def, bool pad, Bind& out) {
    char buf[32];
    GetPrivateProfileStringA("RadioVolume", key, def, buf, sizeof(buf), g_iniPath);
    if (!(pad ? ParsePad(buf, out) : ParseKey(buf, out))) {
        pad ? ParsePad(def, out) : ParseKey(def, out);
    }
}
void Log(vise_log_level_t lvl, const char* fmt, ...);
void SyncMenu();
void LoadSettings(bool first) {
    if (!g_iniPath[0]) {
        ParsePad("DPadLeft", g_padHold); ParsePad("Y", g_padUp); ParsePad("B", g_padDown);
        ParseKey("Q", g_keyHold); ParseKey("Up", g_keyUp); ParseKey("Down", g_keyDown);
        return;
    }
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (!GetFileAttributesExA(g_iniPath, GetFileExInfoStandard, &fa)) {
        if (!first) return;
        FILE* f = nullptr;
        if (fopen_s(&f, g_iniPath, "wb") == 0 && f) { fwrite(kDefaultIni, 1, sizeof(kDefaultIni) - 1, f); fclose(f); }
        if (!GetFileAttributesExA(g_iniPath, GetFileExInfoStandard, &fa)) return;
    }
    if (!first && CompareFileTime(&fa.ftLastWriteTime, &g_iniTime) == 0) return;
    g_iniTime = fa.ftLastWriteTime;
    ParsePad("DPadLeft", g_padHold);
    ParseKey("Q", g_keyHold);
    ReadBind("PadUp", "Y", true, g_padUp);
    ReadBind("PadDown", "B", true, g_padDown);
    ReadBind("KeyUp", "Up", false, g_keyUp);
    ReadBind("KeyDown", "Down", false, g_keyDown);
    if (first)
        Log(VISE_LOG_INFO, "RadioVolume: settings: pad %s + %s/%s, keys %s + %s/%s",
            g_padHold.name, g_padUp.name, g_padDown.name, g_keyHold.name, g_keyUp.name, g_keyDown.name);
    SyncMenu();
}

// ------------------------------------------------------------- VISE menu --
// A submenu under "Extensions & Custom Menus" in VISE Menu. Callbacks (overlay thread)
// only write the ini and ask the tick to reload, so the menu and the file always agree.
const vise_menu_ext_v1* g_menu = nullptr;
bool g_menuOn = false;
int g_menuTries = 0;
std::atomic<bool> g_reloadNow{false}, g_resetNow{false};
vise_menu_ext_handle_t g_mDummy = 0;   // rows nobody changes later (the API needs a handle out)
const char kPage[] = "loronsodev_radiovolume";
const char* const kPadNames[] = {"A", "B", "X", "Y", "LB", "RB", "LS", "RS", "View", "Menu", "DPadUp", "DPadDown", "DPadLeft", "DPadRight"};
const char* const kKeyNames[] = {"Q", "E", "R", "F", "T", "G", "Z", "X", "C", "V", "B", "N", "M", "Up", "Down", "Left", "Right",
                                 "PageUp", "PageDown", "Home", "End", "Insert", "Delete", "Add", "Subtract"};
constexpr uint32_t kPadCount = sizeof(kPadNames) / sizeof(kPadNames[0]);
constexpr uint32_t kKeyCount = sizeof(kKeyNames) / sizeof(kKeyNames[0]);
vise_menu_ext_handle_t g_mSub = 0, g_mPadUp = 0, g_mPadDown = 0, g_mKeyUp = 0, g_mKeyDown = 0, g_mStatus = 0;

int IndexOf(const char* const* list, uint32_t n, const char* name) {
    for (uint32_t i = 0; i < n; i++) if (_stricmp(list[i], name) == 0) return (int)i;
    return -1;
}
void IniPut(const char* key, const char* value) {
    if (g_iniPath[0]) WritePrivateProfileStringA("RadioVolume", key, value, g_iniPath);
    g_reloadNow = true;
}
void PutPad(const char* key, int32_t i) { if (i >= 0 && (uint32_t)i < kPadCount) IniPut(key, kPadNames[i]); }
void PutKey(const char* key, int32_t i) { if (i >= 0 && (uint32_t)i < kKeyCount) IniPut(key, kKeyNames[i]); }

void VISE_CALL OnPadUp(void*, int32_t i) { PutPad("PadUp", i); }
void VISE_CALL OnPadDown(void*, int32_t i) { PutPad("PadDown", i); }
void VISE_CALL OnKeyUp(void*, int32_t i) { PutKey("KeyUp", i); }
void VISE_CALL OnKeyDown(void*, int32_t i) { PutKey("KeyDown", i); }

void VISE_CALL OnReset(void*) { g_resetNow = true; }

void TryAttachMenu() {
    if (g_menuOn || g_menuTries > 60) return;
    g_menuTries++;
    HMODULE mod = GetModuleHandleW(L"vise-menu.asi");
    if (!mod) return;
    auto get = reinterpret_cast<vise_menu_get_ext_v1_fn>(GetProcAddress(mod, "vise_menu_get_ext_v1"));
    const vise_menu_ext_v1* m = get ? get() : nullptr;
    if (!vise_menu_ext_compatible(m) || !vise_menu_ext_has_value_items(m)) return;
    if (m->register_submenu(kPage, "Radio Volume", "Change the radio volume from the radio wheel (LoronsoDev). Saved to RadioVolume.ini.", &g_mSub) != VISE_OK) return;
    g_menu = m;
    auto pi = [](const Bind& b) { int i = IndexOf(kPadNames, kPadCount, b.name); return i < 0 ? 0 : i; };
    auto ki = [](const Bind& b) { int i = IndexOf(kKeyNames, kKeyCount, b.name); return i < 0 ? 0 : i; };
    m->register_info(kPage, "Volume", "-", &g_mStatus);
    m->register_info(kPage, "How", "Hold D-Pad Left / Q (the radio wheel) and press volume up / down.", &g_mDummy);
    m->register_header(kPage, "Controller", &g_mDummy);
    m->register_list(kPage, "Volume up", "Press while holding D-Pad Left.", kPadNames, kPadCount, pi(g_padUp), OnPadUp, nullptr, &g_mPadUp);
    m->register_list(kPage, "Volume down", "Press while holding D-Pad Left.", kPadNames, kPadCount, pi(g_padDown), OnPadDown, nullptr, &g_mPadDown);
    m->register_header(kPage, "Keyboard", &g_mDummy);
    m->register_list(kPage, "Volume up key", "Press while holding Q.", kKeyNames, kKeyCount, ki(g_keyUp), OnKeyUp, nullptr, &g_mKeyUp);
    m->register_list(kPage, "Volume down key", "Press while holding Q.", kKeyNames, kKeyCount, ki(g_keyDown), OnKeyDown, nullptr, &g_mKeyDown);
    m->register_action(kPage, "Reset to defaults", "Writes the default settings back to RadioVolume.ini.", OnReset, nullptr, &g_mDummy);
    g_menuOn = true;
    Log(VISE_LOG_INFO, "RadioVolume: submenu added to VISE Menu (Extensions & Custom Menus)");
}

void SyncMenu() {
    if (!g_menuOn || !g_menu) return;
    const vise_menu_ext_v1* m = g_menu;
    auto setl = [&](vise_menu_ext_handle_t h, const char* const* list, uint32_t n, const Bind& b) {
        int i = IndexOf(list, n, b.name); if (h && i >= 0) m->set_list_index(h, i);
    };
    setl(g_mPadUp, kPadNames, kPadCount, g_padUp); setl(g_mPadDown, kPadNames, kPadCount, g_padDown);
    setl(g_mKeyUp, kKeyNames, kKeyCount, g_keyUp); setl(g_mKeyDown, kKeyNames, kKeyCount, g_keyDown);

}
int g_menuShownVol = -2;
void MenuVolume(int vol) {
    if (vol == g_menuShownVol || !g_menuOn || !g_menu || !g_mStatus || !vise_menu_ext_has_item_updates(g_menu)) return;
    g_menuShownVol = vol;
    char t[16]; sprintf_s(t, "%d%%", vol * 10);
    g_menu->set_info_text(g_mStatus, t);
}
void DetachMenu() {
    if (g_menuOn && g_menu && g_mSub) g_menu->unregister_submenu(g_mSub);
    g_menuOn = false; g_menu = nullptr;
}
void InitSettingsPath() {
    HMODULE self = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)&InitSettingsPath, &self)) return;
    char path[MAX_PATH];
    if (!GetModuleFileNameA(self, path, MAX_PATH)) return;
    char* slash = strrchr(path, '\\'); if (!slash) return;
    *(slash + 1) = 0;
    // VISE loads plugins from shadow copies in plugins\\.vise-hot (for hot reload): the
    // settings belong next to the real plugin, so step out of that folder
    char hotDir[MAX_PATH] = {};
    size_t len = strlen(path);
    const char kHot[] = "\\.vise-hot\\";
    if (len >= sizeof(kHot) - 1 && _stricmp(path + len - (sizeof(kHot) - 1), kHot) == 0) {
        strcpy_s(hotDir, path);
        path[len - (sizeof(kHot) - 2)] = 0;                // keep the backslash before ".vise-hot"
    }
    char dir[MAX_PATH]; sprintf_s(dir, "%sRadioVolume", path);
    CreateDirectoryA(dir, nullptr);
    sprintf_s(g_iniPath, "%s\\RadioVolume.ini", dir);
    // 1.0.0 wrote its settings into the shadow folder: move them over once
    if (hotDir[0]) {
        char hotIni[MAX_PATH], hotSub[MAX_PATH];
        sprintf_s(hotSub, "%sRadioVolume", hotDir);
        sprintf_s(hotIni, "%s\\RadioVolume.ini", hotSub);
        if (GetFileAttributesA(g_iniPath) == INVALID_FILE_ATTRIBUTES && GetFileAttributesA(hotIni) != INVALID_FILE_ATTRIBUTES)
            MoveFileA(hotIni, g_iniPath);
        else if (GetFileAttributesA(hotIni) != INVALID_FILE_ATTRIBUTES)
            DeleteFileA(hotIni);
        RemoveDirectoryA(hotSub);                          // only when empty
    }
}

const vise_host_api_v1* g_host = nullptr;
vise_handle_t g_tick{}, g_hud{};

uintptr_t g_base = 0;
int g_resolveTries = 0;
std::atomic<bool> g_disabled{false};

std::atomic<int>       g_volume{-1};        // last value read/written
std::atomic<bool>      g_held{false};       // radio wheel open + modifier held
std::atomic<bool>      g_padMode{false};    // last modifier came from the pad
std::atomic<ULONGLONG> g_popupAt{0};        // tick count of last change
ULONGLONG g_lastStep = 0;
bool g_wasStepping = false;
bool g_unsaved = false;                     // changed since the wheel was opened

// UI hand-off: scripts/radio_volume_ui.luau draws in the game's own look and
// says so with "radio_volume:ui_ready"; while it does, our overlay stays off.
vise_handle_t g_uiSub{};
std::atomic<ULONGLONG> g_uiSeenAt{0};
bool g_sentHeld = false, g_sentPad = false; int g_sentVol = -2; ULONGLONG g_sentAt = 0;

void VISE_CALL OnUiReady(void*, vise_str_view_t, vise_str_view_t) { g_uiSeenAt = GetTickCount64(); }
bool LuauUiActive() { ULONGLONG t = g_uiSeenAt.load(); return t && GetTickCount64() - t < 3000; }

void Emit(bool held, bool pad, int vol, bool changed) {
    ULONGLONG now = GetTickCount64();
    // only on a change, or every half second while the wheel is open (so the UI's grace timer holds)
    bool same = held == g_sentHeld && pad == g_sentPad && vol == g_sentVol;
    if (!changed && same && (!held || now - g_sentAt < 500)) return;
    g_sentHeld = held; g_sentPad = pad; g_sentVol = vol; g_sentAt = now;
    if (!g_host || !g_host->emit_event) return;
    char json[256];
    int n = sprintf_s(json, "{\"held\":%s,\"pad\":%s,\"vol\":%d,\"max\":10,\"changed\":%s,"
                      "\"up\":\"%s\",\"down\":\"%s\",\"kup\":\"%s\",\"kdown\":\"%s\",\"fin\":%d,\"fout\":%d}",
                      held ? "true" : "false", pad ? "true" : "false", vol, changed ? "true" : "false",
                      g_padUp.icon, g_padDown.icon, g_keyUp.name, g_keyDown.name, g_fadeInMs, g_fadeOutMs);
    static const char kName[] = "radio_volume:state";
    g_host->emit_event(g_host->ctx, {kName, sizeof(kName) - 1}, {json, (size_t)n}, VISE_EVENT_EMIT_NONE);
}

void Log(vise_log_level_t lvl, const char* fmt, ...) {
    if (!g_host) return;
    char buf[512];
    va_list ap; va_start(ap, fmt);
    int n = _vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, ap);
    va_end(ap);
    if (n < 0) n = (int)strlen(buf);
    g_host->log(g_host->ctx, lvl, vise_str_view_t{buf, (size_t)n});
}

// --- guarded memory access (no C++ objects in these frames: SEH only) ------
bool ReadInt(uintptr_t addr, int& out) {
    __try { out = *(volatile int*)addr; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool ReadByte(uintptr_t addr, unsigned char& out) {
    __try { out = *(volatile unsigned char*)addr; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool WriteInt(uintptr_t addr, int v) {
    __try { *(volatile int*)addr = v; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool ReadPtr(uintptr_t addr, uintptr_t& out) {
    __try { out = *(volatile uintptr_t*)addr; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool WriteByte(uintptr_t addr, unsigned char v) {
    __try { *(volatile unsigned char*)addr = v; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Puts the volume in the game's settings and has the game save them, as its settings menu does.
// Writes nothing unless everything there looks as expected.
bool SaveVolume(int vol) {
    uintptr_t mgr = 0, obj = 0, vt = 0; int state = 0, used = 0, menu = 0;
    if (vol < kVolMin || vol > kVolMax) return false;
    if (!ReadPtr(g_base + kSettingsOffset, mgr) || !mgr || !ReadPtr(mgr + 8, obj) || !obj) return false;
    if (!ReadPtr(obj, vt) || vt != g_base + kSettingsVtable) return false;
    if (!ReadInt(obj + kSettingsState, state) || state != 2) return false;
    if (!ReadInt(obj + kInUseVolume, used) || used < kVolMin || used > kVolMax) return false;
    if (!ReadInt(obj + kMenuVolume, menu) || menu < kVolMin || menu > kVolMax) return false;
    if (used == vol && menu == vol) return true;
    return WriteInt(obj + kInUseVolume, vol) && WriteInt(obj + kMenuVolume, vol) && WriteByte(obj + kSaveWanted, 1);
}

void Disable(const char* why) {
    if (!g_disabled.exchange(true))
        Log(VISE_LOG_WARN, "RadioVolume: turned off for this session: %s", why);
}

// --- game image -------------------------------------------------------------
uintptr_t FindLarpImage() {
    HMODULE mods[1024]; DWORD need = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &need)) return 0;
    DWORD n = need / sizeof(HMODULE);
    if (n > 1024) n = 1024;
    for (DWORD i = 0; i < n; i++) {
        wchar_t name[MAX_PATH];
        if (GetModuleBaseNameW(GetCurrentProcess(), mods[i], name, MAX_PATH) &&
            (_wcsnicmp(name, L"larp-image-", 11) == 0 || _wcsicmp(name, L"tequila.exe") == 0))   // Tequila's native mode
            return (uintptr_t)mods[i];
    }
    return 0;
}

bool Resolve() {
    if (g_base) return true;
    if (g_resolveTries++ > 600) { Disable("no larp-image-* module found"); return false; }
    uintptr_t base = FindLarpImage();
    if (!base) return false;

    vise_target_image_info_v1 info{}; info.size = sizeof(info);
    if (g_host->target_image && g_host->target_image(g_host->ctx, &info) == VISE_OK) {
        if (info.base_address != base)
            Log(VISE_LOG_WARN, "RadioVolume: VISE target image 0x%llx differs from larp-image 0x%llx; using larp-image",
                (unsigned long long)info.base_address, (unsigned long long)base);
        if (info.build.len && !(info.build.len == 7 && memcmp(info.build.data, "1.0.2.1", 7) == 0)) {
            Disable("game build is not 1.0.2.1");
            return false;
        }
    }
    g_base = base;
    return true;
}

// Reads both values and checks they look right. Disables on nonsense.
bool ReadState(int& vol, unsigned char& wheel) {
    if (!ReadByte(g_base + kWheelOffset, wheel)) { Disable("radio-wheel flag unreadable"); return false; }
    if (wheel > 1) { Disable("radio-wheel flag is not 0/1 (offset wrong for this build?)"); return false; }
    if (!ReadInt(g_base + kVolumeOffset, vol)) { Disable("volume unreadable"); return false; }
    if (vol < kVolMin || vol > kVolMax) { Disable("volume value outside 0..10 (offset wrong for this build?)"); return false; }
    return true;
}

// --- input ------------------------------------------------------------------
bool GameInFront() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}
bool KeyDown(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

// SDL3 is loaded by larp (bin\SDL3.dll); read the pad the same way it does.
typedef uint32_t SDL_JoystickID;
typedef SDL_JoystickID* (__cdecl* PFN_GetGamepads)(int*);
typedef void* (__cdecl* PFN_GetGamepadFromID)(SDL_JoystickID);
typedef void* (__cdecl* PFN_OpenGamepad)(SDL_JoystickID);
typedef bool  (__cdecl* PFN_GetGamepadButton)(void*, int);
typedef void  (__cdecl* PFN_free)(void*);
PFN_GetGamepads pGetGamepads; PFN_GetGamepadFromID pFromID; PFN_OpenGamepad pOpen;
PFN_GetGamepadButton pButton; PFN_free pFree;
bool g_sdlTried = false;
void* g_pad = nullptr;
ULONGLONG g_padCheck = 0;

void BindSDL() {
    if (g_sdlTried) return;
    HMODULE sdl = GetModuleHandleA("SDL3.dll");
    if (!sdl) return;                     // try again next tick
    g_sdlTried = true;
    pGetGamepads = (PFN_GetGamepads)GetProcAddress(sdl, "SDL_GetGamepads");
    pFromID      = (PFN_GetGamepadFromID)GetProcAddress(sdl, "SDL_GetGamepadFromID");
    pOpen        = (PFN_OpenGamepad)GetProcAddress(sdl, "SDL_OpenGamepad");
    pButton      = (PFN_GetGamepadButton)GetProcAddress(sdl, "SDL_GetGamepadButton");
    pFree        = (PFN_free)GetProcAddress(sdl, "SDL_free");
    if (!(pGetGamepads && pButton)) Log(VISE_LOG_INFO, "RadioVolume: SDL3 pad functions not found; keyboard only");
}

void UpdatePad(ULONGLONG now) {
    if (!pGetGamepads || !pButton || now - g_padCheck < 1000) return;
    g_padCheck = now;
    int count = 0;
    SDL_JoystickID* ids = pGetGamepads(&count);
    void* pad = nullptr;
    if (ids && count > 0) {
        if (pFromID) pad = pFromID(ids[0]);
        if (!pad && pOpen) pad = pOpen(ids[0]);
    }
    if (ids && pFree) pFree(ids);
    g_pad = pad;
}
bool PadDown(int b) { return g_pad && pButton && pButton(g_pad, b); }

// --- logic (script tick thread) --------------------------------------------
void VISE_CALL OnTick(void*, double) {
    // settings and the VISE Menu page first, so they work before the game is found too
    ULONGLONG now = GetTickCount64();
    if (!g_menuOn && now >= g_iniCheckAt) TryAttachMenu();
    if (g_resetNow.exchange(false) && g_iniPath[0]) {
        DeleteFileA(g_iniPath);
        LoadSettings(true);
        Log(VISE_LOG_INFO, "RadioVolume: settings reset to defaults");
    }
    if (g_reloadNow.exchange(false) || now >= g_iniCheckAt) { g_iniCheckAt = now + 2000; LoadSettings(false); }

    if (g_disabled.load() || !Resolve()) { g_held = false; return; }

    int vol = 0; unsigned char wheel = 0;
    if (!ReadState(vol, wheel)) { g_held = false; return; }
    g_volume = vol;
    MenuVolume(vol);

    BindSDL();
    UpdatePad(now);

    bool front = GameInFront();
    bool kbHeld  = front && KeyDown(g_keyHold.code);
    bool padHeld = PadDown(g_padHold.code);
    bool held = (kbHeld || padHeld) && wheel == 1;
    if (held) g_padMode = padHeld && !kbHeld;
    g_held = held;
    Emit(held, g_padMode.load(), vol, false);
    if (!held) {
        g_wasStepping = false;
        if (g_unsaved) {
            g_unsaved = false;
            if (SaveVolume(vol)) Log(VISE_LOG_INFO, "RadioVolume: volume %d saved in the game's settings", vol);
            else Log(VISE_LOG_WARN, "RadioVolume: volume %d not saved: the game's settings are not where expected", vol);
        }
        return;
    }

    bool up   = (kbHeld && KeyDown(g_keyUp.code))   || (padHeld && PadDown(g_padUp.code));
    bool down = (kbHeld && KeyDown(g_keyDown.code)) || (padHeld && PadDown(g_padDown.code));
    if (up == down) { g_wasStepping = false; return; }

    if (g_wasStepping && now - g_lastStep < kRepeatMs) return;
    g_wasStepping = true;
    g_lastStep = now;

    int next = vol + (up ? g_step : -g_step);
    if (next < kVolMin) next = kVolMin;
    if (next > kVolMax) next = kVolMax;
    g_popupAt = now;
    if (next == vol) { Emit(true, g_padMode.load(), vol, true); return; }   // at the end stop: show it anyway

    // re-check right before writing
    int check = 0; unsigned char w2 = 0;
    if (!ReadState(check, w2) || w2 != 1 || check != vol) return;
    if (!WriteInt(g_base + kVolumeOffset, next)) { Disable("volume write failed"); return; }
    g_volume = next;
    g_unsaved = true;
    Emit(true, g_padMode.load(), next, true);
}

// --- drawing (overlay thread; no natives here) -----------------------------
void Text(const vise_draw_api_v1* d, float x, float y, const char* s, float scale,
          float r, float g, float b, float a, int32_t align) {
    d->draw_text(d->ctx, x, y, vise_str_view_t{s, strlen(s)}, scale, r, g, b, a, align);
}

void VISE_CALL OnHud(void*, const vise_draw_api_v1* d) {
    if (!d || d->size < sizeof(vise_draw_api_v1) || g_disabled.load() || LuauUiActive()) return;
    const float W = d->viewport_width, H = d->viewport_height;
    const float s = H > 0 ? H / 1440.0f : 1.0f;
    const ULONGLONG now = GetTickCount64();

    // keybind card, top left, while the wheel is open
    if (g_held.load()) {
        const bool pad = g_padMode.load();
        char line[96];
        if (pad) sprintf_s(line, "%s  +  %s / %s", g_padHold.name, g_padUp.name, g_padDown.name);
        else     sprintf_s(line, "%s  +  %s / %s", g_keyHold.name, g_keyUp.name, g_keyDown.name);
        float tw = 0, th = 0;
        d->measure_text(d->ctx, vise_str_view_t{line, strlen(line)}, 1.4f * s, &tw, &th);
        float x = 40 * s, y = 40 * s, w = tw + 40 * s, h = 90 * s;
        d->draw_rect(d->ctx, x, y, w, h, 0.f, 0.f, 0.f, 0.72f, 6 * s);
        Text(d, x + 20 * s, y + 14 * s, "RADIO VOLUME", 1.1f * s, 0.91f, 0.64f, 0.24f, 1.f, VISE_TEXT_ALIGN_LEFT);
        Text(d, x + 20 * s, y + 48 * s, line, 1.4f * s, 1.f, 1.f, 1.f, 1.f, VISE_TEXT_ALIGN_LEFT);
    }

    // volume popup, bottom centre, fades out
    const ULONGLONG at = g_popupAt.load();
    if (at == 0 || now - at > kPopupMs + kFadeMs) return;
    float a = 1.f;
    if (now - at > kPopupMs) a = 1.f - float(now - at - kPopupMs) / float(kFadeMs);
    const int vol = g_volume.load();
    if (vol < 0) return;

    const float trackW = 350 * s, trackH = 10 * s;
    const float panelW = trackW + 80 * s, panelH = 150 * s;
    const float px = (W - panelW) / 2, py = H * 0.949f - panelH;
    d->draw_rect(d->ctx, px, py, panelW, panelH, 0.f, 0.f, 0.f, 0.72f * a, 8 * s);

    char num[8]; sprintf_s(num, "%d", vol * 10);
    Text(d, W / 2, py + 14 * s, num, 2.6f * s, 1.f, 1.f, 1.f, a, VISE_TEXT_ALIGN_CENTER);
    Text(d, W / 2, py + 72 * s, "RADIO", 1.2f * s, 0.91f, 0.64f, 0.24f, a, VISE_TEXT_ALIGN_CENTER);

    const float tx = (W - trackW) / 2, ty = py + panelH - 38 * s;
    d->draw_rect(d->ctx, tx, ty, trackW, trackH, 1.f, 1.f, 1.f, 0.25f * a, 2 * s);
    const float fill = trackW * float(vol) / float(kVolMax);
    if (fill > 0) d->draw_rect(d->ctx, tx, ty, fill, trackH, 0.91f, 0.64f, 0.24f, a, 2 * s);
    d->draw_rect(d->ctx, tx + fill - 6 * s, ty - 1 * s, 12 * s, trackH + 2 * s, 1.f, 1.f, 1.f, a, 2 * s);
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    if (!vise_host_compatible(host) || !info) return VISE_ERR_ABI_MISMATCH;
    g_host = host;
    info->size = sizeof(*info);
    info->abi_major = VISE_ABI_MAJOR;
    info->abi_minor = VISE_ABI_MINOR;
    static const char kName[] = "Radio Volume", kVer[] = "1.0.1", kAuthor[] = "LoronsoDev (offsets: SpurgtFuglen, MIT)";
    info->name    = {kName, sizeof(kName) - 1};
    info->version = {kVer, sizeof(kVer) - 1};
    info->author  = {kAuthor, sizeof(kAuthor) - 1};

    int32_t hasHud = 0;
    static const char kCap[] = "overlay_draw";
    host->query_capability(host->ctx, {kCap, sizeof(kCap) - 1}, &hasHud);
    InitSettingsPath();
    LoadSettings(true);
    if (host->register_tick(host->ctx, OnTick, nullptr, &g_tick) != VISE_OK) return VISE_ERR_UNAVAILABLE;
    if (!hasHud || host->register_hud(host->ctx, OnHud, nullptr, &g_hud) != VISE_OK)
        Log(VISE_LOG_WARN, "RadioVolume: VISE overlay unavailable; volume works without the popup");
    static const char kUiEvt[] = "radio_volume:ui_ready";
    if (host->subscribe_event(host->ctx, {kUiEvt, sizeof(kUiEvt) - 1}, OnUiReady, nullptr, &g_uiSub) != VISE_OK)
        Log(VISE_LOG_WARN, "RadioVolume: could not listen for the game-look UI; using the plain overlay");
    Log(VISE_LOG_INFO, "RadioVolume 1.0.1 loaded on VISE ABI %u.%u (hold Q / D-Pad Left in a vehicle, then Up/Down or Y/B)",
        host->abi_major, host->abi_minor);
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    if (!host) return;
    DetachMenu();
    if (vise_handle_valid(g_uiSub)) host->unsubscribe_event(host->ctx, g_uiSub);
    if (vise_handle_valid(g_hud))  host->unregister_hud(host->ctx, g_hud);
    if (vise_handle_valid(g_tick)) host->unregister_tick(host->ctx, g_tick);
    g_host = nullptr;
}
