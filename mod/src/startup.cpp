// SDVR build 148 / 149 - start-up check: what would keep VR from starting is told to the player before the game loads, with a Fix button.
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
#include "../../common/vrhelp.h"

static HMODULE s_self; static std::wstring s_dir, s_ini;
static const wchar_t* kTitle = L"Sleeping Dogs VR";
enum { BtnFix = 101, BtnStart = 102, BtnQuit = 103 };

static std::wstring W(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0); std::wstring w((size_t)n, L'\0');
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n); return w;
}
static bool s_noVr; static volatile LONG s_started, s_boxShown;   // 149
static void Quit() { Log("startup check: player chose Quit"); LogFlush(); ExitProcess(0); }
void XrUseRuntime(const wchar_t* json);   // xr.cpp

static bool On(const wchar_t* key, int def) { return GetPrivateProfileIntW(L"VR", key, def, s_ini.c_str()) != 0; }
static std::wstring Ini(const wchar_t* key) { wchar_t b[1024]; GetPrivateProfileStringW(L"VR", key, L"", b, 1024, s_ini.c_str()); return b; }

// ---- 149: the mod's own files (an antivirus program or a copy by hand can lose them)
static void CheckFiles() {
    std::wstring list; const bool dlss = On(L"Dlss", 0) && !vrhelp::FileThere(s_dir + L"\\nvngx_dlss.dll"), sp = !vrhelp::FileThere(s_dir + L"\\sdvr_spatch.dll");
    if (dlss) list += L"\x2022  nvngx_dlss.dll (DLSS won't work, so the picture will be less smooth)\n";
    if (sp) list += L"\x2022  sdvr_spatch.dll (the built-in game fixes won't work)\n";
    Log("startup check: mod files %s%s%s", list.empty() ? "ok" : "missing:", dlss ? " nvngx_dlss.dll" : "", sp ? " sdvr_spatch.dll" : "");
    if (list.empty() || On(L"SkipFileAdvice", 0)) return;
    LogFlush(); bool skip = false; askbox::Extra x; x.checkText = L"Don't show this again"; x.checked = &skip;
    int a = askbox::Ask(nullptr, s_self, kTitle, L"Some of the VR mod's files are missing", list + L"\nThe game can still start in VR.\n\nHow to put this right:\n\n" + vrhelp::ReinstallSteps(),
        { { BtnQuit, L"Quit" }, { BtnStart, L"Start anyway" } }, BtnQuit, BtnQuit, x);
    if (a == BtnQuit) Quit();
    Log("startup check: player chose Start anyway"); if (skip) WritePrivateProfileStringW(L"VR", L"SkipFileAdvice", L"1", s_ini.c_str());
}

