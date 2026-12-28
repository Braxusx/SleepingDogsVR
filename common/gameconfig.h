// gameconfig.h - the game's own DisplaySettings.xml: what the VR mod needs in it, checking and fixing it (0.8.9 / mod build 148).
// One copy for the launcher and the mod, so the two can never disagree. Win32 + std::string only.
//
// What the game does with the file (static reading of sdhdship.exe, SHA-256 2A33EC78...C0527DA): its reader (+0x4ae230) insists
// on <DisplaySettings> with <Version>1</Version>; every other tag is optional and keeps the game's default when missing. Without
// the file the defaults are Stereo3D 0, Fullscreen 1, VSync 1 - and with Stereo3D 0 the VR mod can't start.
#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <string.h>

namespace gamecfg {

enum FileState { FileOk, FileMissing, FileDamaged, FileUnreadable };
struct Issue { bool required; std::string text; };      // required: VR can't start without it
struct Result {
    FileState state = FileMissing;
    std::vector<Issue> issues;
    std::string summary;                                 // for the logs: "Stereo3D 0 (needs 1), VSync 1 (needs 0)"
    bool Required() const { for (const auto& i : issues) if (i.required) return true; return false; }
};
struct Want { const char* tag; const char* want; bool required; const char* text; };
inline const Want* Wants(int& n) {
    static const Want w[] = {
        { "Stereo3D", "1", true, "3D is switched off in the game. VR can't work without it." },
        { "Fullscreen", "0", false, "The game is set to fullscreen. VR needs it in a window." },
        { "VSync", "0", false, "V-Sync is on. VR runs best with it off." },
        { "FPSLimiter", "0", false, "The frame rate limiter is on. That makes VR stutter." },
        { "ResolutionWidth", "1920", false, "The game's window isn't 1920 x 1080, the size that is best for VR." },
        { "ResolutionHeight", "1080", false, "The game's window isn't 1920 x 1080, the size that is best for VR." },
    };
    n = (int)(sizeof w / sizeof w[0]); return w;
}
// what is written when the game has no file yet (it adds its other settings itself the next time it saves them)
inline const char* Template() {
    return "<?xml version=\"1.0\"?>\n\n<DisplaySettings>\n\t<Version>1</Version>\n\t<ResolutionWidth>1920</ResolutionWidth>\n"
           "\t<ResolutionHeight>1080</ResolutionHeight>\n\t<Fullscreen>0</Fullscreen>\n\t<Stereo3D>1</Stereo3D>\n\t<VSync>0</VSync>\n"
           "\t<AAQuality>0</AAQuality>\n\t<FPSLimiter>0</FPSLimiter>\n</DisplaySettings>\n";
}

// ---- small helpers
inline bool FileThere(const std::wstring& p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
inline DWORD ReadText(const std::wstring& p, std::string& out) {   // 0 or a Windows error
    out.clear();
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    LARGE_INTEGER sz; sz.QuadPart = 0; DWORD e = GetFileSizeEx(h, &sz) ? 0 : GetLastError();
    if (!e && sz.QuadPart > (1 << 20)) e = ERROR_FILE_TOO_LARGE;
    if (!e && sz.QuadPart > 0) {
        out.resize((size_t)sz.QuadPart); DWORD rd = 0;
        if (!ReadFile(h, &out[0], (DWORD)sz.QuadPart, &rd, nullptr)) { e = GetLastError(); out.clear(); } else out.resize(rd);
    }
    CloseHandle(h); return e;
}
inline DWORD WriteText(const std::wstring& p, const std::string& s) {   // to a temporary file, then swapped in; 0 or a Windows error
    std::wstring tmp = p + L".sdvr-tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    DWORD w = 0, e = 0;
    if (!WriteFile(h, s.data(), (DWORD)s.size(), &w, nullptr)) e = GetLastError(); else if (w != s.size()) e = ERROR_WRITE_FAULT;
    FlushFileBuffers(h); CloseHandle(h);
    // a read-only file is the player's (or a tool's) choice: it is reported, never overwritten
    DWORD a = GetFileAttributesW(p.c_str());
    if (!e && a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY)) e = ERROR_FILE_READ_ONLY;
    if (!e && !MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) e = GetLastError();
    if (e) DeleteFileW(tmp.c_str());
    return e;
}
inline std::string Utf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0'); if (n) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr); return s;
}
inline std::string ErrorText(DWORD e) {
    if (e == ERROR_FILE_READ_ONLY) return "The file is write-protected (read-only)";
    wchar_t* m = nullptr; FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, e, 0, (LPWSTR)&m, 0, nullptr);
    std::string s = m ? Utf8(m) : std::string(); if (m) LocalFree(m);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == '.' || s.back() == ' ')) s.pop_back();
    return s.empty() ? "Windows error " + std::to_string(e) : s;
}
inline bool XmlGet(const std::string& x, const char* tag, std::string& v) {
    std::string o = std::string("<") + tag + ">", c = std::string("</") + tag + ">";
    size_t a = x.find(o); if (a == std::string::npos) return false;
    size_t b = x.find(c, a); if (b == std::string::npos) return false;
    v = x.substr(a + o.size(), b - a - o.size());
    while (!v.empty() && strchr(" \t\r\n", v.back())) v.pop_back();
    while (!v.empty() && strchr(" \t\r\n", v.front())) v.erase(0, 1);
    return true;
}
inline void XmlSet(std::string& x, const char* tag, const char* v) {
    std::string o = std::string("<") + tag + ">", c = std::string("</") + tag + ">";
    size_t a = x.find(o), b = a == std::string::npos ? a : x.find(c, a);
    if (b != std::string::npos) { x.replace(a + o.size(), b - a - o.size(), v); return; }
    size_t e = x.rfind("</DisplaySettings>"); if (e == std::string::npos) return;
    x.insert(e, "\t" + o + v + c + (x.find("\r\n") != std::string::npos ? "\r\n" : "\n"));
}
inline bool WellFormed(const std::string& x) {   // enough of it for the game to accept it
    std::string v; size_t a = x.find("<DisplaySettings>"), b = x.rfind("</DisplaySettings>");
    return a != std::string::npos && b != std::string::npos && a < b && XmlGet(x, "Version", v) && v == "1";
}

