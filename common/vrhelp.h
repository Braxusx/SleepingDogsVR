// vrhelp.h - checks and words shared by the launcher and the mod's start-up check (0.9.0 / mod build 149): the mod's own files,
// the 64-bit OpenXR runtime, and step-by-step help written for someone who has never used a VR mod.
#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "xr_runtime_probe.h"

namespace vrhelp {
typedef std::wstring W;
inline bool FileThere(const W& p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }

// ---- the OpenXR runtime. The mod loads it by itself (no OpenXR loader), so another installed one can simply be used instead
// when the active one is missing, damaged or the 32-bit half. Only files are looked at, nothing is loaded.
struct RuntimeState { bool ok = false; xrprobe::Runtime active, use; };
struct NoRedirect {   // the 32-bit launcher must see the real System32 (Windows Mixed Reality's runtime lives there)
    PVOID old = nullptr; BOOL on = FALSE;
    NoRedirect() { BOOL w = FALSE; if (IsWow64Process(GetCurrentProcess(), &w) && w) on = Wow64DisableWow64FsRedirection(&old); }
    ~NoRedirect() { if (on) Wow64RevertWow64FsRedirection(old); }
};
inline RuntimeState CheckRuntime(const W& fromIni) {
    NoRedirect nr; RuntimeState r; wchar_t env[2048]; DWORD n = GetEnvironmentVariableW(L"XR_RUNTIME_JSON", env, 2048);
    r.active = !fromIni.empty() ? xrprobe::Inspect(fromIni) : n > 0 && n < 2048 ? xrprobe::Inspect(env) : xrprobe::Active64();
    auto good = [](const xrprobe::Runtime& x) { return x.bits == xrprobe::Bits64; };
    if (good(r.active) || r.active.bits == xrprobe::BitsUnknown) { r.ok = true; return r; }
    xrprobe::Runtime a = xrprobe::Active64(); if (good(a)) { r.use = a; return r; }
    for (const auto& x : xrprobe::Installed()) if (good(x)) { r.use = x; return r; }
    return r;
}
inline const wchar_t* RuntimeProgram(const W& json) {   // the name of the program behind a runtime, or null
    W l = json; for (auto& c : l) c = (wchar_t)towlower(c);
    return l.find(L"virtualdesktop") != W::npos ? L"Virtual Desktop" : l.find(L"steam") != W::npos ? L"SteamVR" : l.find(L"oculus") != W::npos || l.find(L"meta") != W::npos ? L"Meta Quest Link" : nullptr;
}

// ---- words
inline W RuntimeSteps() {
    return L"1.  On this PC, open the program that connects your headset: Virtual Desktop Streamer, SteamVR or Meta Quest Link.\n\n"
           L"2.  In that program's settings, find \"OpenXR runtime\" and choose that program:\n"
           L"      \x2022  Virtual Desktop Streamer: Options, OpenXR Runtime, VDXR\n"
           L"      \x2022  SteamVR: Settings, OpenXR, Set SteamVR as OpenXR runtime\n"
           L"      \x2022  Meta Quest Link: Settings, General, OpenXR Runtime, Set as active\n\n"
           L"3.  Come back to this message and click \"Check again\".";
}
inline W ReinstallSteps() {
    return L"1.  Click \"Quit\" below.\n\n2.  Open the Sleeping Dogs VR launcher (the program you installed the mod with).\n\n"
           L"3.  Click the big red button. It puts the files back and starts the game. Your settings are kept.\n\n"
           L"If a file is missing again afterwards, your antivirus program may have removed it.";
}
} // namespace vrhelp
