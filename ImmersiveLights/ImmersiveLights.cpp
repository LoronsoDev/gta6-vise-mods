// ImmersiveLights.asi - a VISE plugin for GTA VI 1.0.2.1: lights that react like a real car's.
// Copyright (c) 2026 LoronsoDev - MIT License (see LICENSE)
//
// Nothing to press; it only switches on lights a real car (or driver) would, and only switches
// off what it switched on itself:
//   - your car standing still with the engine running keeps its brake lights on, as if you held
//     the brake,
//   - emergency braking (hard deceleration from speed) flashes the brake lights and puts the
//     hazard lights on, like a modern car does; they go off once you drive on,
//   - after a hard crash, a car that comes to a stop puts its hazard lights on (yours and the
//     cars around you); they go off once it drives on,
//   - a broken-down car (engine dead) standing still keeps its hazard lights on until repaired.
// Mission cars are left alone. Settings in plugins\ImmersiveLights\ImmersiveLights.ini and in
// VISE Menu; Ctrl+Shift+L switches it on and off.
//
// Native signatures were read from the 1.0.2.1 handlers (entity handles are 16 bytes = two
// argument slots):
//   VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(handle16, bool side, bool on): side 0 = right, 1 = left;
//     both on = hazard lights.
//   VEHICLE::SET_VEHICLE_BRAKE_LIGHTS(handle16, bool): a request the game takes while it is made,
//     so it is repeated every frame while wanted and released with false.
//   PED::GET_PED_NEARBY_VEHICLES(handle16 ped, ScriptArray** out): the game allocates a script
//     array of vehicle handles and stores its address in *out. Array: +0x08 u32 count, +0x0C u32
//     capacity, +0x10 u32 element size (16), +0x14 flags, +0x28 data.
//   VEHICLE::GET_VEHICLE_BODY_HEALTH / GET_VEHICLE_ENGINE_HEALTH(handle16) -> float 0..1,
//   VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING(handle16) -> bool, ENTITY::GET_ENTITY_SPEED(handle16)
//     -> float m/s, ENTITY::IS_ENTITY_A_MISSION_ENTITY / DOES_ENTITY_EXIST(handle16) -> bool.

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

// ---------------------------------------------------------------- settings --
constexpr int kPollMs = 500;                // the cars around the player
constexpr int kMaxCars = 64;
constexpr int kForgetPolls = 40;            // ~20 s without being near: forget the car
bool  g_holdBrake      = true;              // settings: BrakeLightsWhenStopped
bool  g_emergency      = true;              // settings: EmergencyBraking
float g_emergMinKmh    = 50.f;              // settings: EmergencyMinSpeedKmh
float g_emergDecel     = 7.f;               // settings: EmergencyDecelMs2
bool  g_crashHazards   = true;              // settings: HazardsAfterCrash
bool  g_brokenHazards  = true;              // settings: HazardsWhenBrokenDown
bool  g_otherCars      = true;              // settings: OtherCarsToo

// fixed behaviour
constexpr float kStoppedMs      = 0.5f;     // below this the car is standing still
constexpr float kHazardStopMs   = 5.f / 3.6f;   // a crashed car counts as stopped below 5 km/h
constexpr float kDriveOnMs      = 20.f / 3.6f;  // hazards off once it drives faster than this ...
constexpr ULONGLONG kDriveOnHoldMs = 2000;      // ... for this long
constexpr ULONGLONG kCrashWindowMs = 10000;     // a car that stops within this after a crash
constexpr float kCrashBodyDrop  = 0.02f;    // a crash: body health falls at least this at once ...
constexpr float kCrashEngineDrop = 0.05f;   // ... or engine health this
constexpr ULONGLONG kFlashHalfMs = 120;     // emergency brake light flashing: on / off
constexpr ULONGLONG kFlashHoldMs = 400;     // keeps flashing this long after the hard braking eases
constexpr ULONGLONG kDecelWindowMs = 200;   // deceleration measured over this
constexpr ULONGLONG kHealthLookMs = 250;    // the player's car health compared this far apart (a hit lands over a few frames)
constexpr ULONGLONG kAiHazardMaxMs = 180000;    // other cars: hazards for at most 3 minutes