// ---- check
inline Result CheckText(const std::string& x, bool dlssOn) {
    Result r;
    if (!WellFormed(x)) { r.state = FileDamaged; r.issues.push_back({ true, "The game's display settings file is damaged." }); r.summary = "damaged"; return r; }
    r.state = FileOk;
    int n; const Want* w = Wants(n); std::string v;
    auto note = [&](const char* tag, const std::string& have, const char* want) { r.summary += (r.summary.empty() ? "" : ", ") + std::string(tag) + " " + have + " (needs " + want + ")"; };
    for (int i = 0; i < n; ++i) {
        bool there = XmlGet(x, w[i].tag, v);
        if (there && v == w[i].want) continue;
        note(w[i].tag, there ? v : std::string("not set"), w[i].want);
        if (r.issues.empty() || r.issues.back().text != w[i].text) r.issues.push_back({ w[i].required, w[i].text });
    }
    if (dlssOn && XmlGet(x, "AAQuality", v) && v != "0") { note("AAQuality", v, "0"); r.issues.push_back({ false, "The game's own anti-aliasing is on. DLSS needs it off." }); }
    if (r.summary.empty()) r.summary = "ok";
    return r;
}
inline Result Check(const std::wstring& path, bool dlssOn) {
    std::string x; Result r;
    if (!FileThere(path)) { r.state = FileMissing; r.issues.push_back({ true, "The game has never been started on this PC, so it has no display settings yet. That is normal." }); r.summary = "missing"; return r; }
    if (DWORD e = ReadText(path, x)) { r.state = FileUnreadable; r.issues.push_back({ true, "The game's display settings can't be read: " + ErrorText(e) }); r.summary = "can't be read (" + ErrorText(e) + ")"; return r; }
    return CheckText(x, dlssOn);
}

// ---- fix: changes only the listed values (one backup of the player's own file is kept); makes the file when there is none.
// True only after the file has been read back and is right.
inline bool Fix(const std::wstring& path, bool dlssOn, std::string& err, std::string& did) {
    std::string x; bool fresh = false; did.clear();
    std::wstring stem = path.size() > 4 ? path.substr(0, path.size() - 4) : path;
    if (!FileThere(path)) {
        fresh = true;
        size_t s = path.find_last_of(L"\\/"); if (s != std::wstring::npos) CreateDirectoryW(path.substr(0, s).c_str(), nullptr);
        did = "created";
    } else {
        if (DWORD e = ReadText(path, x)) { err = "Couldn't read " + Utf8(path) + ": " + ErrorText(e); return false; }
        bool bad = !WellFormed(x);
        std::wstring keep = stem + (bad ? L"_damaged.xml" : L"_before_vr_mod.xml");
        if ((bad || !FileThere(keep)) && !CopyFileW(path.c_str(), keep.c_str(), FALSE)) { err = "Couldn't back up " + Utf8(path) + ": " + ErrorText(GetLastError()); return false; }
        fresh = bad; did = bad ? "replaced by a new one (the damaged one is kept as DisplaySettings_damaged.xml)" : "changed";
    }
    if (fresh) x = Template();
    int n; const Want* w = Wants(n);
    for (int i = 0; i < n; ++i) XmlSet(x, w[i].tag, w[i].want);
    if (dlssOn) XmlSet(x, "AAQuality", "0");
    if (DWORD e = WriteText(path, x)) { err = "Couldn't write " + Utf8(path) + ": " + ErrorText(e); return false; }
    Result r = Check(path, dlssOn);
    if (!r.issues.empty()) { err = "The settings didn't stay changed in " + Utf8(path) + " (" + r.summary + "). Another program may be changing the file back."; return false; }
    return true;
}

} // namespace gamecfg
