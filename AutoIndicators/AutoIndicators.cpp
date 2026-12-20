// AutoIndicators.asi - a VISE plugin for GTA VI 1.0.2.1: turn signals that follow the GPS.
// Copyright (c) 2026 LoronsoDev - MIT License (see LICENSE)
//
// While you drive with a GPS route, the indicator on the side of the next maneuver comes on
// a few seconds before it and goes off once you are straight on the route again.
// Ctrl+Shift+I switches it on/off; settings in plugins\AutoIndicators\AutoIndicators.ini.
//
// How: the game's own route data is read (read-only, guarded) from its GPS slot. The game
// marks every real junction on the route and the road type of each node (street, motorway,
// ramp); only marked junctions can signal, so plain curves never do. The side comes from the
// route's own shape after the junction, with a gentle threshold for motorway exits, merges
// and forks ("keep left/right") and a firmer one at street junctions. If the slot layout does
// not check out against the game's natives, it falls back to the route's bends.
//
// Native signatures were read from the 1.0.2.1 handlers:
//   PATH::_HAS_ROUTE_IN_GPS_SLOT(i32 slot) -> bool
//   PATH::_GET_POINTS_COUNT_OF_ROUTE_IN_GPS_SLOT(i32 slot) -> i32
//   PATH::_GET_POINT_OF_ROUTE_IN_GPS_SLOT(i32 slot, int* index, Vector4* out) -> bool
//   VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(handle16 veh, bool side, bool on)
//   entity handles are 16 bytes = two argument slots.
// The GPS slot index is not range-checked by the game, so only slots whose bit is set in the
// GPS manager's in-use mask (byte at [image+0x7BC7E88]+0xC) are ever passed in.

#include <windows.h>
#include <psapi.h>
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
constexpr int    kPollMs        = 200;
float  kMinLookahead  = 29.f;   // m   (settings: MinWarnDistanceM)
float  kMaxLookahead  = 138.f;  // m   (settings: MaxWarnDistanceM)
float  kLookaheadSecs = 3.45f;  //    (settings: WarnSeconds)
constexpr float  kTurnDeg       = 40.f;
float  kStraightDeg   = 15.f;   //    (settings: StraightAgainDeg)
float  kMinSpeed      = 1.5f;   // m/s (settings: HoldBelowKmh)
constexpr int    kConfirmPolls  = 2;
constexpr int    kMaxPoints     = 150;   // fallback path only: native calls per poll
constexpr float  kOffRouteM     = 60.f;
constexpr int    kSideRight = 0, kSideLeft = 1;   // decision codes; the native gets them swapped when SwapSides=1
bool   g_swapSides = false;

constexpr uintptr_t kGpsManagerRva = 0x7BC7E88;   // pointer to the GPS manager
constexpr uintptr_t kGpsMaskOff    = 0xC;         // byte: bit per slot in use

struct Native { const char* name; uint64_t hash; };
Native N_PLAYER_PED   {"PLAYER::PLAYER_PED_ID",                        0x6471F11FF69D8A77ull};
Native N_VEH_USING    {"PED::GET_VEHICLE_PED_IS_USING",                0xE5D157829F6B52FEull};
Native N_COORDS       {"ENTITY::GET_ENTITY_COORDS",                    0x6C660BB25792A0F9ull};
Native N_FORWARD      {"ENTITY::GET_ENTITY_FORWARD_VECTOR",            0xA44F6468DBED263Full};
Native N_SPEED        {"ENTITY::GET_ENTITY_SPEED",                     0x5ACC207E04945AEFull};
Native N_HAS_ROUTE    {"PATH::_HAS_ROUTE_IN_GPS_SLOT",                 0xA62271C0366ECBA9ull};
Native N_ROUTE_COUNT  {"PATH::_GET_POINTS_COUNT_OF_ROUTE_IN_GPS_SLOT", 0x5A9D873E78161EBAull};
Native N_ROUTE_POINT  {"PATH::_GET_POINT_OF_ROUTE_IN_GPS_SLOT",        0xD60E129B40A3CD50ull};
Native N_INDICATOR    {"VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS",        0x1561A233A564614Aull};
Native* kAll[] = {&N_PLAYER_PED, &N_VEH_USING, &N_COORDS, &N_FORWARD, &N_SPEED,
                  &N_HAS_ROUTE, &N_ROUTE_COUNT, &N_ROUTE_POINT, &N_INDICATOR};

const vise_host_api_v1* g_host = nullptr;
vise_handle_t g_script{};
std::atomic<bool> g_enabled{true};
std::atomic<bool> g_running{true};
bool g_broken = false;
uintptr_t g_base = 0;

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
    if (!g_broken) { g_broken = true; Log(VISE_LOG_WARN, "AutoIndicators: turned off: %s", why); }
}

