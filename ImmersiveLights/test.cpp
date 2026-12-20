#include "ImmersiveLights.cpp"
#include <cstdio>

static int fails = 0;
static void check(const char* name, long long got, long long want) {
    printf("%s %s (got %lld want %lld)\n", got == want ? "PASS" : "FAIL", name, got, want);
    if (got != want) fails++;
}

int main() {
    // brake lights: standing still with the engine running
    check("stopped, engine on", WantsBrakeLights(0.f, true), 1);
    check("creeping (1 km/h), engine on", WantsBrakeLights(0.3f, true), 1);
    check("moving (5 km/h)", WantsBrakeLights(1.4f, true), 0);
    check("stopped, engine off", WantsBrakeLights(0.f, false), 0);

    // the default ini parses back to the defaults
    char tmp[MAX_PATH]; GetTempPathA(MAX_PATH, tmp);
    sprintf_s(g_iniPath, "%sImmersiveLights-test.ini", tmp);
    DeleteFileA(g_iniPath);
    g_enabled = false;
    LoadSettings(true);
    check("enabled by default", g_enabled.load(), 1);
    WritePrivateProfileStringA("ImmersiveLights", "Enabled", "0", g_iniPath);
    LoadSettings(true);
    check("switched off", g_enabled.load(), 0);
    WritePrivateProfileStringA("ImmersiveLights", "Enabled", "junk", g_iniPath);
    LoadSettings(true);
    check("garbage keeps default", g_enabled.load(), 1);
    DeleteFileA(g_iniPath);

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
