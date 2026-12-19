#include "RadioVolume.cpp"
#include <cstdio>
static int fails = 0;
static void check(const char* n, long long got, long long want) { printf("%s %s (got %lld want %lld)\n", got == want ? "PASS" : "FAIL", n, got, want); if (got != want) fails++; }
static void checks(const char* n, const char* got, const char* want) { bool ok = strcmp(got, want) == 0; printf("%s %s (got %s want %s)\n", ok ? "PASS" : "FAIL", n, got, want); if (!ok) fails++; }
int main() {
    GetTempPathA(MAX_PATH, g_iniPath); strcat_s(g_iniPath, "rv_test.ini"); DeleteFileA(g_iniPath);
    LoadSettings(true);
    check("default file created", GetFileAttributesA(g_iniPath) != INVALID_FILE_ATTRIBUTES, 1);
    check("default hold = DPadLeft (13)", g_padHold.code, 13);
    checks("default up icon", g_padUp.icon, "btn_y");
    checks("default down icon", g_padDown.icon, "btn_b");
    check("default key hold = Q", g_keyHold.code, 'Q');
    check("default key up = VK_UP", g_keyUp.code, VK_UP);
    WritePrivateProfileStringA("RadioVolume", "PadUp", "rb", g_iniPath);
    WritePrivateProfileStringA("RadioVolume", "PadDown", "LB", g_iniPath);
    WritePrivateProfileStringA("RadioVolume", "KeyUp", "pageup", g_iniPath);
    WritePrivateProfileStringA("RadioVolume", "KeyDown", "x", g_iniPath);
    WritePrivateProfileStringA("RadioVolume", "PadHold", "Banana", g_iniPath);   // not a setting any more: ignored
    LoadSettings(true);
    check("PadUp = RB (10)", g_padUp.code, 10); checks("PadUp icon", g_padUp.icon, "btn_rb");
    check("PadDown = LB (9)", g_padDown.code, 9);
    check("KeyUp = PageUp", g_keyUp.code, VK_PRIOR);
    check("KeyDown = X", g_keyDown.code, 'X'); checks("KeyDown name", g_keyDown.name, "X");
    check("PadHold in the file is ignored (fixed DPadLeft)", g_padHold.code, 13);
    DeleteFileA(g_iniPath);
    check("hold is fixed to DPadLeft", g_padHold.code, 13);
    check("hold key is fixed to Q", g_keyHold.code, 'Q');
    DeleteFileA(g_iniPath);
    printf("%s\n", fails ? "SOME FAILED" : "ALL PASSED"); return fails;
}