// ------------------------------------------------------------------ memory --
bool ReadU64(uintptr_t a, uint64_t& o) { __try { o = *(volatile uint64_t*)a; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
bool ReadU8(uintptr_t a, uint8_t& o)   { __try { o = *(volatile uint8_t*)a;  return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }

uintptr_t FindLarpImage() {
    HMODULE mods[1024]; DWORD need = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &need)) return 0;
    DWORD n = need / sizeof(HMODULE); if (n > 1024) n = 1024;
    for (DWORD i = 0; i < n; i++) {
        wchar_t name[MAX_PATH];
        if (GetModuleBaseNameW(GetCurrentProcess(), mods[i], name, MAX_PATH) &&
            _wcsnicmp(name, L"larp-image-", 11) == 0) return (uintptr_t)mods[i];
    }
    return 0;
}

// in-use mask of GPS slots, or -1 when it cannot be read
int GpsSlotMask() {
    uint64_t mgr = 0; uint8_t mask = 0;
    if (!ReadU64(g_base + kGpsManagerRva, mgr) || mgr < 0x10000) return -1;
    if (!ReadU8((uintptr_t)mgr + kGpsMaskOff, mask)) return -1;
    return mask;
}

// ----------------------------------------------------------------- natives --
struct Handle { uint64_t lo = 0, hi = 0; bool valid() const { return lo || hi; } };

bool Call(const Native& n, std::initializer_list<uint64_t> args, vise_native_ctx_v1& c) {
    memset(&c, 0, sizeof(c));
    c.size = sizeof(c);
    c.arg_count = (uint32_t)args.size();
    uint32_t i = 0;
    for (uint64_t a : args) c.args[i++] = a;
    vise_status_t st = g_host->invoke_native(g_host->ctx, n.hash, &c);
    if (st != VISE_OK) { Log(VISE_LOG_WARN, "AutoIndicators: %s -> %s", n.name, vise_status_name(st)); Break("a native call failed"); return false; }
    return true;
}
uint64_t AsU64(bool b) { return b ? 1u : 0u; }
uint64_t AsU64(int v) { return (uint64_t)(int64_t)v; }
float F(const vise_native_ctx_v1& c, int i) { float f; memcpy(&f, (const char*)c.returns + i * 4, 4); return f; }

bool PlayerVehicle(Handle& veh) {
    vise_native_ctx_v1 c;
    if (!Call(N_PLAYER_PED, {}, c)) return false;
    Handle ped{c.returns[0], c.returns[1]};
    if (!ped.valid()) return false;
    if (!Call(N_VEH_USING, {ped.lo, ped.hi, AsU64(false)}, c)) return false;
    veh = {c.returns[0], c.returns[1]};
    return veh.valid();
}
bool Vec(const Native& n, const Handle& h, bool extra, float& x, float& y) {
    vise_native_ctx_v1 c;
    bool ok = extra ? Call(n, {h.lo, h.hi, AsU64(true)}, c) : Call(n, {h.lo, h.hi}, c);
    if (!ok) return false;
    x = F(c, 0); y = F(c, 1);
    return std::isfinite(x) && std::isfinite(y);
}
bool Speed(const Handle& h, float& s) {
    vise_native_ctx_v1 c;
    if (!Call(N_SPEED, {h.lo, h.hi}, c)) return false;
    s = F(c, 0);
    return std::isfinite(s);
}
bool HasRoute(int slot, int& count) {
    vise_native_ctx_v1 c;
    if (!Call(N_HAS_ROUTE, {AsU64(slot)}, c) || (c.returns[0] & 0xFF) == 0) return false;
    if (!Call(N_ROUTE_COUNT, {AsU64(slot)}, c)) return false;
    count = (int)(int32_t)c.returns[0];
    return count >= 2;
}
bool RoutePoint(int slot, int index, float& x, float& y) {
    alignas(16) float out[4] = {0, 0, 0, 0};
    alignas(16) int32_t idx[4] = {index, 0, 0, 0};
    vise_native_ctx_v1 c;
    if (!Call(N_ROUTE_POINT, {AsU64(slot), (uint64_t)(uintptr_t)idx, (uint64_t)(uintptr_t)out}, c)) return false;
    if ((c.returns[0] & 0xFF) == 0) return false;
    x = out[0]; y = out[1];
    return std::isfinite(x) && std::isfinite(y);
}

Handle g_litVeh; int g_litSide = -1;
void SetSide(const Handle* veh, int side) {
    vise_native_ctx_v1 c;
    if (veh && side == g_litSide && veh->lo == g_litVeh.lo && veh->hi == g_litVeh.hi) return;
    if (g_litSide >= 0 && g_litVeh.valid())
        Call(N_INDICATOR, {g_litVeh.lo, g_litVeh.hi, AsU64(g_swapSides ? 1 - g_litSide : g_litSide), AsU64(false)}, c);
    g_litVeh = {}; g_litSide = -1;
    if (veh && side >= 0 && !g_broken) {
        if (Call(N_INDICATOR, {veh->lo, veh->hi, AsU64(g_swapSides ? 1 - side : side), AsU64(true)}, c)) { g_litVeh = *veh; g_litSide = side; }
    }
}
void AllOff() { if (g_litSide >= 0) SetSide(nullptr, -1); }

// ---------------------------------------------------------------- geometry --
struct P { float x, y; };
bool Norm(float& x, float& y) { float l = std::sqrt(x * x + y * y); if (l < 1e-4f) return false; x /= l; y /= l; return true; }
float SignedDeg(float ax, float ay, float bx, float by) {   // + = left (counter-clockwise)
    return (float)(std::atan2(ax * by - ay * bx, ax * bx + ay * by) * 180.0 / 3.14159265358979);
}

enum Decision { D_NONE = -1, D_STRAIGHT = 2 };   // or kSideLeft / kSideRight

int Decide(const P* pts, int n, int i0, float fx, float fy, float lookahead) {
    if (i0 + 1 >= n) return D_NONE;
    float rx = pts[i0 + 1].x - pts[i0].x, ry = pts[i0 + 1].y - pts[i0].y;
    if (!Norm(rx, ry)) return D_NONE;
    float along = 0;
    for (int k = i0 + 1; k + 1 < n; k++) {
        along += std::hypot(pts[k].x - pts[k - 1].x, pts[k].y - pts[k - 1].y);
        if (along > lookahead) break;
        float dx = pts[k + 1].x - pts[k].x, dy = pts[k + 1].y - pts[k].y;
        if (!Norm(dx, dy)) continue;
        float a = SignedDeg(rx, ry, dx, dy);
        if (a >= kTurnDeg) return kSideLeft;
        if (a <= -kTurnDeg) return kSideRight;
    }
    if (std::fabs(SignedDeg(fx, fy, rx, ry)) <= kStraightDeg) return D_STRAIGHT;
    return D_NONE;
}

// --------------------------------------------------- the game's route data --
// A GPS slot (stride 0x2FB90, array at [manager+0x30]) is used by the game
// through a view whose data starts at slot+0x10. From there, parallel arrays per
// route node (cap 2561), read live on 1.0.2.1:
//   +0x0      int32  node count
//   +0x90     vec4   position (x, y, z, lane width)
//   +0xF0A8   int8   road type: 0 street, 1 motorway, 2 ramp / link
//   +0xFAAC   float  distance left to the destination
//   +0x172B4  uint8  flags; bit 0 = a junction / decision point on the route
// The game marks every real junction with bit 0, so a bend without one (a curve
// in the road) never signals. At a junction the route's own shape gives the
// side: for a motorway exit or merge (type 1 <-> 2) even a gentle divergence
// counts; at other junctions the route must really turn.
constexpr uintptr_t kSlotArrayOff = 0x30, kSlotStride = 0x2FB90, kViewOff = 0x10;
constexpr uintptr_t kPointsOff = 0x90, kTypeOff = 0xF0A8, kFlagsOff = 0x172B4;
constexpr int kSlotCap = 2561;
constexpr int kTypeMotorway = 1, kTypeRamp = 2;
constexpr float kHeadingBackM = 30.f;     // incoming heading: the route's last 30 m before the junction
constexpr float kJunctionProbeM = 40.f;   // where the route is 40 m after a junction...
constexpr float kExitProbeM = 60.f;       // ...or 60 m after an exit / merge (they peel off slowly)
float kJunctionTurnDeg = 25.f;  // a junction is a turn past this (settings: JunctionTurnDeg)
float kExitDeg = 3.f;           // an exit / merge needs only this much (settings: ExitDeg)
float kForkDeg = 8.f;           // a motorway or ramp fork, keep left/right (settings: ForkDeg)

bool ReadF32(uintptr_t a, float& o) { __try { o = *(volatile float*)a; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
bool ReadI32(uintptr_t a, int32_t& o) { __try { o = *(volatile int32_t*)a; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }

// a guarded copy of a whole array
bool ReadBlock(uintptr_t a, void* out, size_t n) {
    __try { memcpy(out, (const void*)a, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

uintptr_t SlotData(int slot) {
    uint64_t mgr = 0, arr = 0;
    if (!ReadU64(g_base + kGpsManagerRva, mgr) || mgr < 0x10000) return 0;
    if (!ReadU64((uintptr_t)mgr + kSlotArrayOff, arr) || arr < 0x10000) return 0;
    return (uintptr_t)arr + (uintptr_t)slot * kSlotStride + kViewOff;
}

// The layout is only trusted when it agrees with the game's own natives.
bool ValidateSlot(int slot, int count, uintptr_t& sd) {
    sd = SlotData(slot);
    if (!sd) return false;
    int32_t memCount = 0; float mx = 0, my = 0, nx = 0, ny = 0;
    if (!ReadI32(sd, memCount) || memCount != count || count < 2 || count > kSlotCap) return false;
    if (!ReadF32(sd + kPointsOff, mx) || !ReadF32(sd + kPointsOff + 4, my)) return false;
    if (!RoutePoint(slot, 0, nx, ny)) return false;
    return std::fabs(mx - nx) < 0.05f && std::fabs(my - ny) < 0.05f;
}

struct Route { int n = 0; P pts[kSlotCap]; int8_t type[kSlotCap]; uint8_t flags[kSlotCap]; };
Route g_r;
alignas(16) float g_raw[kSlotCap * 4];

bool ReadRoute(uintptr_t sd, int count, Route& r) {
    if (!ReadBlock(sd + kPointsOff, g_raw, (size_t)count * 16)) return false;
    if (!ReadBlock(sd + kTypeOff, r.type, (size_t)count)) return false;
    if (!ReadBlock(sd + kFlagsOff, r.flags, (size_t)count)) return false;
    for (int i = 0; i < count; i++) {
        r.pts[i] = {g_raw[i * 4], g_raw[i * 4 + 1]};
        if (!std::isfinite(r.pts[i].x) || !std::isfinite(r.pts[i].y)) return false;
    }
    r.n = count;
    return true;
}

// index of the node about `m` metres from node i, going back (dir<0) or ahead (dir>0)
int NodeAt(const P* pts, int n, int i, int dir, float m) {
    int k = i; float along = 0;
    while (along < m) {
        int nk = k + dir;
        if (nk < 0 || nk >= n) break;
        along += std::hypot(pts[nk].x - pts[k].x, pts[nk].y - pts[k].y);
        k = nk;
    }
    return k;
}

// Where the route is `probe` metres after junction i, as an angle off the heading
// the route had coming in (+ = left). Works for sharp turns and slow exits alike.
bool ManeuverDeg(const P* pts, int n, int i, float probe, float& deg) {
    int a = NodeAt(pts, n, i, -1, kHeadingBackM), b = NodeAt(pts, n, i, +1, probe);
    if (a == i || b == i) return false;
    float hx = pts[i].x - pts[a].x, hy = pts[i].y - pts[a].y;
    if (!Norm(hx, hy)) return false;
    float dx = pts[b].x - pts[i].x, dy = pts[b].y - pts[i].y;
    float fwd = dx * hx + dy * hy, lat = hx * dy - hy * dx;
    deg = (float)(std::atan2(lat, fwd > 0.1f ? fwd : 0.1f) * 180.0 / 3.14159265358979);
    return true;
}

// The game's junctions ahead within the lookahead. Returns a side, D_STRAIGHT or D_NONE.
int DecideGame(const Route& r, int i0, float fx, float fy, float lookahead, char* why, size_t whyLen) {
    const P* pts = r.pts; const int n = r.n;
    if (i0 + 1 >= n) return D_NONE;
    float rx = pts[i0 + 1].x - pts[i0].x, ry = pts[i0 + 1].y - pts[i0].y;
    if (!Norm(rx, ry)) return D_NONE;
    float along = 0;
    for (int k = i0 + 1; k + 1 < n; k++) {
        along += std::hypot(pts[k].x - pts[k - 1].x, pts[k].y - pts[k - 1].y);
        if (along > lookahead) break;
        if (!(r.flags[k] & 1)) continue;                       // not a junction: curves never signal
        int tin = r.type[k - 1], tout = r.type[k + 1];
        bool fast_in = tin == kTypeMotorway || tin == kTypeRamp, fast_out = tout == kTypeMotorway || tout == kTypeRamp;
        bool exitMerge = (tin == kTypeMotorway && tout == kTypeRamp) || (tin == kTypeRamp && tout == kTypeMotorway);
        bool fork = !exitMerge && fast_in && fast_out;     // motorway/motorway or ramp/ramp split
        float limit = exitMerge ? kExitDeg : fork ? kForkDeg : kJunctionTurnDeg;
        float deg;
        if (!ManeuverDeg(pts, n, k, (exitMerge || fork) ? kExitProbeM : kJunctionProbeM, deg)) continue;
        if (std::fabs(deg) >= limit) {
            sprintf_s(why, whyLen, "%s %+.0f deg at %.0f m",
                      exitMerge ? (tin == kTypeMotorway ? "motorway exit" : "merge") : fork ? "fork, keep" : "junction", deg, along);
            return deg > 0 ? kSideLeft : kSideRight;
        }
    }
    if (std::fabs(SignedDeg(fx, fy, rx, ry)) <= kStraightDeg) return D_STRAIGHT;
    return D_NONE;
}

// ------------------------------------------------------------------ script --
int g_slot = -1;
int g_pending = D_NONE, g_pendingN = 0;
P g_pts[kMaxPoints];
bool g_codesWarned = false;

int FindSlot(int& count) {
    int mask = GpsSlotMask();
    if (mask < 0) { Break("GPS manager unreadable (different game build?)"); return -1; }
    if (g_slot >= 0 && (mask & (1 << g_slot)) && HasRoute(g_slot, count)) return g_slot;
    if (g_slot >= 0) g_slot = -1;
    for (int s = 0; s < 8 && !g_broken; s++)
        if ((mask & (1 << s)) && HasRoute(s, count)) { g_slot = s; return s; }
    return -1;
}

void Step() {
    Handle veh;
    if (!PlayerVehicle(veh)) { AllOff(); return; }
    int count = 0;
    int slot = FindSlot(count);
    if (slot < 0) { AllOff(); return; }

    float px, py, fx, fy, speed;
    if (!Vec(N_COORDS, veh, true, px, py) || !Vec(N_FORWARD, veh, false, fx, fy) || !Speed(veh, speed)) return;
    if (speed < kMinSpeed) return;                       // stopped: keep what is on
    if (!Norm(fx, fy)) return;
    float lookahead = speed * kLookaheadSecs;
    if (lookahead < kMinLookahead) lookahead = kMinLookahead;
    if (lookahead > kMaxLookahead) lookahead = kMaxLookahead;

    // preferred path: the game's own route data, read from the validated slot
    uintptr_t sd = 0;
    if (ValidateSlot(slot, count, sd) && ReadRoute(sd, count, g_r)) {
        int best = 0; float bestD = 1e30f;
        for (int i = 0; i < g_r.n; i++) {
            float d = (g_r.pts[i].x - px) * (g_r.pts[i].x - px) + (g_r.pts[i].y - py) * (g_r.pts[i].y - py);
            if (d < bestD) { bestD = d; best = i; }
        }
        if (bestD > kOffRouteM * kOffRouteM) { AllOff(); return; }
        char why[96] = {};
        int d = DecideGame(g_r, best, fx, fy, lookahead, why, sizeof(why));
        if (d == D_NONE) return;
        if (d != g_pending) { g_pending = d; g_pendingN = 1; } else g_pendingN++;
        if (g_pendingN < kConfirmPolls) return;
        if (d == D_STRAIGHT) AllOff();
        else {
            SetSide(&veh, d);
        }
        return;
    }
    if (!g_codesWarned) { g_codesWarned = true; Log(VISE_LOG_WARN, "AutoIndicators: GPS slot layout did not check out; using the bend only"); }

    int n = 0, best = 0; float bestD = 1e30f, alongFromBest = 0;
    int limit = count < kMaxPoints ? count : kMaxPoints;
    for (int i = 0; i < limit; i++) {
        float x, y;
        if (!RoutePoint(slot, i, x, y)) break;
        g_pts[n++] = {x, y};
        float d = (x - px) * (x - px) + (y - py) * (y - py);
        if (d < bestD) { bestD = d; best = n - 1; alongFromBest = 0; }
        else if (n > 1) alongFromBest += std::hypot(x - g_pts[n - 2].x, y - g_pts[n - 2].y);
        if (n > best + 4 && alongFromBest > lookahead + 20) break;
    }
    if (n < 2 || bestD > kOffRouteM * kOffRouteM) { AllOff(); return; }

    int d = Decide(g_pts, n, best, fx, fy, lookahead);
    if (d == D_NONE) return;
    if (d != g_pending) { g_pending = d; g_pendingN = 1; } else g_pendingN++;
    if (g_pendingN < kConfirmPolls) return;
    if (d == D_STRAIGHT) AllOff();
    else SetSide(&veh, d);
}

bool GameInFront() {
    HWND fg = GetForegroundWindow(); DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

// ---------------------------------------------------------------- settings --
// plugins\AutoIndicators\AutoIndicators.ini, written with the defaults the first
// time and read again whenever it changes (a couple of seconds, game running).
char g_iniPath[MAX_PATH] = {};
FILETIME g_iniTime = {};

const char kDefaultIni[] =
"; AutoIndicators - turn signals that follow the GPS (VISE plugin by LoronsoDev)\r\n"
"; Edit and save while the game runs: changes apply within about 2 seconds.\r\n"
"; With VISE Menu installed the same settings are under Extensions & Custom Menus.\r\n"
"\r\n"
"[AutoIndicators]\r\n"
"; 1 = on, 0 = off (Ctrl+Shift+I toggles in game)\r\n"
"Enabled=1\r\n"
"\r\n"
"; How early to signal: seconds of driving before the maneuver, kept between the two distances.\r\n"
"WarnSeconds=3.45\r\n"
"MinWarnDistanceM=29\r\n"
"MaxWarnDistanceM=138\r\n"
"\r\n"
"; How much the route must turn at a junction to signal (degrees).\r\n"
";   JunctionTurnDeg: junctions with a street\r\n"
";   ForkDeg:         motorway or ramp forks (keep left / right)\r\n"
";   ExitDeg:         motorway exits and merges\r\n"
"JunctionTurnDeg=25\r\n"
"ForkDeg=8\r\n"
"ExitDeg=3\r\n"
"\r\n"
"; The indicator goes off once the car points along the route within this many degrees.\r\n"
"StraightAgainDeg=15\r\n"
"\r\n"
"; Below this speed nothing changes (keeps the indicator on at traffic lights).\r\n"
"HoldBelowKmh=5\r\n"
"\r\n"
"; 1 if the wrong side blinks\r\n"
"SwapSides=0\r\n";

float IniF(const char* key, float def, float lo, float hi) {
    char buf[64];
    GetPrivateProfileStringA("AutoIndicators", key, "", buf, sizeof(buf), g_iniPath);
    if (!buf[0]) return def;
    char* end = nullptr;
    float v = strtof(buf, &end);
    if (end == buf || !std::isfinite(v)) return def;
    return v < lo ? lo : v > hi ? hi : v;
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
    kLookaheadSecs   = IniF("WarnSeconds", 3.45f, 0.5f, 10.f);
    kMinLookahead    = IniF("MinWarnDistanceM", 29.f, 5.f, 300.f);
    kMaxLookahead    = IniF("MaxWarnDistanceM", 138.f, 10.f, 500.f);
    if (kMaxLookahead < kMinLookahead) kMaxLookahead = kMinLookahead;
    kJunctionTurnDeg = IniF("JunctionTurnDeg", 25.f, 5.f, 90.f);
    kForkDeg         = IniF("ForkDeg", 8.f, 1.f, 45.f);
    kExitDeg         = IniF("ExitDeg", 3.f, 0.5f, 45.f);
    kStraightDeg     = IniF("StraightAgainDeg", 15.f, 2.f, 60.f);
    kMinSpeed        = IniF("HoldBelowKmh", 5.f, 0.f, 60.f) / 3.6f;
    g_swapSides      = IniF("SwapSides", 0.f, 0.f, 1.f) >= 0.5f;
    g_enabled = IniF("Enabled", 1.f, 0.f, 1.f) >= 0.5f;
    if (first)
        Log(VISE_LOG_INFO, "AutoIndicators: settings: warn %.2f s (%.0f..%.0f m), junction %.0f, fork %.0f, exit %.1f deg, straight %.0f deg, hold below %.0f km/h%s",
            kLookaheadSecs, kMinLookahead, kMaxLookahead, kJunctionTurnDeg, kForkDeg, kExitDeg,
            kStraightDeg, kMinSpeed * 3.6f, g_swapSides ? ", sides swapped" : "");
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
    // VISE loads plugins from shadow copies in plugins\\.vise-hot (for hot reload): the
    // settings belong next to the real plugin, so step out of that folder
    char hotDir[MAX_PATH] = {};
    size_t len = strlen(path);
    const char kHot[] = "\\.vise-hot\\";
    if (len >= sizeof(kHot) - 1 && _stricmp(path + len - (sizeof(kHot) - 1), kHot) == 0) {
        strcpy_s(hotDir, path);
        path[len - (sizeof(kHot) - 2)] = 0;                // keep the backslash before ".vise-hot"
    }
    char dir[MAX_PATH]; sprintf_s(dir, "%sAutoIndicators", path);
    CreateDirectoryA(dir, nullptr);
    sprintf_s(g_iniPath, "%s\\AutoIndicators.ini", dir);
    // 1.0.0 wrote its settings into the shadow folder: move them over once
    if (hotDir[0]) {
        char hotIni[MAX_PATH], hotSub[MAX_PATH];
        sprintf_s(hotSub, "%sAutoIndicators", hotDir);
        sprintf_s(hotIni, "%s\\AutoIndicators.ini", hotSub);
        if (GetFileAttributesA(g_iniPath) == INVALID_FILE_ATTRIBUTES && GetFileAttributesA(hotIni) != INVALID_FILE_ATTRIBUTES)
            MoveFileA(hotIni, g_iniPath);
        else if (GetFileAttributesA(hotIni) != INVALID_FILE_ATTRIBUTES)
            DeleteFileA(hotIni);
        RemoveDirectoryA(hotSub);                          // only when empty
    }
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
const char kPage[] = "loronsodev_autoindicators";
vise_menu_ext_handle_t g_mSub = 0, g_mEnabled = 0, g_mWarn = 0, g_mMin = 0, g_mMax = 0, g_mJunction = 0,
    g_mFork = 0, g_mExit = 0, g_mStraight = 0, g_mHold = 0, g_mSwap = 0;

void IniPut(const char* key, const char* value) {
    if (g_iniPath[0]) WritePrivateProfileStringA("AutoIndicators", key, value, g_iniPath);
    g_reloadNow = true;
}
void IniPutF(const char* key, float v) { char b[32]; sprintf_s(b, "%.2f", v); IniPut(key, b); }
void IniPutI(const char* key, int v) { char b[32]; sprintf_s(b, "%d", v); IniPut(key, b); }

void VISE_CALL OnEnabled(void*, int32_t v) { IniPutI("Enabled", v ? 1 : 0); }
void VISE_CALL OnWarn(void*, float v) { IniPutF("WarnSeconds", v); }
void VISE_CALL OnMin(void*, int32_t v) { IniPutI("MinWarnDistanceM", v); }
void VISE_CALL OnMax(void*, int32_t v) { IniPutI("MaxWarnDistanceM", v); }
void VISE_CALL OnJunction(void*, int32_t v) { IniPutI("JunctionTurnDeg", v); }
void VISE_CALL OnFork(void*, int32_t v) { IniPutI("ForkDeg", v); }
void VISE_CALL OnExit(void*, float v) { IniPutF("ExitDeg", v); }
void VISE_CALL OnStraight(void*, int32_t v) { IniPutI("StraightAgainDeg", v); }
void VISE_CALL OnHold(void*, int32_t v) { IniPutI("HoldBelowKmh", v); }
void VISE_CALL OnSwap(void*, int32_t v) { IniPutI("SwapSides", v ? 1 : 0); }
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
    if (m->register_submenu(kPage, "Auto Indicators", "Turn signals that follow the GPS (LoronsoDev). Saved to AutoIndicators.ini.", &g_mSub) != VISE_OK) return;
    g_menu = m;
    m->register_header(kPage, "Signals", &g_mDummy);
    m->register_toggle(kPage, "Enabled", "Switch the mod on or off (also Ctrl+Shift+I).", g_enabled ? 1 : 0, OnEnabled, nullptr, &g_mEnabled);
    m->register_float(kPage, "Warn time (s)", "How long before the maneuver the indicator comes on, in seconds of driving.",
                      kLookaheadSecs, 0.5f, 10.f, 0.25f, OnWarn, nullptr, &g_mWarn);
    m->register_int(kPage, "Min warn distance (m)", "The warn time never gives less than this.", (int32_t)kMinLookahead, 5, 300, 1, OnMin, nullptr, &g_mMin);
    m->register_int(kPage, "Max warn distance (m)", "The warn time never gives more than this.", (int32_t)kMaxLookahead, 10, 500, 5, OnMax, nullptr, &g_mMax);
    m->register_header(kPage, "When to signal", &g_mDummy);
    m->register_int(kPage, "Street junction (deg)", "How much the route must turn at a junction with a street.", (int32_t)kJunctionTurnDeg, 5, 90, 1, OnJunction, nullptr, &g_mJunction);
    m->register_int(kPage, "Motorway fork (deg)", "Keep left / right where a motorway or ramp splits.", (int32_t)kForkDeg, 1, 45, 1, OnFork, nullptr, &g_mFork);
    m->register_float(kPage, "Motorway exit (deg)", "Motorway exits and merges: only this much is needed to know the side.", kExitDeg, 0.5f, 45.f, 0.5f, OnExit, nullptr, &g_mExit);
    m->register_int(kPage, "Straight again (deg)", "The indicator goes off once the car points along the route within this.", (int32_t)kStraightDeg, 2, 60, 1, OnStraight, nullptr, &g_mStraight);
    m->register_int(kPage, "Hold below (km/h)", "Below this speed nothing changes (keeps the signal at traffic lights).", (int32_t)std::lround(kMinSpeed * 3.6f), 0, 60, 1, OnHold, nullptr, &g_mHold);
    m->register_toggle(kPage, "Swap sides", "Turn on if the wrong side blinks.", g_swapSides ? 1 : 0, OnSwap, nullptr, &g_mSwap);
    m->register_action(kPage, "Reset to defaults", "Writes the default settings back to AutoIndicators.ini.", OnReset, nullptr, &g_mDummy);
    g_menuOn = true;
    Log(VISE_LOG_INFO, "AutoIndicators: submenu added to VISE Menu (Extensions & Custom Menus)");
}

void SyncMenu() {
    if (!g_menuOn || !g_menu) return;
    const vise_menu_ext_v1* m = g_menu;
    if (g_mEnabled) m->set_toggle_state(g_mEnabled, g_enabled ? 1 : 0);
    if (g_mWarn) m->set_float(g_mWarn, kLookaheadSecs);
    if (g_mMin) m->set_int(g_mMin, (int32_t)std::lround(kMinLookahead));
    if (g_mMax) m->set_int(g_mMax, (int32_t)std::lround(kMaxLookahead));
    if (g_mJunction) m->set_int(g_mJunction, (int32_t)std::lround(kJunctionTurnDeg));
    if (g_mFork) m->set_int(g_mFork, (int32_t)std::lround(kForkDeg));
    if (g_mExit) m->set_float(g_mExit, kExitDeg);
    if (g_mStraight) m->set_int(g_mStraight, (int32_t)std::lround(kStraightDeg));
    if (g_mHold) m->set_int(g_mHold, (int32_t)std::lround(kMinSpeed * 3.6f));
    if (g_mSwap) m->set_toggle_state(g_mSwap, g_swapSides ? 1 : 0);
}

void DetachMenu() {
    if (g_menuOn && g_menu && g_mSub) g_menu->unregister_submenu(g_mSub);
    g_menuOn = false; g_menu = nullptr;
}

int g_iniTick = 0;
void VISE_CALL Script(void*) {
    bool toggleWas = false;
    while (g_running.load()) {
        g_host->script_wait(g_host->ctx, kPollMs);
        if (!g_menuOn && (g_iniTick % 5) == 0) TryAttachMenu();
        if (g_resetNow.exchange(false) && g_iniPath[0]) {
            DeleteFileA(g_iniPath);
            LoadSettings(true);
            Log(VISE_LOG_INFO, "AutoIndicators: settings reset to defaults");
        }
        if (g_iniPath[0] && (g_reloadNow.exchange(false) || ++g_iniTick >= 10)) { g_iniTick = 0; LoadSettings(false); }
        bool toggle = GameInFront() && (GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                      (GetAsyncKeyState(VK_SHIFT) & 0x8000) && (GetAsyncKeyState('I') & 0x8000);
        if (toggle && !toggleWas) {
            g_enabled = !g_enabled.load();
            Log(VISE_LOG_INFO, "AutoIndicators: %s", g_enabled.load() ? "on" : "off");
            IniPutI("Enabled", g_enabled.load() ? 1 : 0);
        }
        toggleWas = toggle;

        if (g_broken || !g_enabled.load()) { if (!g_broken) AllOff(); continue; }
        if (!g_base) { g_base = FindLarpImage(); if (!g_base) continue; }
        Step();
    }
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    if (!vise_host_compatible(host) || !info) return VISE_ERR_ABI_MISMATCH;
    g_host = host;
    info->size = sizeof(*info);
    info->abi_major = VISE_ABI_MAJOR; info->abi_minor = VISE_ABI_MINOR;
    static const char kName[] = "Auto Indicators", kVer[] = "1.0.2", kAuthor[] = "LoronsoDev";
    info->name = {kName, sizeof(kName) - 1}; info->version = {kVer, sizeof(kVer) - 1}; info->author = {kAuthor, sizeof(kAuthor) - 1};

    // the hashes above were read for 1.0.2.1 and are called by hash; the names only serve this
    // check. Some VISE setups name a native differently (or not at all): note it and go on, a
    // native the game really lacks fails on its first call and turns the mod off cleanly
    for (Native* n : kAll) {
        uint64_t h = 0;
        if (host->resolve_native_name(host->ctx, {n->name, strlen(n->name)}, &h) != VISE_OK || h != n->hash)
            Log(VISE_LOG_INFO, "AutoIndicators: VISE's native map does not list %s as 0x%016llX; using the hash", n->name, (unsigned long long)n->hash);
    }
    vise_target_image_info_v1 ti{}; ti.size = sizeof(ti);
    if (host->target_image(host->ctx, &ti) == VISE_OK && ti.build.len &&
        !(ti.build.len == 7 && memcmp(ti.build.data, "1.0.2.1", 7) == 0)) {
        Log(VISE_LOG_WARN, "AutoIndicators: game build is not 1.0.2.1; not starting");
        return VISE_ERR_NOT_SUPPORTED;
    }
    InitSettingsPath();
    if (g_iniPath[0]) LoadSettings(true);
    if (host->register_script(host->ctx, Script, nullptr, &g_script) != VISE_OK) return VISE_ERR_UNAVAILABLE;
    Log(VISE_LOG_INFO, "AutoIndicators 1.0.2 loaded (Ctrl+Shift+I toggles); using the game's junctions");
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    g_running = false;
    DetachMenu();
    if (host && vise_handle_valid(g_script)) host->unregister_script(host->ctx, g_script);
    g_host = nullptr;
}