struct Native { const char* name; uint64_t hash; };
Native N_PLAYER_PED  {"PLAYER::PLAYER_PED_ID",                      0x6471F11FF69D8A77ull};
Native N_VEH_USING   {"PED::GET_VEHICLE_PED_IS_USING",              0xE5D157829F6B52FEull};
Native N_NEARBY      {"PED::GET_PED_NEARBY_VEHICLES",               0x05DEF27D30079634ull};
Native N_EXISTS      {"ENTITY::DOES_ENTITY_EXIST",                  0xD1F0E9882BD42914ull};
Native N_MISSION     {"ENTITY::IS_ENTITY_A_MISSION_ENTITY",         0xB24B442EEC7E6F09ull};
Native N_SPEED       {"ENTITY::GET_ENTITY_SPEED",                   0x5ACC207E04945AEFull};
Native N_BODY        {"VEHICLE::GET_VEHICLE_BODY_HEALTH",           0x81CC3E91BDEEC47Aull};
Native N_ENGINE      {"VEHICLE::GET_VEHICLE_ENGINE_HEALTH",         0xBC4DDF7E6F240053ull};
Native N_ENG_RUN     {"VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING",     0xD33613CFE552CF8Aull};
Native N_INDICATOR   {"VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS",      0x1561A233A564614Aull};
Native N_BRAKE_LIGHT {"VEHICLE::SET_VEHICLE_BRAKE_LIGHTS",          0x50DA6AD7E0691AF6ull};
Native* kAll[] = {&N_PLAYER_PED, &N_VEH_USING, &N_NEARBY, &N_EXISTS, &N_MISSION, &N_SPEED, &N_BODY, &N_ENGINE,
                  &N_ENG_RUN, &N_INDICATOR, &N_BRAKE_LIGHT};

const vise_host_api_v1* g_host = nullptr;
vise_handle_t g_script{};
std::atomic<bool> g_enabled{true};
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

void Hazards(const Handle& h, bool on) {
    vise_native_ctx_v1 c;
    Call(N_INDICATOR, {h.lo, h.hi, 0, on ? 1u : 0u}, c);
    Call(N_INDICATOR, {h.lo, h.hi, 1, on ? 1u : 0u}, c);
}
void BrakeLights(const Handle& h, bool on) {
    vise_native_ctx_v1 c;
    Call(N_BRAKE_LIGHT, {h.lo, h.hi, on ? 1u : 0u}, c);
}

// ------------------------------------------------------- nearby car array --
constexpr uint32_t kArrCount = 0x08, kArrCap = 0x0C, kArrStride = 0x10, kArrFlags = 0x14, kArrData = 0x28;
constexpr uint32_t kArrMax = 512;