// ---- the OpenXR runtime: only files are looked at, nothing is loaded
static void CheckRuntime() {
    for (;;) {
        vrhelp::RuntimeState r = vrhelp::CheckRuntime(Ini(L"XrRuntimeJson"));
        Log("startup check: OpenXR runtime %s (%s)", r.active.json.empty() ? "(none set)" : xrprobe::N(r.active.json).c_str(), xrprobe::BitsText(r.active.bits));
        if (r.ok) return;
        if (!r.use.json.empty()) { XrUseRuntime(r.use.json.c_str()); Log("startup check: that one can't be used; using %s for this game instead", xrprobe::N(r.use.json).c_str()); return; }
        LogFlush();
        int a = askbox::Ask(nullptr, s_self, kTitle, L"This PC isn't ready for VR yet",
            L"The game couldn't find the program that connects your headset to this PC. (It looks for an \"OpenXR runtime\".)\n\nWhat to do:\n\n" + vrhelp::RuntimeSteps(),
            { { BtnFix, L"Check again" }, { BtnStart, L"Start without VR" }, { BtnQuit, L"Quit" } }, BtnFix, BtnQuit);
        if (a == BtnQuit) Quit();
        if (a == BtnStart) { s_noVr = true; Log("startup check: player chose to start without VR"); return; }
    }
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
        std::wstring t = L"What was found:\n";
        for (const auto& i : r.issues) t += L"\x2022  " + W(i.text) + L"\n";
        if (failed.empty()) t += std::wstring(L"\nWhat to do:\n\n1.  Click \"Fix and start the game\". ") +
            (r.state == gamecfg::FileMissing ? L"The settings are made for you, with the right values for VR." : L"The settings are changed for you, and your old ones are kept as a backup.") +
            L"\n\n2.  The game then starts by itself. You don't have to press Play again.\n\n3.  Put your headset on.";
        else t += L"\nThe fix didn't work:\n" + failed;
        bool skip = false; askbox::Extra x; if (!r.Required()) { x.checkText = L"Don't ask me about these settings again"; x.checked = &skip; }
        int a = askbox::Ask(nullptr, s_self, kTitle, L"Sleeping Dogs needs a small change for VR", t,
            { { BtnFix, failed.empty() ? L"Fix and start the game" : L"Try again" }, { BtnStart, r.Required() ? L"Start without VR" : L"Start without fixing" }, { BtnQuit, L"Quit" } }, BtnFix, BtnQuit, x);
        if (a == BtnQuit) Quit();
        if (skip) { BOOL ok = WritePrivateProfileStringW(L"VR", L"SkipSettingsAdvice", L"1", s_ini.c_str()); Log("startup check: SkipSettingsAdvice=1 %s", ok ? "saved" : "could not be saved"); }
        if (a == BtnStart) { s_noVr |= r.Required(); Log("startup check: player chose to start without fixing"); return false; }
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
        CheckFiles(); good = CheckSettings(full);
        if (!s_noVr) CheckRuntime();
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

// ---- 149: the headset isn't there (yet). A box on its own thread, so the game keeps running and trying; it closes itself once VR starts.
static bool Started() { return s_started != 0; }
static DWORD WINAPI WaitBox(void* failed) {
    askbox::Extra x; x.closeWhen = failed ? nullptr : Started; x.info = !failed;
    vrhelp::RuntimeState r = vrhelp::CheckRuntime(Ini(L"XrRuntimeJson")); const wchar_t* prog = vrhelp::RuntimeProgram(r.ok ? r.active.json : r.use.json);
    std::wstring p = prog ? prog : L""; int a;
    if (failed) a = askbox::Ask(nullptr, s_self, kTitle, L"VR couldn't start",
        L"What to do:\n\n1.  Click \"Quit the game\".\n\n2.  Restart the program that connects your headset" + (prog ? L" (" + p + L")" : p) + L" and connect the headset to this PC.\n\n"
        L"3.  When you can see your PC in the headset, start the game again.\n\nIf this message comes back, open the Sleeping Dogs VR launcher, go to About and click \"Collect logs\". Send that file with your report.",
        { { BtnQuit, L"Quit the game" }, { BtnStart, L"Play without VR" } }, BtnQuit, BtnStart, x);
    else a = askbox::Ask(nullptr, s_self, kTitle, L"Waiting for your headset",
        L"The game is running, but it can't find your headset yet.\n\nWhat to do:\n\n1.  Turn your headset on and put it on.\n\n2.  " +
        (prog ? L"In the headset, open " + p + L" and connect to this PC." : std::wstring(L"Connect it to this PC with Virtual Desktop, SteamVR or Meta Quest Link.")) +
        L" Wait until you can see your PC in the headset.\n\nThat's all. The game goes into VR by itself within a few seconds, and this message closes. You don't have to start the game again.",
        { { BtnStart, L"Hide this message" }, { BtnQuit, L"Quit the game" } }, BtnStart, BtnStart, x);
    Log("startup check: %s", a == 0 ? "headset found, message closed" : a == BtnQuit ? "player chose to quit" : "message hidden by the player"); LogFlush();
    if (a == BtnQuit) TerminateProcess(GetCurrentProcess(), 0);
    return 0;
}
static void Show(bool failed) {
    if (s_started || s_noVr || InterlockedExchange(&s_boxShown, 1)) return;
    HANDLE t = CreateThread(nullptr, 0, WaitBox, failed ? (void*)1 : nullptr, 0, nullptr); if (t) CloseHandle(t);
}
void VrWaiting() {   // render thread, every few seconds
    static ULONGLONG first; ULONGLONG now = GetTickCount64(); if (!first) first = now;
    if (now - first >= 4500 && !s_boxShown && !s_started) { Log("startup check: no headset for %llu ms, telling the player", now - first); Show(false); }
}
void VrFailed(const char* what) { Log("startup check: VR given up for this start: %s", what); Show(true); }
void VrStarted() { InterlockedExchange(&s_started, 1); }
