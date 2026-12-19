#include "AutoIndicators.cpp"
#include <cstdio>
#include <vector>

static int fails = 0;
static void check(const char* name, long long got, long long want) {
    printf("%s %s (got %lld want %lld)\n", got == want ? "PASS" : "FAIL", name, got, want);
    if (got != want) fails++;
}

// A fake slot view laid out like the game's (data = slot + 0x10).
struct Fake {
    std::vector<uint8_t> mem = std::vector<uint8_t>(kSlotStride + 64, 0);
    uintptr_t sd() { return ((uintptr_t)mem.data() + 15) & ~(uintptr_t)15; }
    int n = 0;
    void add(float x, float y, int type, bool junction = false) {
        float* p = (float*)(sd() + kPointsOff + n * 16); p[0] = x; p[1] = y; p[2] = 0; p[3] = 4;
        *(int8_t*)(sd() + kTypeOff + n) = (int8_t)type;
        *(uint8_t*)(sd() + kFlagsOff + n) = junction ? 0x01 : 0x00;
        n++; *(int32_t*)sd() = n;
    }
    Route& route() { static Route r; if (!ReadRoute(sd(), n, r)) { printf("ReadRoute failed\n"); fails++; } return r; }
};

// street north every 5 m to y=100, then a 90 deg turn at (0,100)
static Fake CityTurn(bool left, bool flagged) {
    Fake f;
    for (int y = 0; y <= 100; y += 5) f.add(0, (float)y, 0, flagged && y == 100);
    for (int x = 5; x <= 80; x += 5) f.add(left ? -(float)x : (float)x, 100, 0);
    return f;
}
// motorway north 5 m apart, a ramp from node 40 (y=200) peeling off 1.5 deg / 5 m up to 15 deg
static Fake Motorway(bool rightSide, bool flagged, int rampType = kTypeRamp) {
    Fake f; float x = 0, y = 0, h = 0;
    for (int i = 0; i <= 40; i++) { f.add(x, y, kTypeMotorway, flagged && i == 40); y += 5; }
    for (int i = 0; i < 40; i++) {
        if (h < 15) h += 1.5f;
        float r = h * 3.14159265f / 180.f * (rightSide ? 1 : -1);
        x += 5 * std::sin(r); y += 5 * std::cos(r); f.add(x, y, rampType);
    }
    return f;
}

