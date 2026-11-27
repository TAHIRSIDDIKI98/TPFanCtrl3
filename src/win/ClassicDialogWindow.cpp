#include "ClassicDialogWindow.hpp"
#include "../../res/resource.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace tpfan {

ClassicDialogWindow::~ClassicDialogWindow() {
#ifdef _WIN32
    if (hwnd_) DestroyWindow(hwnd_);
    if (uiFont_) DeleteObject(uiFont_);
    if (monoFont_) DeleteObject(monoFont_);
#endif
}

#ifdef _WIN32

namespace {

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring out(static_cast<size_t>(std::max(0, len - 1)), L'\0');
    if (len > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), len);
    return out;
}

} // namespace

bool ClassicDialogWindow::Create(HINSTANCE hInstance, WindowCallbacks callbacks, bool stayOnTop, bool slim) {
    hInstance_ = hInstance;
    callbacks_ = std::move(callbacks);
    slim_ = slim;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProcStatic;
    wc.hInstance = hInstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.hIcon = LoadIconW(hInstance_, MAKEINTRESOURCEW(IDI_APP_MAIN));
    wc.lpszClassName = L"TPFanCtrl3ClassicWnd";
    RegisterClassExW(&wc);

    const int baseW = slim_ ? 260 : 880;
    const int baseH = slim_ ? 460 : 320;
    const DWORD exStyle = stayOnTop ? WS_EX_TOPMOST : 0;

    hwnd_ = CreateWindowExW(
        exStyle,
        wc.lpszClassName,
        L"TPFanControl V3.0.0 Classic",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, baseW, baseH,
        nullptr, nullptr, hInstance_, this);

    if (!hwnd_) return false;

    const int dpi = static_cast<int>(std::max<UINT>(96, GetDpiForWindow(hwnd_)));
    if (dpi != 96) {
        SetWindowPos(hwnd_, nullptr, 0, 0, MulDiv(baseW, dpi, 96), MulDiv(baseH, dpi, 96),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    const int fontH = -MulDiv(12, dpi, 96);
    uiFont_ = CreateFontW(fontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    monoFont_ = CreateFontW(fontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

    BuildControls();
    return true;
}

void ClassicDialogWindow::BuildControls() {
    const int dpi = static_cast<int>(std::max<UINT>(96, GetDpiForWindow(hwnd_)));
    auto sc = [dpi](int v) { return MulDiv(v, dpi, 96); };
    auto addCtrl = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id, bool mono = false) {
        HWND hCtrl = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                                     sc(x), sc(y), sc(w), sc(h), hwnd_,
                                     reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInstance_, nullptr);
        SendMessageW(hCtrl, WM_SETFONT, reinterpret_cast<WPARAM>(mono ? monoFont_ : uiFont_), TRUE);
        return hCtrl;
    };

    if (slim_) {
        addCtrl(L"BUTTON", L"Temps", BS_GROUPBOX, 8, 8, 228, 175, -1);
        addCtrl(L"EDIT", L"", ES_MULTILINE | ES_READONLY | WS_BORDER | WS_VSCROLL, 16, 26, 212, 128, IDC_CLASSIC_TEMPS, true);
        addCtrl(L"BUTTON", L"all", BS_AUTORADIOBUTTON | WS_GROUP, 24, 158, 50, 18, IDC_CLASSIC_SHOW_ALL);
        addCtrl(L"BUTTON", L"active", BS_AUTORADIOBUTTON, 90, 158, 70, 18, IDC_CLASSIC_SHOW_ACT);

        addCtrl(L"BUTTON", L"Fan Control", BS_GROUPBOX, 8, 188, 228, 225, -1);
        addCtrl(L"EDIT", L"", ES_READONLY | WS_BORDER, 16, 208, 212, 22, IDC_CLASSIC_STATE);
        addCtrl(L"EDIT", L"", ES_READONLY | WS_BORDER, 16, 234, 96, 22, IDC_CLASSIC_SWITCH);
        addCtrl(L"EDIT", L"", ES_READONLY | WS_BORDER, 120, 234, 108, 22, IDC_CLASSIC_SPEED);

        addCtrl(L"BUTTON", L"BIOS", BS_AUTORADIOBUTTON | WS_GROUP, 18, 264, 90, 18, IDC_CLASSIC_MODE_BIOS);
        addCtrl(L"BUTTON", L"Smart", BS_AUTORADIOBUTTON, 18, 286, 90, 18, IDC_CLASSIC_MODE_SMART);
        addCtrl(L"BUTTON", L"Manual", BS_AUTORADIOBUTTON, 18, 308, 70, 18, IDC_CLASSIC_MODE_MAN);
        addCtrl(L"EDIT", L"0", ES_NUMBER | WS_BORDER, 96, 306, 48, 22, IDC_CLASSIC_MAN_EDIT);
        addCtrl(L"STATIC", L"(0-7,64,128)", 0, 148, 309, 74, 18, -1);

        addCtrl(L"BUTTON", L"Modern Console", BS_PUSHBUTTON, 16, 342, 104, 26, IDC_CLASSIC_TO_MODERN);
        addCtrl(L"BUTTON", L"Export INI", BS_PUSHBUTTON, 124, 342, 104, 26, IDC_CLASSIC_EXPORT_INI);
        return;
    }

    // Standard Classic Layout matching fancontrol.rc Dialog 9000 / TPFC2.png
    addCtrl(L"BUTTON", L"Temperatures", BS_GROUPBOX, 10, 8, 175, 198, -1);
    addCtrl(L"EDIT", L"", ES_MULTILINE | ES_READONLY | WS_BORDER | WS_VSCROLL, 18, 26, 159, 152, IDC_CLASSIC_TEMPS, true);
    addCtrl(L"BUTTON", L"all", BS_AUTORADIOBUTTON | WS_GROUP, 26, 182, 48, 18, IDC_CLASSIC_SHOW_ALL);
    addCtrl(L"BUTTON", L"active", BS_AUTORADIOBUTTON, 84, 182, 68, 18, IDC_CLASSIC_SHOW_ACT);

    addCtrl(L"BUTTON", L"TPFanControl", BS_GROUPBOX, 194, 8, 264, 198, -1);
    addCtrl(L"STATIC", L"State", 0, 204, 32, 42, 18, -1);
    addCtrl(L"EDIT", L"", ES_READONLY | WS_BORDER, 250, 29, 198, 22, IDC_CLASSIC_STATE);

    addCtrl(L"STATIC", L"Switch", 0, 204, 60, 42, 18, -1);
    addCtrl(L"EDIT", L"", ES_READONLY | WS_BORDER, 250, 57, 56, 22, IDC_CLASSIC_SWITCH);
    addCtrl(L"STATIC", L"Speed", 0, 314, 60, 40, 18, -1);
    addCtrl(L"EDIT", L"", ES_READONLY | WS_BORDER, 356, 57, 92, 22, IDC_CLASSIC_SPEED);

    addCtrl(L"STATIC", L"Mode", 0, 204, 90, 42, 18, -1);
    addCtrl(L"BUTTON", L"BIOS (embedded controller)", BS_AUTORADIOBUTTON | WS_GROUP, 250, 89, 195, 18, IDC_CLASSIC_MODE_BIOS);
    addCtrl(L"BUTTON", L"Smart (TPFanControl.ini)", BS_AUTORADIOBUTTON, 250, 111, 195, 18, IDC_CLASSIC_MODE_SMART);
    addCtrl(L"BUTTON", L"Manual", BS_AUTORADIOBUTTON, 250, 134, 68, 18, IDC_CLASSIC_MODE_MAN);
    addCtrl(L"EDIT", L"0", ES_NUMBER | WS_BORDER, 322, 132, 46, 22, IDC_CLASSIC_MAN_EDIT);
    addCtrl(L"STATIC", L"(0-7,64,128)", 0, 372, 135, 76, 18, -1);

    addCtrl(L"BUTTON", L"Modern Dark Console", BS_PUSHBUTTON, 204, 168, 134, 26, IDC_CLASSIC_TO_MODERN);
    addCtrl(L"BUTTON", L"Export INI", BS_PUSHBUTTON, 346, 168, 102, 26, IDC_CLASSIC_EXPORT_INI);

    addCtrl(L"BUTTON", L"Log (see TPFanControl.log)", BS_GROUPBOX, 466, 8, 392, 198, -1);
    addCtrl(L"EDIT", L"", ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_READONLY | WS_BORDER | WS_VSCROLL | WS_HSCROLL,
            476, 26, 372, 168, IDC_CLASSIC_LOG, true);

    addCtrl(L"BUTTON", L"Status", BS_GROUPBOX, 194, 212, 664, 58, -1);
    addCtrl(L"EDIT", L"", ES_READONLY | WS_BORDER, 204, 232, 320, 24, IDC_CLASSIC_STATUS, true);
    addCtrl(L"STATIC", L"Last", 0, 532, 235, 30, 18, -1);
    addCtrl(L"EDIT", L"", ES_READONLY | WS_BORDER, 566, 232, 282, 24, IDC_CLASSIC_LAST, true);
}

void ClassicDialogWindow::Show(bool visible) {
    if (!hwnd_) return;
    ShowWindow(hwnd_, visible ? SW_SHOW : SW_HIDE);
    if (visible) SetForegroundWindow(hwnd_);
}

void ClassicDialogWindow::SyncFromState(
    const TelemetrySnapshot& snap,
    const AppConfig& cfg,
    const ThinkPadModelProfile& /*model*/) {
    if (!hwnd_) return;
    updating_ = true;

    const char* unit = cfg.fahrenheit ? "° F" : "° C";
    const int dispMax = cfg.fahrenheit ? (snap.maxTempC * 9 / 5 + 32) : snap.maxTempC;

    std::string stateText;
    if (snap.fan1Ctrl & 0x80) {
        stateText = "0x80 (BIOS Controlled)";
    } else if (snap.fan1Ctrl == 64) {
        stateText = "0x40 (Disengaged / Full Speed)";
    } else {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "0x%02x (Fan Level %d, Non Bios)", snap.fan1Ctrl, snap.fan1Ctrl & 0x3F);
        stateText = buf;
    }
    SetDlgItemTextW(hwnd_, IDC_CLASSIC_STATE, ToWide(stateText).c_str());

    SetDlgItemTextW(hwnd_, IDC_CLASSIC_SWITCH, ToWide(std::to_string(dispMax) + unit).c_str());
    SetDlgItemTextW(hwnd_, IDC_CLASSIC_SPEED,
                    ToWide(std::to_string(snap.fan1Rpm) + "/" + std::to_string(snap.fan2Rpm) + " RPM").c_str());

    std::string temps;
    for (const auto& s : snap.sensors) {
        if (s.active || cfg.showAll) {
            char line[96];
            if (s.active) {
                const int val = cfg.fahrenheit ? (s.biasedTempC * 9 / 5 + 32) : s.biasedTempC;
                std::snprintf(line, sizeof(line), "%d %s %d%s (0x%02x)\r\n",
                              s.index + 1, s.name.c_str(), val, unit, s.ecAddr);
            } else {
                std::snprintf(line, sizeof(line), "%d %s n/a (0x%02x)\r\n",
                              s.index + 1, s.name.c_str(), s.ecAddr);
            }
            temps += line;
        }
    }
    SetDlgItemTextW(hwnd_, IDC_CLASSIC_TEMPS, ToWide(temps).c_str());

    CheckRadioButton(hwnd_, IDC_CLASSIC_MODE_BIOS, IDC_CLASSIC_MODE_MAN,
                     snap.currentMode == FanMode::Bios ? IDC_CLASSIC_MODE_BIOS :
                     (snap.currentMode == FanMode::Smart ? IDC_CLASSIC_MODE_SMART : IDC_CLASSIC_MODE_MAN));
    CheckRadioButton(hwnd_, IDC_CLASSIC_SHOW_ALL, IDC_CLASSIC_SHOW_ACT,
                     cfg.showAll ? IDC_CLASSIC_SHOW_ALL : IDC_CLASSIC_SHOW_ACT);

    HWND hManEdit = GetDlgItem(hwnd_, IDC_CLASSIC_MAN_EDIT);
    if (hManEdit && GetFocus() != hManEdit) {
        SetDlgItemTextW(hwnd_, IDC_CLASSIC_MAN_EDIT, std::to_wstring(snap.manualSpeedFan1).c_str());
    }

    if (!slim_) {
        SetDlgItemTextW(hwnd_, IDC_CLASSIC_STATUS, ToWide(snap.statusLine).c_str());
        SetDlgItemTextW(hwnd_, IDC_CLASSIC_LAST, ToWide(snap.lastActionLine).c_str());

        std::string logText;
        for (const auto& l : snap.logs) {
            logText += l + "\r\n";
        }
        SetDlgItemTextW(hwnd_, IDC_CLASSIC_LOG, ToWide(logText).c_str());
        SendDlgItemMessageW(hwnd_, IDC_CLASSIC_LOG, EM_LINESCROLL, 0, 9999);
    }

    updating_ = false;
}

LRESULT CALLBACK ClassicDialogWindow::WndProcStatic(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ClassicDialogWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<ClassicDialogWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<ClassicDialogWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT ClassicDialogWindow::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_COMMAND: {
            if (updating_) break;
            const int id = LOWORD(wp);
            const int code = HIWORD(wp);
            if (id == IDC_CLASSIC_MODE_BIOS && code == BN_CLICKED && callbacks_.onSetMode) {
                callbacks_.onSetMode(FanMode::Bios);
            } else if (id == IDC_CLASSIC_MODE_SMART && code == BN_CLICKED && callbacks_.onSetMode) {
                callbacks_.onSetMode(FanMode::Smart);
            } else if (id == IDC_CLASSIC_MODE_MAN && code == BN_CLICKED && callbacks_.onSetMode) {
                callbacks_.onSetMode(FanMode::Manual);
            } else if (id == IDC_CLASSIC_MAN_EDIT && code == EN_CHANGE && callbacks_.onSetManualLevel) {
                BOOL ok = FALSE;
                int val = static_cast<int>(GetDlgItemInt(hwnd_, IDC_CLASSIC_MAN_EDIT, &ok, FALSE));
                if (ok) callbacks_.onSetManualLevel(val);
            } else if (id == IDC_CLASSIC_SHOW_ALL && code == BN_CLICKED && callbacks_.onSetShowAll) {
                callbacks_.onSetShowAll(true);
            } else if (id == IDC_CLASSIC_SHOW_ACT && code == BN_CLICKED && callbacks_.onSetShowAll) {
                callbacks_.onSetShowAll(false);
            } else if (id == IDC_CLASSIC_TO_MODERN && code == BN_CLICKED && callbacks_.onToggleUiStyle) {
                callbacks_.onToggleUiStyle();
            } else if (id == IDC_CLASSIC_EXPORT_INI && code == BN_CLICKED && callbacks_.onExportIni) {
                callbacks_.onExportIni();
            }
            break;
        }
        case WM_CLOSE:
            if (callbacks_.onMinimizeToTray) callbacks_.onMinimizeToTray();
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

#endif

} // namespace tpfan
