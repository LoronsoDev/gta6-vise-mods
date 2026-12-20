#include "RealisticDamage.cpp"
#include <cstdio>
#include <vector>

static int fails = 0;
static void check(const char* name, long long got, long long want) {
    printf("%s %s (got %lld want %lld)\n", got == want ? "PASS" : "FAIL", name, got, want);
    if (got != want) fails++;
}

// A script array laid out like the one GET_PED_NEARBY_VEHICLES returns.
struct FakeArray {
    std::vector<uint8_t> mem = std::vector<uint8_t>(kArrData + 16 * 40, 0);
    FakeArray(uint32_t count, uint32_t cap, uint32_t stride = 16, uint8_t flags = 0) {
        memcpy(&mem[kArrCount], &count, 4); memcpy(&mem[kArrCap], &cap, 4); memcpy(&mem[kArrStride], &stride, 4);
        mem[kArrFlags] = flags;
        for (uint32_t i = 0; i < count && i < 40; i++) { uint64_t lo = 0x1000 + i, hi = 0x2000 + i; memcpy(&mem[kArrData + i * 16], &lo, 8); memcpy(&mem[kArrData + i * 16 + 8], &hi, 8); }
    }
    uintptr_t at() { return (uintptr_t)mem.data(); }
};

int main() {
    Handle out[64];
    { FakeArray a(5, 32); int n = ReadHandleArray(a.at(), out, 64);
      check("five cars", n, 5); check("first lo", (long long)out[0].lo, 0x1000); check("last hi", (long long)out[4].hi, 0x2004); }
    { FakeArray a(0, 32); check("no cars", ReadHandleArray(a.at(), out, 64), 0); }
    { FakeArray a(40, 40); check("capped to the buffer", ReadHandleArray(a.at(), out, 16), 16); }
    { FakeArray a(5, 32, 8); check("wrong element size refused", ReadHandleArray(a.at(), out, 64), -1); }
    { FakeArray a(5, 32, 16, 1); check("other storage refused", ReadHandleArray(a.at(), out, 64), -1); }
    { FakeArray a(33, 32); check("count over capacity refused", ReadHandleArray(a.at(), out, 64), -1); }
    check("null refused", ReadHandleArray(0, out, 64), -1);
    check("unreadable refused", ReadHandleArray(0x10010, out, 64), -1);

    // the default ini parses back to the defaults
    char tmp[MAX_PATH]; GetTempPathA(MAX_PATH, tmp);
    sprintf_s(g_iniPath, "%sRealisticDamage-test.ini", tmp);
    DeleteFileA(g_iniPath);
    g_multMine = 0; g_multOthers = 0; g_partsBreak = false; g_wheelsBreak = false; g_includeMission = true;
    LoadSettings(true);
    check("default your car x100", std::lround(g_multMine * 100), 200);
    check("default others x100", std::lround(g_multOthers * 100), 300);
    check("default parts", g_partsBreak, 1);
    check("default wheels", g_wheelsBreak, 1);
    check("default mission", g_includeMission, 0);
    check("default enabled", g_enabled.load(), 1);
    WritePrivateProfileStringA("RealisticDamage", "OtherCarsDeformation", "99", g_iniPath);
    LoadSettings(true);
    check("others clamped x100", std::lround(g_multOthers * 100), 2000);
    check("your car untouched x100", std::lround(g_multMine * 100), 200);
    DeleteFileA(g_iniPath);

    // the multiplier lowers the stiffness: x1 keeps the car's own value, x2 ~0.39, below 1 stiffer
    check("x1 keeps own x1000", std::lround(StiffnessFor(1.f, 1.f) * 1000), 1000);
    check("x2 -> 0.392 x1000", std::lround(StiffnessFor(1.f, 2.f) * 1000), 392);
    check("x2 of a 0.5 car x1000", std::lround(StiffnessFor(0.5f, 2.f) * 1000), 196);
    check("x0.5 stiffer x1000", std::lround(StiffnessFor(1.f, 0.5f) * 1000), 2549);

    // failing engine (threshold 0.7, 5 min -> 0.14/min; idle x1, +0.5 at 100 km/h)
    check("healthy engine untouched x1000", std::lround(EngineStep(0.9f, 0.7f, 5.f, 1.f, 0.5f, 20.f, 0.5f) * 1000), 900);
    check("dead engine stays 0", std::lround(EngineStep(0.f, 0.7f, 5.f, 1.f, 0.5f, 20.f, 0.5f) * 1000), 0);
    // 0.7 over 5 min = 0.002333/s; at 27.8 m/s factor 1.5 -> 0.0035/s; 60 s -> -0.21
    check("one minute at 100 km/h x1000", std::lround(EngineStep(0.5f, 0.7f, 5.f, 1.f, 0.5f, 27.8f, 60.f) * 1000), 290);
    check("one minute idling x1000", std::lround(EngineStep(0.5f, 0.7f, 5.f, 1.f, 0.5f, 0.f, 60.f) * 1000), 360);
    check("never below 0", std::lround(EngineStep(0.01f, 0.7f, 5.f, 1.f, 0.5f, 27.8f, 60.f) * 1000), 0);
    check("engine failing on by default", g_engineFails, 1);
    check("engine below 70%", std::lround(g_engineBelow * 100), 70);
    check("last gasp 15 s", std::lround(g_lastGasp), 15);
    check("dies after 7 min", std::lround(g_engineMinutes), 7);
    check("idle wear 0.2 x10", std::lround(g_wearIdle * 10), 2);
    check("extra at 100 0.2 x10", std::lround(g_wearAt100 * 10), 2);

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
