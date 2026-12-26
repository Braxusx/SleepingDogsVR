// SDVR build 148 - start-up check: what would keep VR from starting is told to the player before the game loads, with a Fix button.
//
// It runs inside a hook on the game's own settings reader (+0x4ae230: bool Load(Settings*, const char* path), called once, early on
// the main thread, before the window and the graphics device exist). That gives the very path the game will read (Data\ on Steam,
// Save\ on GOG) and a safe place for a dialog - DllMain is not one. After a fix the same start already uses the new file.
// SPatch can also write this file, but the VR mod switches off everything in it that would (SdvrBridge.cpp), so there is no clash.
//
// The OpenXR layer crash known from Far Cry 2 VR (ReShade's 32-bit layer) can't happen here: this mod loads the runtime's dll
// itself (xr.cpp LoadRuntime) and never uses the OpenXR loader, which is what loads layers. The runtime itself is checked instead.
#include <windows.h>
#include <stdio.h>
#include <string>
#include "MinHook.h"
#include "log.h"
#include "../../common/gameconfig.h"
#include "../../common/askbox.h"

static HMODULE s_self; static std::wstring s_dir, s_ini;
static const wchar_t* kTitle = L"Sleeping Dogs VR";
enum { BtnFix = 101, BtnStart = 102, BtnQuit = 103 };

static std::wstring W(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0); std::wstring w((size_t)n, L'\0');
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n); return w;
}
static void Quit() { Log("startup check: player chose Quit"); LogFlush(); ExitProcess(0); }

