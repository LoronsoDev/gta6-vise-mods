#include "ImmersiveLights.cpp"
#include <cstdio>
#include <vector>

static int fails = 0;
static void check(const char* name, long long got, long long want) {
    printf("%s %s (got %lld want %lld)\n", got == want ? "PASS" : "FAIL", name, got, want);
    if (got != want) fails++;
}

int main() {
    // crashes: a big drop at once; first look and slow wear are not crashes
    check("first look is no crash", IsCrash(-1.f, 0.9f, -1.f, 0.9f), 0);
    check("body drop 3% is a crash", IsCrash(1.0f, 0.97f, 1.0f, 1.0f), 1);
    check("engine drop 6% is a crash", IsCrash(1.0f, 1.0f, 0.8f, 0.74f), 1);
    check("a scratch is no crash", IsCrash(1.0f, 0.995f, 1.0f, 0.99f), 0);
    check("engine wear is no crash", IsCrash(0.9f, 0.9f, 0.5f, 0.499f), 0);
    check("a repair is no crash", IsCrash(0.5f, 1.0f, 0.2f, 1.0f), 0);

    // deceleration over the window
    SpeedRing r;
    check("no history, no deceleration", std::lround(Decel(r, 1000, 20.f) * 10), 0);
    // 30 m/s at t=0, then 28 m/s at t=200 ms -> 10 m/s2
    r.push(0, 30.f);
    for (ULONGLONG t = 50; t < 200; t += 50) r.push(t, 30.f - (float)t / 100.f);
    check("10 m/s2 braking x10", std::lround(Decel(r, 200, 28.f) * 10), 100);
    ULONGLONG when; float was;
    check("speed 200 ms ago found", r.before(200, 200, when, was), 1);
    check("that speed x10", std::lround(was * 10), 300);
    check("accelerating is negative", Decel(r, 200, 32.f) < 0.f, 1);

    // emergency braking: from speed and hard enough
    check("hard from 100 km/h", IsEmergencyBraking(9.f, 100.f / 3.6f, 50.f, 7.f), 1);
    check("hard but slow (30 km/h)", IsEmergencyBraking(9.f, 30.f / 3.6f, 50.f, 7.f), 0);
    check("ordinary braking at speed", IsEmergencyBraking(4.f, 100.f / 3.6f, 50.f, 7.f), 0);
    check("exactly at the limits", IsEmergencyBraking(7.f, 50.f / 3.6f + 0.001f, 50.f, 7.f), 1);

    // flashing phase
    check("flash on at 0", FlashOn(0), 1);
    check("flash off at 120", FlashOn(kFlashHalfMs), 0);
    check("flash on at 240", FlashOn(2 * kFlashHalfMs), 1);

    // nearby car array, as the game hands it back
    {
        std::vector<uint8_t> mem(kArrData + 16 * 4, 0);
        uint32_t count = 3, cap = 4, stride = 16;
        memcpy(&mem[kArrCount], &count, 4); memcpy(&mem[kArrCap], &cap, 4); memcpy(&mem[kArrStride], &stride, 4);
        for (uint32_t i = 0; i < count; i++) { uint64_t lo = 0x100 + i, hi = 0x200 + i; memcpy(&mem[kArrData + i * 16], &lo, 8); memcpy(&mem[kArrData + i * 16 + 8], &hi, 8); }
        Handle out[8];
        check("three cars", ReadHandleArray((uintptr_t)mem.data(), out, 8), 3);
        check("last car hi", (long long)out[2].hi, 0x202);
        stride = 8; memcpy(&mem[kArrStride], &stride, 4);
        check("unknown layout refused", ReadHandleArray((uintptr_t)mem.data(), out, 8), -1);
    }

    // the default ini parses back to the defaults
    char tmp[MAX_PATH]; GetTempPathA(MAX_PATH, tmp);
    sprintf_s(g_iniPath, "%sImmersiveLights-test.ini", tmp);
    DeleteFileA(g_iniPath);
    g_holdBrake = g_emergency = g_crashHazards = g_brokenHazards = g_otherCars = false;
    g_emergMinKmh = 0; g_emergDecel = 0;
    LoadSettings(true);
    check("brake lights when stopped", g_holdBrake, 1);
    check("emergency braking", g_emergency, 1);
    check("emergency from 50 km/h", std::lround(g_emergMinKmh), 50);
    check("emergency 7 m/s2", std::lround(g_emergDecel), 7);
    check("crash hazards", g_crashHazards, 1);
    check("breakdown hazards", g_brokenHazards, 1);
    check("other cars", g_otherCars, 1);
    check("enabled", g_enabled.load(), 1);
    WritePrivateProfileStringA("ImmersiveLights", "EmergencyDecelMs2", "99", g_iniPath);
    WritePrivateProfileStringA("ImmersiveLights", "OtherCarsToo", "0", g_iniPath);
    LoadSettings(true);
    check("decel clamped to 20", std::lround(g_emergDecel), 20);
    check("other cars off", g_otherCars, 0);
    DeleteFileA(g_iniPath);

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
