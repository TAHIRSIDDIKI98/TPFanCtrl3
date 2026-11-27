#include "TrayIconHost.hpp"
#include "../../res/resource.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace tpfan {

TrayIconHost::~TrayIconHost() {
#ifdef _WIN32
    Detach();
#endif
}

#ifdef _WIN32

namespace {

COLORREF TrayColorToRgb(TrayColor c) {
    switch (c) {
        case TrayColor::Gray:   return RGB(100, 116, 139);
        case TrayColor::Blue:   return RGB(37, 99, 235);
        case TrayColor::Yellow: return RGB(202, 138, 4);
        case TrayColor::Orange: return RGB(234, 88, 12);
        case TrayColor::Red:    return RGB(220, 38, 38);
    }
    return RGB(37, 99, 235);
}

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring out(static_cast<size_t>(std::max(0, len - 1)), L'\0');
    if (len > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), len);
    return out;
}

} // namespace

bool TrayIconHost::Attach(HWND ownerHwnd, HINSTANCE hInstance) {
    ownerHwnd_ = ownerHwnd;
    hInstance_ = hInstance;
    nid_ = {};
    nid_.cbSize = sizeof(NOTIFYICONDATAW);
    nid_.hWnd = ownerHwnd_;
    nid_.uID = 1;
    nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid_.uCallbackMessage = WM_APP_TRAY_CALLBACK;
    nid_.hIcon = LoadIconW(hInstance_, MAKEINTRESOURCEW(IDI_TRAY_BLUE));
    wcscpy_s(nid_.szTip, L"TPFanCtrl3");
    attached_ = Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE;
    return attached_;
}

void TrayIconHost::Detach() {
    if (attached_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        attached_ = false;
    }
    if (currentDynamicIcon_) {
        DestroyIcon(currentDynamicIcon_);
        currentDynamicIcon_ = nullptr;
    }
}

void TrayIconHost::RebuildOnTaskbarRestart() {
    if (!ownerHwnd_) return;
    attached_ = Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE;
}