// ---- the OpenXR runtime: only files are looked at, nothing is loaded. Same order as xr.cpp ReadRuntimeJson.
static std::string RuntimeProblem(std::wstring& json) {
    wchar_t b[1024] = L""; const char* from = "sdvr.ini XrRuntimeJson";
    GetPrivateProfileStringW(L"VR", L"XrRuntimeJson", L"", b, 1024, s_ini.c_str());
    if (!b[0]) { from = "the XR_RUNTIME_JSON variable"; DWORD n = GetEnvironmentVariableW(L"XR_RUNTIME_JSON", b, 1024); if (!n || n >= 1024) b[0] = 0; }
    if (!b[0]) { from = "Windows' active OpenXR runtime"; DWORD sz = sizeof b; if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\OpenXR\\1", L"ActiveRuntime", RRF_RT_REG_SZ, nullptr, b, &sz) != ERROR_SUCCESS) b[0] = 0; }
    json = b;
    if (json.empty()) return "No OpenXR runtime is set on this PC.";
    std::string tail = "\n\nIt comes from " + std::string(from) + ":\n" + gamecfg::Utf8(json), x;
    if (!gamecfg::FileThere(json)) return "The OpenXR runtime that is set no longer exists." + tail;
    if (DWORD e = gamecfg::ReadText(json, x)) return "The OpenXR runtime's file can't be read (" + gamecfg::ErrorText(e) + ")." + tail;
    size_t p = x.find("\"library_path\""); if (p != std::string::npos) p = x.find(':', p); if (p != std::string::npos) p = x.find('"', p);
    if (p == std::string::npos) return "The OpenXR runtime's file is damaged." + tail;
    std::string lib; for (++p; p < x.size() && x[p] != '"'; ++p) { if (x[p] == '\\' && p + 1 < x.size()) ++p; lib += x[p] == '/' ? '\\' : x[p]; }
    std::wstring dll = W(lib); bool abs = dll.size() > 2 && (dll[1] == L':' || (dll[0] == L'\\' && dll[1] == L'\\'));
    if (!abs) { size_t s = json.find_last_of(L"\\/"); dll = (s == std::wstring::npos ? std::wstring() : json.substr(0, s + 1)) + dll; }
    HANDLE h = CreateFileW(dll.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError(); if (e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND) return "";   // there, but not ours to read: xr.cpp decides
        return "Part of the OpenXR runtime is missing:\n" + gamecfg::Utf8(dll) + tail;
    }
    BYTE d[4096]; DWORD rd = 0; BOOL ok = ReadFile(h, d, sizeof d, &rd, nullptr); CloseHandle(h);
    if (ok && rd > 0x40 && d[0] == 'M' && d[1] == 'Z') { DWORD pe; memcpy(&pe, d + 0x3c, 4); WORD m = 0; if (pe + 6 <= rd) memcpy(&m, d + pe + 4, 2); if (m == IMAGE_FILE_MACHINE_I386) return "The OpenXR runtime that is set is the 32-bit one; this game needs the 64-bit one." + tail; }
    return "";
}
static void CheckRuntime() {
    std::wstring json; std::string bad = RuntimeProblem(json);
    std::string one = bad.substr(0, bad.find('\n'));
    Log("startup check: OpenXR runtime %s: %s", json.empty() ? "(none)" : gamecfg::Utf8(json).c_str(), bad.empty() ? "ok" : one.c_str());
    if (bad.empty()) return;
    LogFlush();
    int a = askbox::Ask(nullptr, s_self, kTitle, L"No working OpenXR runtime was found, so VR can't start",
        W(bad) + L"\n\nOpen the program you use for PC VR (Virtual Desktop, SteamVR or Meta Quest Link), make it the active OpenXR runtime in its settings, then start the game again.",
        { { BtnStart, L"Start anyway" }, { BtnQuit, L"Quit" } }, BtnQuit, BtnQuit);
    if (a == BtnQuit) Quit();
    Log("startup check: player chose Start anyway");
}

// ---- the game's display settings. Returns true when the file is right (possibly after a fix).
static bool CheckSettings(const std::wstring& path) {
    bool dlss = GetPrivateProfileIntW(L"VR", L"Dlss", 0, s_ini.c_str()) != 0;
    gamecfg::Result r = gamecfg::Check(path, dlss);
    Log("startup check: settings file %s: %s", gamecfg::Utf8(path).c_str(), r.summary.c_str());
    if (r.issues.empty()) return true;
    if (!r.Required() && GetPrivateProfileIntW(L"VR", L"SkipSettingsAdvice", 0, s_ini.c_str())) { Log("startup check: only recommendations, not shown (SkipSettingsAdvice=1)"); return false; }
    LogFlush();
    std::wstring failed;
    for (;;) {
        std::wstring t;
        if (r.Required()) for (const auto& i : r.issues) if (i.required) t += L"\x2022  " + W(i.text) + L"\n";
        std::wstring adv; for (const auto& i : r.issues) if (!i.required) adv += L"\x2022  " + W(i.text) + L"\n";
        if (!adv.empty()) t += (t.empty() ? L"" : L"\nAlso recommended:\n") + adv;
        if (r.state == gamecfg::FileMissing) t += L"\nThat is normal when the game has never been started before. Fix creates them with the right values for VR.\n";
        else t += L"\nFix changes only these settings and keeps a backup of the file.\n";
        if (!failed.empty()) t += L"\nThe fix didn't work:\n" + failed + L"\n";
        bool skip = false;
        int a = askbox::Ask(nullptr, s_self, kTitle, r.Required() ? L"VR can't start with the game's current settings" : L"Some of the game's settings aren't ideal for VR", t,
            { { BtnFix, failed.empty() ? L"Fix and start" : L"Try again" }, { BtnStart, r.Required() ? L"Start without VR" : L"Start without fixing" }, { BtnQuit, L"Quit" } },
            BtnFix, BtnQuit, r.Required() ? nullptr : L"Don't ask again about these", &skip);
        if (a == BtnQuit) Quit();
        if (skip) { BOOL ok = WritePrivateProfileStringW(L"VR", L"SkipSettingsAdvice", L"1", s_ini.c_str()); Log("startup check: SkipSettingsAdvice=1 %s", ok ? "saved" : "could not be saved"); }
        if (a == BtnStart) { Log("startup check: player chose to start without fixing"); return false; }
        std::string err, did;
        if (gamecfg::Fix(path, dlss, err, did)) { Log("startup check: player chose Fix and start; file %s and verified", did.c_str()); return true; }
        Log("startup check: fix failed: %s", err.c_str()); LogFlush();
        failed = W(err); r = gamecfg::Check(path, dlss);
        if (r.issues.empty()) return true;
    }
}

// ---- the hook
typedef bool (*Load_t)(uint8_t* settings, const char* path); static Load_t oLoad;
static bool hkLoad(uint8_t* st, const char* path) {
    static bool done = false; bool good = false;
    if (!done && path) {
        done = true;
        // the game's path is relative: the current folder, which for this game is its own folder
        std::wstring rel = W(path), full = s_dir + L"\\" + rel; wchar_t cwd[MAX_PATH] = L""; GetCurrentDirectoryW(MAX_PATH, cwd);
        if (rel.size() > 1 && rel[1] == L':') full = rel;
        else if (cwd[0] && _wcsicmp(cwd, s_dir.c_str())) { Log("startup check: the game runs in another folder (%s)", gamecfg::Utf8(cwd).c_str()); std::wstring c = std::wstring(cwd) + L"\\" + rel; if (gamecfg::FileThere(c)) full = c; }
        good = CheckSettings(full);
        CheckRuntime();
        LogFlush();
    }
    bool ok = oLoad(st, path);
    if (good && !ok) {
        // The file is right on disk but the game's reader didn't take it (e.g. its list of files was made before the file was).
        // The reader's own targets: +0/+4 window size, +0x20 fullscreen, +0x21 Stereo3D, +0x22 V-Sync (bytes).
        *(int*)st = 1920; *(int*)(st + 4) = 1080; st[0x20] = 0; st[0x21] = 1; st[0x22] = 0; ok = true;
        Log("startup check: the game didn't read the new file in this start; its settings were given directly");
    }
    Log("startup check: the game starts with Stereo3D %d, fullscreen %d, V-Sync %d, window %d x %d%s", st[0x21], st[0x20], st[0x22], *(int*)st, *(int*)(st + 4), ok ? "" : " (its defaults, no settings file)");
    LogFlush();
    return ok;
}
void StartupCheckInstall(uintptr_t base, HMODULE self, const wchar_t* dir, const wchar_t* ini) {
    s_self = self; s_dir = dir; s_ini = ini;
    static const uint8_t want[] = { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xFA, 0x48, 0x8B, 0xD9 };
    void* t = (void*)(base + 0x4ae230);
    if (memcmp(t, want, sizeof want)) { Log("startup check: the game's settings reader isn't as expected - check off"); return; }
    MH_STATUS a = MH_CreateHook(t, (void*)hkLoad, (void**)&oLoad); if (a == MH_OK) a = MH_EnableHook(t);
    Log("startup check: %s", a == MH_OK ? "armed" : MH_StatusToString(a));
}
