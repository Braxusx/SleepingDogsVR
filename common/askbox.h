// askbox.h - a Windows question box with named buttons (TaskDialog from common controls 6), used by the mod before the game
// opens and by the launcher. Falls back to a plain message box where TaskDialog isn't available.
#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>

namespace askbox {
struct Button { int id; std::wstring text; };
inline HRESULT CALLBACK Front(HWND h, UINT msg, WPARAM, LPARAM, LONG_PTR topmost) {
    if (msg == TDN_CREATED && topmost) { SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); SetForegroundWindow(h); }
    return S_OK;
}
// Returns the id of the chosen button; closing the box gives cancelId. manifestModule: a module with a common controls 6
// manifest as resource 24/2 (for a dll inside a program that has none), or null when the program has one itself.
inline int Ask(HWND owner, HMODULE manifestModule, const wchar_t* title, const std::wstring& headline, const std::wstring& text,
               const std::vector<Button>& buttons, int defaultId, int cancelId, const wchar_t* checkText = nullptr, bool* checked = nullptr) {
    ULONG_PTR cookie = 0; HANDLE ctx = INVALID_HANDLE_VALUE;
    if (manifestModule) {
        wchar_t p[MAX_PATH]; GetModuleFileNameW(manifestModule, p, MAX_PATH);
        ACTCTXW a = { sizeof a }; a.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_HMODULE_VALID; a.lpSource = p; a.hModule = manifestModule; a.lpResourceName = MAKEINTRESOURCEW(2);
        ctx = CreateActCtxW(&a); if (ctx != INVALID_HANDLE_VALUE) ActivateActCtx(ctx, &cookie);
    }
    typedef HRESULT(WINAPI * TDI)(const TASKDIALOGCONFIG*, int*, int*, BOOL*);
    HMODULE cc = LoadLibraryW(L"comctl32.dll"); TDI td = cc ? (TDI)(void*)GetProcAddress(cc, "TaskDialogIndirect") : nullptr;
    int got = 0; bool shown = false;
    if (td) {
        std::vector<TASKDIALOG_BUTTON> b; for (const auto& x : buttons) b.push_back({ x.id, x.text.c_str() });
        TASKDIALOGCONFIG c = {}; c.cbSize = sizeof c; c.hwndParent = owner; c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
        c.pszWindowTitle = title; c.pszMainIcon = TD_WARNING_ICON; c.pszMainInstruction = headline.c_str(); c.pszContent = text.c_str();
        c.cButtons = (UINT)b.size(); c.pButtons = b.data(); c.nDefaultButton = defaultId; c.pfCallback = Front; c.lpCallbackData = owner == nullptr;
        if (checkText) c.pszVerificationText = checkText;
        BOOL v = FALSE; shown = SUCCEEDED(td(&c, &got, nullptr, &v)) && got != 0; if (checked) *checked = shown && v;
    }
    if (cookie) DeactivateActCtx(0, cookie);
    if (ctx != INVALID_HANDLE_VALUE) ReleaseActCtx(ctx);
    if (!shown) {   // Yes / No / Cancel stand for the buttons in order
        static const wchar_t* k[] = { L"Yes", L"No", L"Cancel" }; static const int ids[] = { IDYES, IDNO, IDCANCEL };
        std::wstring t = headline + L"\n\n" + text + L"\n\n"; for (size_t i = 0; i < buttons.size() && i < 3; ++i) t += std::wstring(k[i]) + L" = " + buttons[i].text + L"\n";
        int m = MessageBoxW(owner, t.c_str(), title, (buttons.size() > 2 ? MB_YESNOCANCEL : MB_YESNO) | MB_ICONWARNING | (owner ? 0 : MB_TOPMOST | MB_SETFOREGROUND));
        got = cancelId; for (size_t i = 0; i < buttons.size() && i < 3; ++i) if (ids[i] == m) got = buttons[i].id;
    }
    for (const auto& x : buttons) if (x.id == got) return got;
    return cancelId;
}
} // namespace askbox