int main(int argc, char** argv) {
    if (argc > 1 && strcmp(argv[1], "--print-ini-path") == 0) { InitSettingsPath(); printf("%s\n", g_iniPath); return 0; }
    char why[96];
    // ---- geometry fallback (unchanged)
    P left[] = {{0,0},{0,10},{0,20},{0,30},{0,40},{-10,40},{-20,40}};
    check("fallback: left turn ahead", Decide(left, 7, 1, 0, 1, 30), kSideLeft);

    // ---- city junctions: car at y=40 (node 8), heading north, 60 m lookahead
    { Fake f = CityTurn(true, true);  check("city: flagged left turn",  DecideGame(f.route(), 8, 0, 1, 70, why, sizeof why), kSideLeft);  printf("     why: %s\n", why); }
    { Fake f = CityTurn(false, true); check("city: flagged right turn", DecideGame(f.route(), 8, 0, 1, 70, why, sizeof why), kSideRight); }
    { Fake f = CityTurn(true, false); check("city: same bend, no junction (a curve) -> nothing", DecideGame(f.route(), 8, 0, 1, 70, why, sizeof why), D_STRAIGHT); }
    { Fake f = CityTurn(true, true);  check("city: turn beyond lookahead -> straight", DecideGame(f.route(), 8, 0, 1, 40, why, sizeof why), D_STRAIGHT); }
    {
        // a junction passed straight on: flagged node with the road going on north
        Fake f; for (int y = 0; y <= 200; y += 5) f.add(0, (float)y, 0, y == 100);
        check("city: straight through a junction -> straight", DecideGame(f.route(), 8, 0, 1, 70, why, sizeof why), D_STRAIGHT);
    }

    // ---- motorway: 120 km/h = 33 m/s -> 100 m lookahead; car at node 22 (y=110), exit at y=200 (90 m)
    float look = 33.3f * kLookaheadSecs; if (look > kMaxLookahead) look = kMaxLookahead;
    { Fake f = Motorway(true, true);  check("motorway: exit right 90 m ahead",  DecideGame(f.route(), 22, 0, 1, look, why, sizeof why), kSideRight); printf("     why: %s (lookahead %.0f m)\n", why, look); }
    { Fake f = Motorway(false, true); check("motorway: exit left 90 m ahead",   DecideGame(f.route(), 22, 0, 1, look, why, sizeof why), kSideLeft); }
    { Fake f = Motorway(true, false); check("motorway: same divergence, no junction -> nothing", DecideGame(f.route(), 22, 0, 1, look, why, sizeof why), D_STRAIGHT); }
    { Fake f = Motorway(true, true, kTypeMotorway); check("motorway: split into two motorways, keep right (fork)", DecideGame(f.route(), 22, 0, 1, look, why, sizeof why), kSideRight); }
    { Fake f = Motorway(true, true);  check("motorway: exit 150 m ahead (beyond lookahead) -> straight", DecideGame(f.route(), 10, 0, 1, look, why, sizeof why), D_STRAIGHT); }

    // ---- merge: ramp (2) joining the motorway (1), drifting left 8 deg
    {
        Fake f; float x = 0, y = 0;
        for (int i = 0; i <= 30; i++) { f.add(x, y, kTypeRamp, i == 30); y += 5; }
        for (int i = 0; i < 30; i++) { x -= 5 * std::sin(8 * 3.14159265f / 180.f); y += 5 * std::cos(8 * 3.14159265f / 180.f); f.add(x, y, kTypeMotorway); }
        check("merge: ramp to motorway, left -> left", DecideGame(f.route(), 15, 0, 1, look, why, sizeof why), kSideLeft);
        printf("     why: %s\n", why);
    }
    // ---- forks ("keep left / right"): a flagged split where both sides are motorway or ramp
    auto Split = [](int typeIn, int typeOut, float maxDeg, float stepDeg, bool right) {
        Fake f; float x = 0, y = 0, h = 0;
        for (int i = 0; i <= 40; i++) { f.add(x, y, typeIn, i == 40); y += 5; }
        for (int i = 0; i < 40; i++) {
            if (h < maxDeg) h += stepDeg;
            float r = h * 3.14159265f / 180.f * (right ? 1 : -1);
            x += 5 * std::sin(r); y += 5 * std::cos(r); f.add(x, y, typeOut);
        }
        return f;
    };
    { Fake f = Split(kTypeRamp, kTypeRamp, 15, 1.5f, true);
      check("fork: ramp splits, keep right", DecideGame(f.route(), 22, 0, 1, look, why, sizeof why), kSideRight); printf("     why: %s\n", why); }
    { Fake f = Split(kTypeMotorway, kTypeMotorway, 15, 1.5f, false);
      check("fork: motorway splits, keep left", DecideGame(f.route(), 22, 0, 1, look, why, sizeof why), kSideLeft); }
    { // staying on a motorway that curves like a motorway (radius ~600 m) past a flagged junction
      Fake f = Split(kTypeMotorway, kTypeMotorway, 30, 0.48f, true);
      check("fork: motorway's own curve past a junction -> nothing", DecideGame(f.route(), 22, 0, 1, look, why, sizeof why), D_STRAIGHT); }
    { // the same gentle curve at a flagged junction with a street: 25 deg rule, nothing
      Fake f = Split(0, 0, 15, 1.5f, true);
      check("street junction with a gentle bend -> nothing", DecideGame(f.route(), 22, 0, 1, look, why, sizeof why), D_STRAIGHT); }
    // ---- settings file
    {
        GetTempPathA(MAX_PATH, g_iniPath); strcat_s(g_iniPath, "ai_test_settings.ini");
        DeleteFileA(g_iniPath);
        LoadSettings(true);                                   // writes the defaults
        check("ini: default file created", GetFileAttributesA(g_iniPath) != INVALID_FILE_ATTRIBUTES, 1);
        check("ini: default warn 3.45 s (x100)", (long long)std::lround(kLookaheadSecs * 100), 345);
        check("ini: default max 138 m", (long long)kMaxLookahead, 138);
        WritePrivateProfileStringA("AutoIndicators", "WarnSeconds", "4.5", g_iniPath);
        WritePrivateProfileStringA("AutoIndicators", "ForkDeg", "999", g_iniPath);       // out of range -> clamped
        WritePrivateProfileStringA("AutoIndicators", "SwapSides", "1", g_iniPath);
        WritePrivateProfileStringA("AutoIndicators", "JunctionTurnDeg", "abc", g_iniPath); // garbage -> default
        LoadSettings(true);
        check("ini: WarnSeconds read", (long long)std::lround(kLookaheadSecs * 10), 45);
        check("ini: ForkDeg clamped to 45", (long long)kForkDeg, 45);
        check("ini: SwapSides read", g_swapSides, 1);
        check("ini: garbage keeps default", (long long)kJunctionTurnDeg, 25);
        DeleteFileA(g_iniPath);
    }
    printf("%s\n", fails ? "SOME FAILED" : "ALL PASSED");
    return fails;
}