HICON TrayIconHost::CreateDynamicTempIcon(
    int tempDisplay,
    TrayColor color,
    bool fanRunning,
    bool iconColorFan,
    UINT dpi) {
    const int size = MulDiv(16, static_cast<int>(dpi), 96);
    HDC screenDc = GetDC(nullptr);
    HDC memDc = CreateCompatibleDC(screenDc);
    HDC maskDc = CreateCompatibleDC(screenDc);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = size;
    bmi.bmiHeader.biHeight = -size;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP colorBmp = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HBITMAP maskBmp = CreateBitmap(size, size, 1, 1, nullptr);

    HGDIOBJ oldColor = SelectObject(memDc, colorBmp);
    HGDIOBJ oldMask = SelectObject(maskDc, maskBmp);

    // Clear mask to 0 (opaque)
    RECT rc{0, 0, size, size};
    HBRUSH blackBrush = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    FillRect(maskDc, &rc, blackBrush);

    // Fill background with semantic thermal color or green when fan active
    COLORREF bg = TrayColorToRgb(color);
    if (iconColorFan && fanRunning && color == TrayColor::Blue) {
        bg = RGB(16, 155, 102);
    }
    HBRUSH bgBrush = CreateSolidBrush(bg);
    FillRect(memDc, &rc, bgBrush);
    DeleteObject(bgBrush);

    // Crisp 1px border
    HPEN borderPen = CreatePen(PS_SOLID, 1, RGB(24, 24, 27));
    HGDIOBJ oldPen = SelectObject(memDc, borderPen);
    HGDIOBJ oldNullBrush = SelectObject(memDc, GetStockObject(NULL_BRUSH));
    Rectangle(memDc, 0, 0, size, size);
    SelectObject(memDc, oldNullBrush);
    SelectObject(memDc, oldPen);
    DeleteObject(borderPen);

    // Draw temperature digits
    HFONT font = CreateFontW(
        -MulDiv(10, static_cast<int>(dpi), 96), 0, 0, 0, FW_BOLD,
        FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_SWISS, L"Segoe UI");
    HGDIOBJ oldFont = SelectObject(memDc, font);
    SetBkMode(memDc, TRANSPARENT);
    SetTextColor(memDc, RGB(255, 255, 255));

    wchar_t numBuf[8]{};
    swprintf_s(numBuf, L"%d", std::clamp(tempDisplay, 0, 199));
    DrawTextW(memDc, numBuf, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(memDc, oldFont);
    DeleteObject(font);
    SelectObject(memDc, oldColor);
    SelectObject(memDc, oldMask);

    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = maskBmp;
    ii.hbmColor = colorBmp;
    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(colorBmp);
    DeleteObject(maskBmp);
    DeleteDC(memDc);
    DeleteDC(maskDc);
    ReleaseDC(nullptr, screenDc);
    return icon;
}

void TrayIconHost::Update(const TelemetrySnapshot& snap, const AppConfig& cfg) {
    if (!attached_) return;

    const int dispTemp = cfg.fahrenheit ? (snap.maxTempC * 9 / 5 + 32) : snap.maxTempC;
    const bool fanRunning = (snap.fan1Rpm > 0 || snap.fan2Rpm > 0);
    UINT dpi = 96;
    if (ownerHwnd_) {
        dpi = GetDpiForWindow(ownerHwnd_);
        if (dpi == 0) dpi = 96;
    }

    if (cfg.showTempIcon) {
        HICON newIcon = CreateDynamicTempIcon(dispTemp, snap.trayColor, fanRunning, cfg.iconColorFan, dpi);
        if (newIcon) {
            if (currentDynamicIcon_) DestroyIcon(currentDynamicIcon_);
            currentDynamicIcon_ = newIcon;
            nid_.hIcon = currentDynamicIcon_;
        }
    } else {
        int resId = IDI_TRAY_BLUE;
        switch (snap.trayColor) {
            case TrayColor::Gray: resId = IDI_TRAY_GRAY; break;
            case TrayColor::Blue: resId = IDI_TRAY_BLUE; break;
            case TrayColor::Yellow: resId = IDI_TRAY_YELLOW; break;
            case TrayColor::Orange: resId = IDI_TRAY_ORANGE; break;
            case TrayColor::Red: resId = IDI_TRAY_RED; break;
        }
        nid_.hIcon = LoadIconW(hInstance_, MAKEINTRESOURCEW(resId));
    }

    std::wstring tip = L"TPFanCtrl3: " + ToWide(snap.titleSummary) +
                       L" | " + std::to_wstring(snap.fan1Rpm) + L"/" + std::to_wstring(snap.fan2Rpm) + L" RPM";
    wcsncpy_s(nid_.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void TrayIconHost::ShowContextMenu(HWND ownerHwnd, const TelemetrySnapshot& snap, const AppConfig& cfg) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, IDM_TRAY_SHOW, L"Show Console");
    AppendMenuW(menu, MF_STRING, IDM_TRAY_HIDE, L"Minimize to Tray");
    AppendMenuW(menu, MF_STRING, IDM_TRAY_TOGGLE_UI,
                cfg.uiStyle == UiStyle::ClassicDialog ? L"Switch to Modern Dark Console" : L"Switch to Classic Dialog");
    AppendMenuW(menu, MF_STRING | (cfg.uiStyle == UiStyle::MiniHud ? MF_CHECKED : 0),
                IDM_TRAY_MINI_HUD, L"Compact Floating Mini-HUD");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(menu, MF_STRING | (snap.currentMode == FanMode::Bios ? MF_CHECKED : 0),
                IDM_TRAY_BIOS, L"BIOS Mode (0x80)");
    std::wstring sm1 = L"Smart Mode 1: " + ToWide(cfg.menuLabelSm1);
    std::wstring sm2 = L"Smart Mode 2: " + ToWide(cfg.menuLabelSm2);
    AppendMenuW(menu, MF_STRING | (snap.currentMode == FanMode::Smart && snap.smartProfileIndex == 0 ? MF_CHECKED : 0),
                IDM_TRAY_SMART1, sm1.c_str());
    AppendMenuW(menu, MF_STRING | (snap.currentMode == FanMode::Smart && snap.smartProfileIndex == 1 ? MF_CHECKED : 0),
                IDM_TRAY_SMART2, sm2.c_str());
    AppendMenuW(menu, MF_STRING | (snap.currentMode == FanMode::Manual ? MF_CHECKED : 0),
                IDM_TRAY_MANUAL, L"Manual Mode");

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_BLUETOOTH, L"Toggle Bluetooth EC");
    AppendMenuW(menu, MF_STRING, IDM_TRAY_EXPORT_INI, L"Export TPFanControl.ini...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, L"End Program (Restore BIOS)");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(ownerHwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, ownerHwnd, nullptr);
    PostMessageW(ownerHwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

#endif

} // namespace tpfan