bool ReadBlock(uintptr_t a, void* out, size_t n) {
    __try { memcpy(out, (const void*)a, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Copies up to `max` handles out of the array at `arr`; -1 when it does not look like one.
int ReadHandleArray(uintptr_t arr, Handle* out, int max) {
    if (arr < 0x10000) return -1;
    uint8_t head[0x28];
    if (!ReadBlock(arr, head, sizeof(head))) return -1;
    uint32_t count, cap, stride; memcpy(&count, head + kArrCount, 4); memcpy(&cap, head + kArrCap, 4); memcpy(&stride, head + kArrStride, 4);
    if (stride != 16 || (head[kArrFlags] & 1) || count > cap || cap > kArrMax) return -1;
    int n = (int)count < max ? (int)count : max;
    if (n > 0 && !ReadBlock(arr + kArrData, out, (size_t)n * sizeof(Handle))) return -1;
    return n;
}

// ------------------------------------------------------------------- logic --
// A hard crash: health falls a lot between two looks (wear and scratches fall far less).
bool IsCrash(float lastBody, float body, float lastEngine, float engine) {
    if (lastBody < 0.f || lastEngine < 0.f) return false;
    return (lastBody - body) >= kCrashBodyDrop || (lastEngine - engine) >= kCrashEngineDrop;
}

// Deceleration in m/s^2 from speed samples; a short ring of (time, speed).
struct SpeedRing {
    static constexpr int N = 32;
    ULONGLONG t[N] = {};
    float v[N] = {};
    int head = 0, count = 0;
    void push(ULONGLONG now, float speed) { t[head] = now; v[head] = speed; head = (head + 1) % N; if (count < N) count++; }
    void clear() { head = 0; count = 0; }
    // speed the car had at least `window` ms ago (the newest such sample); false if none yet
    bool before(ULONGLONG now, ULONGLONG window, ULONGLONG& when, float& speed) const {
        for (int k = 1; k <= count; k++) {
            int i = (head - k + N) % N;
            if (now - t[i] >= window) { when = t[i]; speed = v[i]; return true; }
        }
        return false;
    }
};
float Decel(const SpeedRing& r, ULONGLONG now, float speedNow) {
    ULONGLONG when; float was;
    if (!r.before(now, kDecelWindowMs, when, was) || now <= when) return 0.f;
    return (was - speedNow) / ((float)(now - when) / 1000.f);
}

// Emergency braking: hard deceleration from speed (a real car's emergency stop signal).
bool IsEmergencyBraking(float decel, float speedBeforeMs, float minKmh, float threshold) {
    return speedBeforeMs * 3.6f >= minKmh && decel >= threshold;
}

// Brake light flashing phase: on for kFlashHalfMs, off for kFlashHalfMs.
bool FlashOn(ULONGLONG now) { return (now / kFlashHalfMs) % 2 == 0; }

// ------------------------------------------------------------- player car --
struct Player {
    Handle veh;
    float lastBody = -1.f, lastEngine = -1.f;
    ULONGLONG lastLook = 0;
    ULONGLONG crashAt = 0;
    ULONGLONG flashUntil = 0;
    bool brakeHeld = false;          // we are making the brake light request
    bool hazards = false;            // we switched the hazards on
    bool essArmed = false;           // emergency braking happened: hazards until it drives on
    ULONGLONG fastSince = 0;
    SpeedRing ring;
};
Player g_p;
Handle g_leftWithHazards;          // the player walked away from this car with our hazards on

void ReleasePlayer(bool switchOff) {
    if (g_p.veh.valid() && !g_broken) {
        if (g_p.brakeHeld) BrakeLights(g_p.veh, false);
        if (switchOff && g_p.hazards) Hazards(g_p.veh, false);
    }
    if (switchOff && g_leftWithHazards.valid() && !g_broken && Bool(N_EXISTS, g_leftWithHazards)) Hazards(g_leftWithHazards, false);
    g_leftWithHazards = Handle{};
    g_p = Player{};
}

void PlayerFrame(ULONGLONG now) {
    vise_native_ctx_v1 c;
    if (!Call(N_PLAYER_PED, {}, c)) return;
    Handle ped{c.returns[0], c.returns[1]};
    if (!ped.valid() || !Call(N_VEH_USING, {ped.lo, ped.hi, 0}, c)) return;
    Handle veh{c.returns[0], c.returns[1]};
    if (!(veh == g_p.veh)) {
        // another car (or on foot): stop asking for brake lights; hazards left on stay on, as a
        // real driver leaves them when walking away from a crash, and are still ours to switch
        // off if the player gets back in and drives on
        if (g_p.veh.valid() && g_p.brakeHeld && !g_broken) BrakeLights(g_p.veh, false);
        if (g_p.veh.valid() && g_p.hazards) g_leftWithHazards = g_p.veh;
        g_p = Player{};
        g_p.veh = veh;
        if (veh.valid() && veh == g_leftWithHazards) { g_p.hazards = true; g_leftWithHazards = Handle{}; }
    }
    if (!veh.valid()) return;

    float speed  = Float(N_SPEED, veh, 0.f);
    float body   = Float(N_BODY, veh, 1.f);
    float engine = Float(N_ENGINE, veh, 1.f);
    bool running = Bool(N_ENG_RUN, veh);
    if (g_broken) return;

    if (now - g_p.lastLook >= kHealthLookMs) {
        if (IsCrash(g_p.lastBody, body, g_p.lastEngine, engine)) g_p.crashAt = now;
        g_p.lastBody = body; g_p.lastEngine = engine; g_p.lastLook = now;
    }

    // emergency braking
    float decel = Decel(g_p.ring, now, speed);
    ULONGLONG when; float was = 0.f;
    bool hard = g_emergency && g_p.ring.before(now, kDecelWindowMs, when, was) &&
                IsEmergencyBraking(decel, was, g_emergMinKmh, g_emergDecel);
    g_p.ring.push(now, speed);
    if (hard) { g_p.flashUntil = now + kFlashHoldMs; g_p.essArmed = true; }

    // brake lights: flashing while braking hard, held while standing still with the engine on
    bool flashing = now < g_p.flashUntil;
    bool hold = g_holdBrake && running && speed < kStoppedMs;
    if (flashing || hold) {
        BrakeLights(veh, flashing ? FlashOn(now) : true);
        g_p.brakeHeld = true;
    } else if (g_p.brakeHeld) {
        BrakeLights(veh, false);
        g_p.brakeHeld = false;
    }

    // hazards
    bool dead = engine <= 0.f;
    bool want = (g_p.essArmed) ||
                (g_crashHazards && g_p.crashAt && now - g_p.crashAt < kCrashWindowMs && speed < kHazardStopMs) ||
                (g_brokenHazards && dead && speed < kHazardStopMs);
    if (want && !g_p.hazards) { Hazards(veh, true); g_p.hazards = true; g_p.fastSince = 0; }
    if (g_p.hazards) {
        if (speed > kDriveOnMs && !flashing && !(g_brokenHazards && dead)) {
            if (!g_p.fastSince) g_p.fastSince = now;
            if (now - g_p.fastSince >= kDriveOnHoldMs) {            // driving on: off again
                Hazards(veh, false);
                g_p.hazards = false; g_p.essArmed = false; g_p.crashAt = 0; g_p.fastSince = 0;
            }
        } else {
            g_p.fastSince = 0;
        }
    }
}

// ------------------------------------------------------------- other cars --
struct Car {
    Handle h;
    float lastBody = -1.f, lastEngine = -1.f;
    ULONGLONG crashAt = 0, hazSince = 0;
    int fastPolls = 0;
    bool hazards = false, skip = false, used = false;
    int lastSeen = 0;
};
Car g_cars[kMaxCars];
int g_poll = 0;

Car* Find(const Handle& h) { for (Car& c : g_cars) if (c.used && c.h == h) return &c; return nullptr; }
Car* Slot() {
    Car* oldest = &g_cars[0];
    for (Car& c : g_cars) { if (!c.used) return &c; if (c.lastSeen < oldest->lastSeen) oldest = &c; }
    return oldest;
}

void ReleaseCars() {
    for (Car& car : g_cars) {
        if (car.used && car.hazards && !g_broken && Bool(N_EXISTS, car.h)) Hazards(car.h, false);
        car = Car{};
    }
}

void OtherCar(Car& car, ULONGLONG now) {
    float speed  = Float(N_SPEED, car.h, 0.f);
    float body   = Float(N_BODY, car.h, 1.f);
    float engine = Float(N_ENGINE, car.h, 1.f);
    if (g_broken) return;
    if (IsCrash(car.lastBody, body, car.lastEngine, engine)) car.crashAt = now;
    car.lastBody = body; car.lastEngine = engine;

    bool dead = engine <= 0.f;
    bool want = (g_crashHazards && car.crashAt && now - car.crashAt < kCrashWindowMs && speed < kHazardStopMs) ||
                (g_brokenHazards && dead && speed < kHazardStopMs);
    if (want && !car.hazards) { car.hazards = true; car.hazSince = now; car.fastPolls = 0; }
    if (!car.hazards) return;
    bool driveOn = speed > kDriveOnMs && !(g_brokenHazards && dead);
    car.fastPolls = driveOn ? car.fastPolls + 1 : 0;
    if (car.fastPolls * kPollMs >= (int)kDriveOnHoldMs || now - car.hazSince >= kAiHazardMaxMs) {
        Hazards(car.h, false);
        car.hazards = false; car.crashAt = 0; car.fastPolls = 0;
        return;
    }
    Hazards(car.h, true);   // again every look: the AI driver may switch its indicators
}

alignas(16) uint64_t g_arrayOut = 0;
Handle g_near[64];

void OtherCarsStep(ULONGLONG now) {
    g_poll++;
    vise_native_ctx_v1 c;
    if (!Call(N_PLAYER_PED, {}, c)) return;
    Handle ped{c.returns[0], c.returns[1]};
    if (!ped.valid()) return;
    g_arrayOut = 0;
    if (!Call(N_NEARBY, {ped.lo, ped.hi, (uint64_t)(uintptr_t)&g_arrayOut}, c)) return;
    int n = ReadHandleArray((uintptr_t)g_arrayOut, g_near, 64);
    if (n < 0) { Break("the nearby-car list has an unknown layout"); return; }
    for (int i = 0; i < n && !g_broken; i++) {
        const Handle& h = g_near[i];
        if (!h.valid() || h == g_p.veh) continue;
        Car* car = Find(h);
        if (!car) {
            car = Slot();
            if (car->used && car->hazards && Bool(N_EXISTS, car->h)) Hazards(car->h, false);
            *car = Car{};
            car->used = true; car->h = h;
            car->skip = Bool(N_MISSION, h);
        }
        car->lastSeen = g_poll;
        if (!car->skip) OtherCar(*car, now);
    }
    for (Car& car : g_cars)
        if (car.used && g_poll - car.lastSeen > kForgetPolls) car = Car{};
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
"; ImmersiveLights - lights that react like a real car's (VISE plugin by LoronsoDev)\r\n"
"; Edit and save while the game runs: changes apply within about 2 seconds.\r\n"
"; With VISE Menu installed the same settings are under Extensions & Custom Menus.\r\n"
"\r\n"
"[ImmersiveLights]\r\n"
"; 1 = on, 0 = off (Ctrl+Shift+L toggles in game)\r\n"
"Enabled=1\r\n"
"\r\n"
"; Your car standing still with the engine running keeps its brake lights on.\r\n"
"BrakeLightsWhenStopped=1\r\n"
"\r\n"
"; Emergency braking flashes the brake lights and puts the hazard lights on (off once you drive on).\r\n"
"EmergencyBraking=1\r\n"
"; From this speed (km/h), braking at least this hard (m/s2; 7 is a real emergency stop).\r\n"
"EmergencyMinSpeedKmh=50\r\n"
"EmergencyDecelMs2=7\r\n"
"\r\n"
"; After a hard crash, a car that stops puts its hazard lights on (off once it drives on).\r\n"
"HazardsAfterCrash=1\r\n"
"\r\n"
"; A broken-down car (engine dead) standing still keeps its hazard lights on.\r\n"
"HazardsWhenBrokenDown=1\r\n"
"\r\n"
"; The cars around you too (crash and breakdown hazards). Mission cars are always left alone.\r\n"
"OtherCarsToo=1\r\n";

float IniF(const char* key, float def, float lo, float hi) {
    char buf[64];
    GetPrivateProfileStringA("ImmersiveLights", key, "", buf, sizeof(buf), g_iniPath);
    if (!buf[0]) return def;
    char* end = nullptr;
    float v = strtof(buf, &end);
    if (end == buf || !std::isfinite(v)) return def;
    return v < lo ? lo : v > hi ? hi : v;
}
bool IniB(const char* key, bool def) { return IniF(key, def ? 1.f : 0.f, 0.f, 1.f) >= 0.5f; }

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
    g_holdBrake     = IniB("BrakeLightsWhenStopped", true);
    g_emergency     = IniB("EmergencyBraking", true);
    g_emergMinKmh   = IniF("EmergencyMinSpeedKmh", 50.f, 10.f, 200.f);
    g_emergDecel    = IniF("EmergencyDecelMs2", 7.f, 3.f, 20.f);
    g_crashHazards  = IniB("HazardsAfterCrash", true);
    g_brokenHazards = IniB("HazardsWhenBrokenDown", true);
    g_otherCars     = IniB("OtherCarsToo", true);
    g_enabled = IniB("Enabled", true);
    if (first)
        Log(VISE_LOG_INFO, "ImmersiveLights: settings: brake lights when stopped %s, emergency braking %s (from %.0f km/h, %.1f m/s2), crash hazards %s, breakdown hazards %s, other cars %s",
            g_holdBrake ? "on" : "off", g_emergency ? "on" : "off", g_emergMinKmh, g_emergDecel,
            g_crashHazards ? "on" : "off", g_brokenHazards ? "on" : "off", g_otherCars ? "on" : "off");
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
std::atomic<bool> g_reloadNow{false}, g_resetNow{false};
vise_menu_ext_handle_t g_mDummy = 0;   // rows nobody changes later (the API needs a handle out)
const char kPage[] = "loronsodev_immersivelights";
vise_menu_ext_handle_t g_mSub = 0, g_mEnabled = 0, g_mHold = 0, g_mEmerg = 0, g_mEmergKmh = 0, g_mEmergDecel = 0,
    g_mCrash = 0, g_mBrokenDown = 0, g_mOthers = 0;

void IniPut(const char* key, const char* value) {
    if (g_iniPath[0]) WritePrivateProfileStringA("ImmersiveLights", key, value, g_iniPath);
    g_reloadNow = true;
}
void IniPutF(const char* key, float v) { char b[32]; sprintf_s(b, "%.2f", v); IniPut(key, b); }
void IniPutI(const char* key, int v) { char b[32]; sprintf_s(b, "%d", v); IniPut(key, b); }

void VISE_CALL OnEnabled(void*, int32_t v) { IniPutI("Enabled", v ? 1 : 0); }
void VISE_CALL OnHold(void*, int32_t v) { IniPutI("BrakeLightsWhenStopped", v ? 1 : 0); }
void VISE_CALL OnEmerg(void*, int32_t v) { IniPutI("EmergencyBraking", v ? 1 : 0); }
void VISE_CALL OnEmergKmh(void*, int32_t v) { IniPutI("EmergencyMinSpeedKmh", v); }
void VISE_CALL OnEmergDecel(void*, float v) { IniPutF("EmergencyDecelMs2", v); }
void VISE_CALL OnCrash(void*, int32_t v) { IniPutI("HazardsAfterCrash", v ? 1 : 0); }
void VISE_CALL OnBrokenDown(void*, int32_t v) { IniPutI("HazardsWhenBrokenDown", v ? 1 : 0); }
void VISE_CALL OnOthers(void*, int32_t v) { IniPutI("OtherCarsToo", v ? 1 : 0); }
void VISE_CALL OnReset(void*) { g_resetNow = true; }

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
    if (m->register_submenu(kPage, "Immersive Lights", "Lights that react like a real car's (LoronsoDev). Saved to ImmersiveLights.ini.", &g_mSub) != VISE_OK) return;
    g_menu = m;
    m->register_header(kPage, "Lights", &g_mDummy);
    m->register_toggle(kPage, "Enabled", "Switch the mod on or off (also Ctrl+Shift+L).", g_enabled ? 1 : 0, OnEnabled, nullptr, &g_mEnabled);
    m->register_toggle(kPage, "Brake lights when stopped", "Your car standing still with the engine running keeps its brake lights on.",
                       g_holdBrake ? 1 : 0, OnHold, nullptr, &g_mHold);
    m->register_toggle(kPage, "Emergency braking", "Hard braking from speed flashes the brake lights and puts the hazard lights on (off once you drive on).",
                       g_emergency ? 1 : 0, OnEmerg, nullptr, &g_mEmerg);
    m->register_int(kPage, "Emergency from (km/h)", "Only braking from at least this speed counts.", (int32_t)std::lround(g_emergMinKmh), 10, 200, 5, OnEmergKmh, nullptr, &g_mEmergKmh);
    m->register_float(kPage, "Emergency braking (m/s2)", "How hard you must brake (7 is a real emergency stop).", g_emergDecel, 3.f, 20.f, 0.5f, OnEmergDecel, nullptr, &g_mEmergDecel);
    m->register_toggle(kPage, "Hazards after a crash", "After a hard crash, a car that stops puts its hazard lights on (off once it drives on).",
                       g_crashHazards ? 1 : 0, OnCrash, nullptr, &g_mCrash);
    m->register_toggle(kPage, "Hazards when broken down", "A car with a dead engine standing still keeps its hazard lights on.",
                       g_brokenHazards ? 1 : 0, OnBrokenDown, nullptr, &g_mBrokenDown);
    m->register_toggle(kPage, "Other cars too", "The cars around you get crash and breakdown hazards too. Mission cars are left alone.",
                       g_otherCars ? 1 : 0, OnOthers, nullptr, &g_mOthers);
    m->register_action(kPage, "Reset to defaults", "Writes the default settings back to ImmersiveLights.ini.", OnReset, nullptr, &g_mDummy);
    g_menuOn = true;
    Log(VISE_LOG_INFO, "ImmersiveLights: submenu added to VISE Menu (Extensions & Custom Menus)");
}

void SyncMenu() {
    if (!g_menuOn || !g_menu) return;
    const vise_menu_ext_v1* m = g_menu;
    if (g_mEnabled) m->set_toggle_state(g_mEnabled, g_enabled ? 1 : 0);
    if (g_mHold) m->set_toggle_state(g_mHold, g_holdBrake ? 1 : 0);
    if (g_mEmerg) m->set_toggle_state(g_mEmerg, g_emergency ? 1 : 0);
    if (g_mEmergKmh) m->set_int(g_mEmergKmh, (int32_t)std::lround(g_emergMinKmh));
    if (g_mEmergDecel) m->set_float(g_mEmergDecel, g_emergDecel);
    if (g_mCrash) m->set_toggle_state(g_mCrash, g_crashHazards ? 1 : 0);
    if (g_mBrokenDown) m->set_toggle_state(g_mBrokenDown, g_brokenHazards ? 1 : 0);
    if (g_mOthers) m->set_toggle_state(g_mOthers, g_otherCars ? 1 : 0);
}

void DetachMenu() {
    if (g_menuOn && g_menu && g_mSub) g_menu->unregister_submenu(g_mSub);
    g_menuOn = false; g_menu = nullptr;
}

int g_iniTick = 0;
void VISE_CALL Script(void*) {
    bool toggleWas = false, wasOn = false, othersWere = false;
    ULONGLONG lastStep = 0;
    while (g_running.load()) {
        g_host->script_wait(g_host->ctx, 0);
        ULONGLONG now = GetTickCount64();
        bool on = !g_broken && g_enabled.load();
        if (on) { PlayerFrame(now); wasOn = true; }

        if (now - lastStep < (ULONGLONG)kPollMs) continue;
        lastStep = now;
        if (!g_menuOn && (g_iniTick % 2) == 0) TryAttachMenu();
        if (g_resetNow.exchange(false) && g_iniPath[0]) {
            DeleteFileA(g_iniPath);
            LoadSettings(true);
            Log(VISE_LOG_INFO, "ImmersiveLights: settings reset to defaults");
        }
        if (g_iniPath[0] && (g_reloadNow.exchange(false) || ++g_iniTick >= 4)) { g_iniTick = 0; LoadSettings(false); }
        bool toggle = GameInFront() && (GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                      (GetAsyncKeyState(VK_SHIFT) & 0x8000) && (GetAsyncKeyState('L') & 0x8000);
        if (toggle && !toggleWas) {
            g_enabled = !g_enabled.load();
            Log(VISE_LOG_INFO, "ImmersiveLights: %s", g_enabled.load() ? "on" : "off");
            IniPutI("Enabled", g_enabled.load() ? 1 : 0);
        }
        toggleWas = toggle;

        if (g_broken) continue;
        if (!g_enabled.load()) {
            if (wasOn) { ReleasePlayer(true); ReleaseCars(); wasOn = false; othersWere = false; }
            continue;
        }
        if (g_otherCars) { OtherCarsStep(now); othersWere = true; }
        else if (othersWere) { ReleaseCars(); othersWere = false; }
    }
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    if (!vise_host_compatible(host) || !info) return VISE_ERR_ABI_MISMATCH;
    g_host = host;
    info->size = sizeof(*info);
    info->abi_major = VISE_ABI_MAJOR; info->abi_minor = VISE_ABI_MINOR;
    static const char kName[] = "Immersive Lights", kVer[] = "1.0.0", kAuthor[] = "LoronsoDev";
    info->name = {kName, sizeof(kName) - 1}; info->version = {kVer, sizeof(kVer) - 1}; info->author = {kAuthor, sizeof(kAuthor) - 1};

    // the hashes above were read for 1.0.2.1; refuse to run if the host's map disagrees
    for (Native* n : kAll) {
        uint64_t h = 0;
        if (host->resolve_native_name(host->ctx, {n->name, strlen(n->name)}, &h) != VISE_OK || h != n->hash) {
            Log(VISE_LOG_WARN, "ImmersiveLights: %s is not 0x%016llX on this build; not starting", n->name, (unsigned long long)n->hash);
            return VISE_ERR_NOT_SUPPORTED;
        }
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
    Log(VISE_LOG_INFO, "ImmersiveLights 1.0.0 loaded (Ctrl+Shift+L toggles)");
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    g_running = false;
    DetachMenu();
    if (host && vise_handle_valid(g_script)) host->unregister_script(host->ctx, g_script);
    g_host = nullptr;
}
