#include "ModernConsoleWindow.hpp"
#include "../core/EcMemoryMap.hpp"
#include "../core/ModelDatabase.hpp"
#include "../../res/resource.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

#ifdef _WIN32
#include <dwmapi.h>
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dwmapi.lib")
#endif

namespace tpfan {

ModernConsoleWindow::~ModernConsoleWindow() {
#ifdef _WIN32
    DiscardDeviceResources();
    if (fmtUi_) fmtUi_->Release();
    if (fmtUiBold_) fmtUiBold_->Release();
    if (fmtTitle_) fmtTitle_->Release();
    if (fmtMono_) fmtMono_->Release();
    if (fmtMonoSmall_) fmtMonoSmall_->Release();
    if (fmtMetric_) fmtMetric_->Release();
    if (dwFactory_) dwFactory_->Release();
    if (d2dFactory_) d2dFactory_->Release();
    if (hwnd_) DestroyWindow(hwnd_);
#endif
}

#ifdef _WIN32

namespace {

constexpr float kPi = 3.14159265358979323846f;

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring out(static_cast<size_t>(std::max(0, len - 1)), L'\0');
    if (len > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), len);
    return out;
}

D2D1_COLOR_F HexColor(uint32_t rgb, float alpha = 1.0f) {
    return D2D1::ColorF(
        ((rgb >> 16) & 0xFF) / 255.0f,
        ((rgb >> 8) & 0xFF) / 255.0f,
        (rgb & 0xFF) / 255.0f,
        alpha);
}

D2D1_POINT_2F PolarPoint(D2D1_POINT_2F c, float r, float degClockwiseFromTop) {
    const float rad = (degClockwiseFromTop - 90.0f) * kPi / 180.0f;
    return D2D1::Point2F(c.x + r * std::cos(rad), c.y + r * std::sin(rad));
}

int SliderIndexFromLevel(int level) {
    const int snapped = SnapToDiscreteFanStop(level);
    for (size_t i = 0; i < kDiscreteFanStops.size(); ++i) {
        if (kDiscreteFanStops[i] == snapped) return static_cast<int>(i);
    }
    return 0;
}

} // namespace

bool ModernConsoleWindow::Create(HINSTANCE hInstance, WindowCallbacks callbacks, bool stayOnTop) {
    hInstance_ = hInstance;
    callbacks_ = std::move(callbacks);

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory_))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(&dwFactory_)))) {
        return false;
    }

    dwFactory_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
                                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", &fmtUi_);
    dwFactory_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", &fmtUiBold_);
    dwFactory_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BOLD,
                                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.5f, L"en-us", &fmtTitle_);
    dwFactory_->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
                                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"en-us", &fmtMono_);
    dwFactory_->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
                                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 10.0f, L"en-us", &fmtMonoSmall_);
    dwFactory_->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_BOLD,
                                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 21.0f, L"en-us", &fmtMetric_);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProcStatic;
    wc.hInstance = hInstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance_, MAKEINTRESOURCEW(IDI_APP_MAIN));
    wc.lpszClassName = L"TPFanCtrl3ModernWnd";
    RegisterClassExW(&wc);

    const DWORD exStyle = stayOnTop ? WS_EX_TOPMOST : 0;
    hwnd_ = CreateWindowExW(
        exStyle,
        wc.lpszClassName,
        L"TPFanCtrl3 — ThinkPad Cyberpunk Thermal Console (2020–2026)",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 1280, 820,
        nullptr, nullptr, hInstance_, this);
    if (!hwnd_) return false;

    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(hwnd_, 20, &darkMode, sizeof(darkMode));
    return true;
}

void ModernConsoleWindow::Show(bool visible) {
    if (!hwnd_) return;
    ShowWindow(hwnd_, visible ? SW_SHOW : SW_HIDE);
    if (visible) {
        SetForegroundWindow(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void ModernConsoleWindow::SyncFromState(
    const TelemetrySnapshot& snap,
    const AppConfig& cfg,
    const ThinkPadModelProfile& model,
    const ValidationReport& validation,
    const std::string& iniPreview) {
    snap_ = snap;
    cfg_ = cfg;
    model_ = model;
    validation_ = validation;
    iniPreview_ = iniPreview;
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

bool ModernConsoleWindow::CreateDeviceResources() {
    if (rt_) return true;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    D2D1_SIZE_U sz = D2D1::SizeU(
        static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left)),
        static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top)));
    if (FAILED(d2dFactory_->CreateHwndRenderTarget(
            D2D1::RenderTargetProperties(),
            D2D1::HwndRenderTargetProperties(hwnd_, sz),
            &rt_))) {
        return false;
    }
    const float dpi = static_cast<float>(std::max<UINT>(96, GetDpiForWindow(hwnd_)));
    rt_->SetDpi(dpi, dpi);

    rt_->CreateSolidColorBrush(HexColor(0x07080D), &brBg_);
    rt_->CreateSolidColorBrush(HexColor(0x0A0D14), &brWell_);
    rt_->CreateSolidColorBrush(HexColor(0x0E121A), &brSurface_);
    rt_->CreateSolidColorBrush(HexColor(0x151B26), &brSubtle_);
    rt_->CreateSolidColorBrush(HexColor(0x1D2636), &brHover_);
    rt_->CreateSolidColorBrush(HexColor(0x1F2B3D), &brBorder_);
    rt_->CreateSolidColorBrush(HexColor(0x111824), &brGrid_);
    rt_->CreateSolidColorBrush(HexColor(0xF1F5F9), &brText_);
    rt_->CreateSolidColorBrush(HexColor(0x8A9BB0), &brMuted_);
    rt_->CreateSolidColorBrush(HexColor(0xFF2A3C), &brCrimson_);
    rt_->CreateSolidColorBrush(HexColor(0xFF2A3C, 0.24f), &brCrimsonGlow_);
    rt_->CreateSolidColorBrush(HexColor(0x00F0FF), &brCyan_);
    rt_->CreateSolidColorBrush(HexColor(0x00F0FF, 0.22f), &brCyanGlow_);
    rt_->CreateSolidColorBrush(HexColor(0xFCEE0A), &brYellow_);
    rt_->CreateSolidColorBrush(HexColor(0xFCEE0A, 0.22f), &brYellowGlow_);
    rt_->CreateSolidColorBrush(HexColor(0x00FF9F), &brMint_);
    return true;
}

void ModernConsoleWindow::DiscardDeviceResources() {
    auto rel = [](auto*& p) {
        if (p) {
            p->Release();
            p = nullptr;
        }
    };
    rel(brBg_);
    rel(brWell_);
    rel(brSurface_);
    rel(brSubtle_);
    rel(brHover_);
    rel(brBorder_);
    rel(brGrid_);
    rel(brText_);
    rel(brMuted_);
    rel(brCrimson_);
    rel(brCrimsonGlow_);
    rel(brCyan_);
    rel(brCyanGlow_);
    rel(brYellow_);
    rel(brYellowGlow_);
    rel(brMint_);
    rel(rt_);
}

void ModernConsoleWindow::DrawTextStr(
    const std::wstring& text,
    const D2D1_RECT_F& rect,
    IDWriteTextFormat* fmt,
    ID2D1SolidColorBrush* brush,
    DWRITE_TEXT_ALIGNMENT align) {
    if (!rt_ || !fmt || !brush) return;
    fmt->SetTextAlignment(align);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    rt_->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt, rect, brush,
                   D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void ModernConsoleWindow::FillChamferedPanel(
    const D2D1_RECT_F& r,
    float cut,
    ID2D1Brush* fill,
    ID2D1Brush* border,
    ID2D1Brush* cornerAccent) {
    if (!rt_ || !d2dFactory_) return;
    const float c = std::min(cut, std::min((r.right - r.left) * 0.25f, (r.bottom - r.top) * 0.25f));
    ID2D1PathGeometry* geo = nullptr;
    if (SUCCEEDED(d2dFactory_->CreatePathGeometry(&geo))) {
        ID2D1GeometrySink* sink = nullptr;
        if (SUCCEEDED(geo->Open(&sink))) {
            sink->BeginFigure(D2D1::Point2F(r.left + c, r.top), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(r.right, r.top));
            sink->AddLine(D2D1::Point2F(r.right, r.bottom - c));
            sink->AddLine(D2D1::Point2F(r.right - c, r.bottom));
            sink->AddLine(D2D1::Point2F(r.left, r.bottom));
            sink->AddLine(D2D1::Point2F(r.left, r.top + c));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            sink->Release();
        }
        if (fill) rt_->FillGeometry(geo, fill);
        if (border) rt_->DrawGeometry(geo, border, 1.0f);
        geo->Release();
    }

    if (cornerAccent) {
        rt_->DrawLine(D2D1::Point2F(r.right - 12.0f, r.top), D2D1::Point2F(r.right, r.top), cornerAccent, 2.0f);
        rt_->DrawLine(D2D1::Point2F(r.right, r.top), D2D1::Point2F(r.right, r.top + 12.0f), cornerAccent, 2.0f);
        rt_->DrawLine(D2D1::Point2F(r.left, r.bottom - 12.0f), D2D1::Point2F(r.left, r.bottom), cornerAccent, 2.0f);
        rt_->DrawLine(D2D1::Point2F(r.left, r.bottom), D2D1::Point2F(r.left + 12.0f, r.bottom), cornerAccent, 2.0f);
    }
}

void ModernConsoleWindow::DrawArcTachometer(
    D2D1_POINT_2F center,
    float radius,
    int rpm,
    int maxRpm,
    uint8_t ctrlByte,
    const std::wstring& title,
    ID2D1SolidColorBrush* accentBrush,
    bool enabled) {
    const float startDeg = -115.0f;
    const float sweepTotal = 230.0f;
    const int segments = 18;
    const float ratio = (enabled && maxRpm > 0) ? std::clamp(static_cast<float>(rpm) / static_cast<float>(maxRpm), 0.0f, 1.0f) : 0.0f;
    const int activeSegs = static_cast<int>(std::round(ratio * segments));

    for (int i = 0; i < segments; ++i) {
        const float a0 = startDeg + (sweepTotal * i) / segments;
        const float a1 = startDeg + (sweepTotal * (i + 0.72f)) / segments;
        const auto p0 = PolarPoint(center, radius, a0);
        const auto p1 = PolarPoint(center, radius, a1);
        const bool lit = enabled && (i < activeSegs);
        if (lit) {
            ID2D1SolidColorBrush* glow = (accentBrush == brYellow_) ? brYellowGlow_ : brCyanGlow_;
            rt_->DrawLine(p0, p1, glow, 7.0f);
            rt_->DrawLine(p0, p1, accentBrush, 3.0f);
        } else {
            rt_->DrawLine(p0, p1, brBorder_, 2.5f);
        }
    }

    DrawTextStr(title, D2D1::RectF(center.x - 62.0f, center.y - 36.0f, center.x + 62.0f, center.y - 18.0f),
                fmtMonoSmall_, enabled ? accentBrush : brMuted_, DWRITE_TEXT_ALIGNMENT_CENTER);

    std::wstring rpmTxt = enabled ? std::to_wstring(rpm) : L"—";
    DrawTextStr(rpmTxt, D2D1::RectF(center.x - 60.0f, center.y - 18.0f, center.x + 60.0f, center.y + 12.0f),
                fmtMetric_, enabled ? brText_ : brMuted_, DWRITE_TEXT_ALIGNMENT_CENTER);

    wchar_t subBuf[40]{};
    if (enabled) {
        const std::wstring stopLbl = ToWide(FormatFanStopLabel(ctrlByte));
        swprintf_s(subBuf, L"RPM · %ls (0x%02X)", stopLbl.c_str(), ctrlByte);
    } else {
        swprintf_s(subBuf, L"SINGLE-FAN MODE");
    }
    DrawTextStr(subBuf, D2D1::RectF(center.x - 66.0f, center.y + 14.0f, center.x + 66.0f, center.y + 32.0f),
                fmtMonoSmall_, brMuted_, DWRITE_TEXT_ALIGNMENT_CENTER);
}

void ModernConsoleWindow::DrawFanSlider(
    const D2D1_RECT_F& rowRect,
    int fanIndex,
    int level,
    bool enabled,
    bool linkedBadge,
    const std::wstring& label,
    ID2D1SolidColorBrush* accentBrush,
    D2D1_RECT_F& outTrackRect) {
    const std::wstring stopStr = ToWide(FormatFanStopLabel(level));
    DrawTextStr(label, D2D1::RectF(rowRect.left, rowRect.top, rowRect.left + 120.0f, rowRect.top + 16.0f),
                fmtUiBold_, enabled ? accentBrush : brMuted_);

    std::wstring valLabel = enabled ? (stopStr + (linkedBadge ? L" (LINK)" : L"")) : L"N/A";
    DrawTextStr(valLabel, D2D1::RectF(rowRect.right - 130.0f, rowRect.top, rowRect.right, rowRect.top + 16.0f),
                fmtMonoSmall_, enabled ? brText_ : brMuted_, DWRITE_TEXT_ALIGNMENT_TRAILING);

    outTrackRect = D2D1::RectF(rowRect.left + 6.0f, rowRect.top + 20.0f, rowRect.right - 6.0f, rowRect.top + 42.0f);
    const float trackY = (outTrackRect.top + outTrackRect.bottom) * 0.5f;
    const float trackW = outTrackRect.right - outTrackRect.left;

    // Background rail
    rt_->DrawLine(D2D1::Point2F(outTrackRect.left, trackY), D2D1::Point2F(outTrackRect.right, trackY), brBorder_, 4.0f);

    const int stopIdx = SliderIndexFromLevel(level);
    const float t = static_cast<float>(stopIdx) / static_cast<float>(kDiscreteFanStops.size() - 1);
    const float thumbX = outTrackRect.left + t * trackW;

    if (enabled) {
        ID2D1SolidColorBrush* glow = (accentBrush == brYellow_) ? brYellowGlow_ : brCyanGlow_;
        rt_->DrawLine(D2D1::Point2F(outTrackRect.left, trackY), D2D1::Point2F(thumbX, trackY), glow, 8.0f);
        rt_->DrawLine(D2D1::Point2F(outTrackRect.left, trackY), D2D1::Point2F(thumbX, trackY), accentBrush, 3.0f);
    }

    // Discrete stop ticks
    for (size_t i = 0; i < kDiscreteFanStops.size(); ++i) {
        const float tx = outTrackRect.left + (static_cast<float>(i) / static_cast<float>(kDiscreteFanStops.size() - 1)) * trackW;
        const bool reached = enabled && (static_cast<int>(i) <= stopIdx);
        rt_->DrawLine(D2D1::Point2F(tx, trackY - 5.0f), D2D1::Point2F(tx, trackY + 5.0f),
                      reached ? accentBrush : brBorder_, 1.5f);
    }

    // Diamond chamfered thumb
    if (enabled && d2dFactory_) {
        ID2D1PathGeometry* thumb = nullptr;
        if (SUCCEEDED(d2dFactory_->CreatePathGeometry(&thumb))) {
            ID2D1GeometrySink* sink = nullptr;
            if (SUCCEEDED(thumb->Open(&sink))) {
                sink->BeginFigure(D2D1::Point2F(thumbX, trackY - 8.0f), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(D2D1::Point2F(thumbX + 7.0f, trackY));
                sink->AddLine(D2D1::Point2F(thumbX, trackY + 8.0f));
                sink->AddLine(D2D1::Point2F(thumbX - 7.0f, trackY));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                sink->Release();
            }
            rt_->FillGeometry(thumb, brBg_);
            rt_->DrawGeometry(thumb, accentBrush, 2.0f);
            thumb->Release();
        }
        hitRects_.push_back({D2D1::RectF(outTrackRect.left - 6.0f, outTrackRect.top - 2.0f,
                                          outTrackRect.right + 6.0f, outTrackRect.bottom + 2.0f),
                             fanIndex == 0 ? "slider_fan1" : "slider_fan2", fanIndex, 0, "", true});
    }

    // Compact bottom scale hints
    DrawTextStr(L"0   1   2   3   4   5   6   7  MAX BIOS",
                D2D1::RectF(outTrackRect.left - 4.0f, rowRect.top + 41.0f, outTrackRect.right + 4.0f, rowRect.top + 54.0f),
                fmtMonoSmall_, brMuted_, DWRITE_TEXT_ALIGNMENT_CENTER);
}

void ModernConsoleWindow::Render() {
    if (!CreateDeviceResources()) return;
    hitRects_.clear();
    curveNodes_.clear();

    const D2D1_SIZE_F sz = rt_->GetSize();
    const float W = sz.width;
    const float H = sz.height;

    rt_->BeginDraw();
    rt_->Clear(HexColor(0x07080D));

    // Background subtle coordinate matrix
    for (float gx = 0.0f; gx < W; gx += 48.0f) {
        rt_->DrawLine(D2D1::Point2F(gx, 52.0f), D2D1::Point2F(gx, H), brGrid_, 0.5f);
    }

    auto drawButton = [&](D2D1_RECT_F r, const std::wstring& label, bool active, bool primary,
                          const std::string& action, int arg1 = 0, int arg2 = 0, const std::string& sarg = "",
                          ID2D1SolidColorBrush* activeAccent = nullptr) {
        const int idx = static_cast<int>(hitRects_.size());
        const bool hovered = (idx == hoverHitIdx_);
        ID2D1SolidColorBrush* accent = activeAccent ? activeAccent : brCyan_;
        ID2D1SolidColorBrush* fill = primary ? brCrimson_ : (active ? brSubtle_ : (hovered ? brHover_ : brWell_));
        ID2D1SolidColorBrush* border = primary ? brCrimson_ : (active ? accent : (hovered ? brMuted_ : brBorder_));
        FillChamferedPanel(r, 5.0f, fill, border, active ? accent : nullptr);
        DrawTextStr(label, r, fmtUiBold_, primary ? brText_ : (active ? accent : brText_), DWRITE_TEXT_ALIGNMENT_CENTER);
        hitRects_.push_back({r, action, arg1, arg2, sarg, false});
    };

    // =========================================================================
    // 1. TOP TACTICAL COMMAND BAR (52px)
    // =========================================================================
    rt_->FillRectangle(D2D1::RectF(0.0f, 0.0f, W, 52.0f), brSurface_);
    rt_->DrawLine(D2D1::Point2F(0.0f, 52.0f), D2D1::Point2F(W, 52.0f), brCyan_, 1.2f);
    rt_->FillRectangle(D2D1::RectF(0.0f, 0.0f, 4.0f, 52.0f), brCrimson_);

    std::wstring headerMeta = L"TPFANCTRL3  ·  " + ToWide(model_.modelName) + L"  ·  " +
                              ToWide(ArchToString(model_.cpuArch)) + L"  ·  " + ToWide(snap_.transportLabel);
    DrawTextStr(headerMeta, D2D1::RectF(16.0f, 8.0f, W - 620.0f, 44.0f), fmtUiBold_, brText_);

    float mx = W - 606.0f;
    drawButton({mx, 11.0f, mx + 62.0f, 41.0f}, L"BIOS", snap_.currentMode == FanMode::Bios, false, "mode", 1);
    drawButton({mx + 67.0f, 11.0f, mx + 141.0f, 41.0f}, L"Smart 1",
               snap_.currentMode == FanMode::Smart && snap_.smartProfileIndex == 0, false, "smart", 0);
    drawButton({mx + 146.0f, 11.0f, mx + 220.0f, 41.0f}, L"Smart 2",
               snap_.currentMode == FanMode::Smart && snap_.smartProfileIndex == 1, false, "smart", 1);
    drawButton({mx + 225.0f, 11.0f, mx + 297.0f, 41.0f}, L"Manual",
               snap_.currentMode == FanMode::Manual, false, "mode", 3, "", brYellow_);

    drawButton({W - 302.0f, 11.0f, W - 252.0f, 41.0f}, cfg_.fahrenheit ? L"°F" : L"°C",
               cfg_.fahrenheit, false, "toggle_unit");
    drawButton({W - 246.0f, 11.0f, W - 134.0f, 41.0f}, L"Classic UI", false, false, "toggle_classic");
    drawButton({W - 128.0f, 11.0f, W - 14.0f, 41.0f}, L"Export INI", false, true, "export_ini");

    // =========================================================================
    // 2. LEFT TELEMETRY & DUAL-FAN CONTROL DECK (344px)
    // =========================================================================
    const float leftW = 356.0f;
    const float bottomH = 148.0f;
    const float stageTop = 62.0f;
    const float stageBottom = std::max(stageTop + 340.0f, H - bottomH - 12.0f);

    const D2D1_RECT_F fanDeckRect{12.0f, stageTop, leftW, stageTop + 296.0f};
    FillChamferedPanel(fanDeckRect, 10.0f, brSurface_, brBorder_, brCyan_);
    DrawTextStr(L"DUAL-FAN TELEMETRY & CONTROL", D2D1::RectF(24.0f, stageTop + 8.0f, 240.0f, stageTop + 28.0f),
                fmtUiBold_, brMuted_);
    if (model_.fanCount >= 2) {
        drawButton({246.0f, stageTop + 7.0f, leftW - 12.0f, stageTop + 29.0f},
                   snap_.manualFansLinked ? L"Fans: Linked" : L"Fans: Split",
                   !snap_.manualFansLinked, false, "toggle_link", 0, 0, "", brYellow_);
    }

    // Radial Dual-Fan Arc Tachometers
    const float gaugeCenterY = stageTop + 88.0f;
    DrawArcTachometer({98.0f, gaugeCenterY}, 46.0f, snap_.fan1Rpm, model_.maxSafeRpm1,
                      snap_.fan1Ctrl, L"FAN 1 · CPU", brCyan_, true);
    DrawArcTachometer({266.0f, gaugeCenterY}, 46.0f, snap_.fan2Rpm,
                      model_.maxSafeRpm2 > 0 ? model_.maxSafeRpm2 : model_.maxSafeRpm1,
                      snap_.fan2Ctrl, L"FAN 2 · GPU", brYellow_, model_.fanCount >= 2);

    rt_->DrawLine(D2D1::Point2F(22.0f, stageTop + 144.0f), D2D1::Point2F(leftW - 10.0f, stageTop + 144.0f), brBorder_, 1.0f);

    // Interactive Dual-Fan Direct2D Sliders
    DrawFanSlider({24.0f, stageTop + 152.0f, leftW - 14.0f, stageTop + 210.0f},
                  0, snap_.manualSpeedFan1, true, false, L"Fan 1 Manual Duty", brCyan_, fan1TrackRect_);
    DrawFanSlider({24.0f, stageTop + 218.0f, leftW - 14.0f, stageTop + 276.0f},
                  1, snap_.manualFansLinked ? snap_.manualSpeedFan1 : snap_.manualSpeedFan2,
                  model_.fanCount >= 2, snap_.manualFansLinked && model_.fanCount >= 2,
                  L"Fan 2 Manual Duty", brYellow_, fan2TrackRect_);

    const int dispMax = cfg_.fahrenheit ? (snap_.maxTempC * 9 / 5 + 32) : snap_.maxTempC;
    const wchar_t* uStr = cfg_.fahrenheit ? L"°F" : L"°C";

    // EC 12-Sensor Thermal Heatmap Matrix
    const D2D1_RECT_F sensCard{12.0f, stageTop + 306.0f, leftW, stageBottom};
    FillChamferedPanel(sensCard, 10.0f, brSurface_, brBorder_, nullptr);
    DrawTextStr(L"EC SENSORS (CLICK TO IGNORE)", D2D1::RectF(24.0f, stageTop + 314.0f, 240.0f, stageTop + 336.0f),
                fmtUiBold_, brMuted_);
    drawButton({246.0f, stageTop + 312.0f, 294.0f, stageTop + 336.0f}, L"Act", !cfg_.showAll, false, "show_all", 0);
    drawButton({298.0f, stageTop + 312.0f, leftW - 12.0f, stageTop + 336.0f}, L"All", cfg_.showAll, false, "show_all", 1);

    float sy = stageTop + 344.0f;
    for (const auto& s : snap_.sensors) {
        if (!cfg_.showAll && !s.active) continue;
        if (sy + 21.0f > stageBottom - 8.0f) break;

        const D2D1_RECT_F rowHit{20.0f, sy, leftW - 10.0f, sy + 20.0f};
        const int hitIdx = static_cast<int>(hitRects_.size());
        if (hitIdx == hoverHitIdx_) {
            rt_->FillRectangle(rowHit, brHover_);
        }
        hitRects_.push_back({rowHit, "toggle_ignore", s.index, 0, s.name, false});

        char rowLeft[40];
        std::snprintf(rowLeft, sizeof(rowLeft), "0x%02X %-3s", s.ecAddr, s.name.c_str());
        DrawTextStr(ToWide(rowLeft), D2D1::RectF(24.0f, sy, 102.0f, sy + 20.0f),
                    fmtMonoSmall_, s.ignored ? brMuted_ : brText_);

        // Thermal Heatmap Bar
        const float barX0 = 104.0f;
        const float barX1 = leftW - 78.0f;
        rt_->FillRectangle(D2D1::RectF(barX0, sy + 6.0f, barX1, sy + 14.0f), brWell_);
        ID2D1SolidColorBrush* valBrush = brMuted_;
        if (s.active) {
            const float norm = std::clamp(static_cast<float>(s.biasedTempC - 25) / 70.0f, 0.04f, 1.0f);
            if (!s.ignored) {
                valBrush = (s.biasedTempC >= 84) ? brCrimson_
                         : ((s.biasedTempC >= 72) ? brYellow_
                         : ((s.biasedTempC >= 58) ? brCyan_ : brMint_));
            }
            rt_->FillRectangle(D2D1::RectF(barX0, sy + 6.0f, barX0 + (barX1 - barX0) * norm, sy + 14.0f), valBrush);
        }

        std::wstring valStr = s.active
            ? (std::to_wstring(cfg_.fahrenheit ? (s.biasedTempC * 9 / 5 + 32) : s.biasedTempC) + uStr +
               (s.ignored ? L" ign" : L""))
            : L"n/a";
        DrawTextStr(valStr, D2D1::RectF(barX1 + 4.0f, sy, leftW - 14.0f, sy + 20.0f),
                    fmtMonoSmall_, valBrush, DWRITE_TEXT_ALIGNMENT_TRAILING);
        sy += 21.0f;
    }

    // =========================================================================
    // 3. MAIN CYBERPUNK WORKSPACE STAGE
    // =========================================================================
    const float mainX = leftW + 14.0f;
    const float mainW = std::max(440.0f, W - mainX - 12.0f);
    const D2D1_RECT_F mainCard{mainX, stageTop, mainX + mainW, stageBottom};
    FillChamferedPanel(mainCard, 12.0f, brSurface_, brBorder_, brCrimson_);

    drawButton({mainX + 16.0f, stageTop + 10.0f, mainX + 166.0f, stageTop + 38.0f},
               L"Dual-Fan Curves", activeTab_ == StageTab::Curves, false, "tab", 0);
    drawButton({mainX + 174.0f, stageTop + 10.0f, mainX + 356.0f, stageTop + 38.0f},
               L"2020–2026 ThinkPads", activeTab_ == StageTab::Catalog, false, "tab", 1);
    drawButton({mainX + 364.0f, stageTop + 10.0f, mainX + 544.0f, stageTop + 38.0f},
               L"INI Validator & Export", activeTab_ == StageTab::IniValidator, false, "tab", 2);

    std::wstring valBadge = validation_.valid
        ? (validation_.warningCount > 0
            ? (L"WARN  ·  " + std::to_wstring(validation_.warningCount) + L" notice")
            : L"PASS  ·  INI Valid")
        : (L"ERROR  ·  " + std::to_wstring(validation_.errorCount) + L" issue(s)");
    DrawTextStr(valBadge, D2D1::RectF(mainX + 556.0f, stageTop + 10.0f, mainX + mainW - 16.0f, stageTop + 38.0f),
                fmtMonoSmall_, validation_.valid ? (validation_.warningCount ? brYellow_ : brMint_) : brCrimson_,
                DWRITE_TEXT_ALIGNMENT_TRAILING);

    rt_->DrawLine(D2D1::Point2F(mainX, stageTop + 48.0f), D2D1::Point2F(mainX + mainW, stageTop + 48.0f), brBorder_, 1.0f);

    const float contentTop = stageTop + 56.0f;
    const float contentRight = mainX + mainW - 16.0f;

    if (activeTab_ == StageTab::Curves) {
        drawButton({mainX + 16.0f, contentTop, mainX + 132.0f, contentTop + 28.0f},
                   L"Whisper (" + std::to_wstring(model_.whisperDba) + L" dBA)",
                   cfg_.thermalProfile == ThermalProfileKind::Whisper, false, "preset_prof", 0);
        drawButton({mainX + 138.0f, contentTop, mainX + 260.0f, contentTop + 28.0f},
                   L"Balanced (" + std::to_wstring(model_.balancedDba) + L" dBA)",
                   cfg_.thermalProfile == ThermalProfileKind::Balanced, false, "preset_prof", 1);
        drawButton({mainX + 266.0f, contentTop, mainX + 404.0f, contentTop + 28.0f},
                   L"Perf (" + std::to_wstring(model_.perfDba) + L" dBA)",
                   cfg_.thermalProfile == ThermalProfileKind::Performance, false, "preset_prof", 2);

        if (model_.independentDualFanControl) {
            drawButton({mainX + 416.0f, contentTop, mainX + 584.0f, contentTop + 28.0f},
                       cfg_.dualFanIndependent ? L"Indep. Curves: ON" : L"Indep. Curves: OFF",
                       cfg_.dualFanIndependent, false, "toggle_dual", 0, 0, "", brYellow_);
            if (cfg_.dualFanIndependent) {
                drawButton({mainX + 590.0f, contentTop, mainX + 668.0f, contentTop + 28.0f},
                           L"Fan 1", selectedCurveFan_ == 0, false, "sel_fan", 0, 0, "", brCyan_);
                drawButton({mainX + 674.0f, contentTop, mainX + 752.0f, contentTop + 28.0f},
                           L"Fan 2", selectedCurveFan_ == 1, false, "sel_fan", 1, 0, "", brYellow_);
            }
        } else {
            DrawTextStr(L"Unified EC Topology (" + ToWide(EcPortToString(model_.ecPortType)) + L")",
                        D2D1::RectF(mainX + 416.0f, contentTop, contentRight, contentTop + 28.0f),
                        fmtMonoSmall_, brMuted_, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }

        // Interactive Cyberpunk Step-Curve Canvas
        const float chartX = mainX + 50.0f;
        const float chartY = contentTop + 40.0f;
        const float chartW = std::max(260.0f, (mainW - 84.0f) * 0.53f);
        const float chartH = std::max(160.0f, stageBottom - chartY - 36.0f);
        chartRect_ = D2D1::RectF(chartX, chartY, chartX + chartW, chartY + chartH);

        rt_->FillRectangle(chartRect_, brWell_);
        rt_->DrawRectangle(chartRect_, brBorder_, 1.0f);

        const float minT = cfg_.fahrenheit ? 95.0f : 35.0f;
        const float maxT = cfg_.fahrenheit ? 212.0f : 100.0f;
        auto mapX = [&](float t) {
            return chartX + std::clamp((t - minT) / (maxT - minT), 0.0f, 1.0f) * chartW;
        };
        auto mapY = [&](int fanLvl) {
            const int idx = SliderIndexFromLevel(fanLvl);
            const float norm = static_cast<float>(idx) / static_cast<float>(kDiscreteFanStops.size() - 1);
            return chartY + chartH - norm * (chartH - 22.0f) - 11.0f;
        };

        // Coordinate gridlines & axis ticks
        for (int t = 40; t <= 95; t += 10) {
            const float tDisp = static_cast<float>(cfg_.fahrenheit ? (t * 9 / 5 + 32) : t);
            const float gx = mapX(tDisp);
            rt_->DrawLine(D2D1::Point2F(gx, chartY), D2D1::Point2F(gx, chartY + chartH), brGrid_, 1.0f);
            DrawTextStr(std::to_wstring(static_cast<int>(tDisp)) + uStr,
                        D2D1::RectF(gx - 20.0f, chartY + chartH + 4.0f, gx + 20.0f, chartY + chartH + 20.0f),
                        fmtMonoSmall_, brMuted_, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        for (size_t i = 0; i < kDiscreteFanStops.size(); ++i) {
            const int lvl = kDiscreteFanStops[i];
            const float gy = mapY(lvl);
            rt_->DrawLine(D2D1::Point2F(chartX, gy), D2D1::Point2F(chartX + chartW, gy), brGrid_, 0.8f);
            DrawTextStr(ToWide(FormatFanStopLabel(lvl)),
                        D2D1::RectF(mainX + 6.0f, gy - 8.0f, chartX - 6.0f, gy + 8.0f),
                        fmtMonoSmall_, brMuted_, DWRITE_TEXT_ALIGNMENT_TRAILING);
        }

        auto drawCurve = [&](const std::vector<SmartLevelPoint>& curve, int fanIdx,
                             ID2D1SolidColorBrush* br, ID2D1SolidColorBrush* glow, bool interactive) {
            if (curve.empty()) return;
            for (size_t i = 0; i < curve.size(); ++i) {
                const float x1 = mapX(static_cast<float>(curve[i].tempC));
                const float y1 = mapY(curve[i].fanLevel);

                // Shaded hysteresis deadband around step breakpoint
                if (interactive && (curve[i].hystUp > 0 || curve[i].hystDown > 0)) {
                    const float hx0 = mapX(static_cast<float>(curve[i].tempC - curve[i].hystDown));
                    const float hx1 = mapX(static_cast<float>(curve[i].tempC + curve[i].hystUp));
                    if (hx1 > hx0 + 1.0f) {
                        rt_->FillRectangle(D2D1::RectF(hx0, y1 - 8.0f, hx1, chartY + chartH), glow);
                    }
                }

                if (i == 0) {
                    rt_->DrawLine(D2D1::Point2F(chartX, y1), D2D1::Point2F(x1, y1), glow, 5.0f);
                    rt_->DrawLine(D2D1::Point2F(chartX, y1), D2D1::Point2F(x1, y1), br, 2.0f);
                }
                if (i + 1 < curve.size()) {
                    const float x2 = mapX(static_cast<float>(curve[i + 1].tempC));
                    const float y2 = mapY(curve[i + 1].fanLevel);
                    rt_->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y1), glow, 5.0f);
                    rt_->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y1), br, 2.0f);
                    rt_->DrawLine(D2D1::Point2F(x2, y1), D2D1::Point2F(x2, y2), glow, 5.0f);
                    rt_->DrawLine(D2D1::Point2F(x2, y1), D2D1::Point2F(x2, y2), br, 2.0f);
                } else {
                    rt_->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(chartX + chartW, y1), glow, 5.0f);
                    rt_->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(chartX + chartW, y1), br, 2.0f);
                }

                const int nodeListIdx = static_cast<int>(curveNodes_.size());
                const bool isActiveNode = interactive &&
                    ((dragTarget_ == DragTarget::CurveNode && dragNodeIdx_ == static_cast<int>(i) && dragNodeFan_ == fanIdx) ||
                     (hoverNodeIdx_ == nodeListIdx));
                rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x1, y1), isActiveNode ? 7.0f : 5.0f, isActiveNode ? 7.0f : 5.0f), brBg_);
                rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x1, y1), isActiveNode ? 7.0f : 5.0f, isActiveNode ? 7.0f : 5.0f), br, 2.0f);

                if (isActiveNode) {
                    const std::wstring tip = std::to_wstring(curve[i].tempC) + uStr + L" · " +
                                             ToWide(FormatFanStopLabel(curve[i].fanLevel));
                    const float tx = std::clamp(x1 - 44.0f, chartX + 4.0f, chartX + chartW - 92.0f);
                    const float ty = std::max(chartY + 24.0f, y1 - 26.0f);
                    D2D1_RECT_F tipBox{tx, ty, tx + 88.0f, ty + 18.0f};
                    rt_->FillRectangle(tipBox, brBg_);
                    rt_->DrawRectangle(tipBox, br, 1.0f);
                    DrawTextStr(tip, tipBox, fmtMonoSmall_, brText_, DWRITE_TEXT_ALIGNMENT_CENTER);
                }
                if (interactive) {
                    curveNodes_.push_back({x1, y1, fanIdx, static_cast<int>(i)});
                }
            }
        };

        const auto& c1 = (snap_.smartProfileIndex == 0) ? cfg_.smartLevels1 : cfg_.smartLevels2;
        const auto& c2 = (snap_.smartProfileIndex == 0) ? cfg_.fan2SmartLevels1 : cfg_.fan2SmartLevels2;
        if (cfg_.dualFanIndependent) {
            drawCurve(c2, 1, brYellow_, brYellowGlow_, selectedCurveFan_ == 1);
        }
        drawCurve(c1, 0, brCyan_, brCyanGlow_, !cfg_.dualFanIndependent || selectedCurveFan_ == 0);

        // ManModeExit safety ceiling line
        const float exitX = mapX(static_cast<float>(cfg_.manModeExit));
        for (float dy = chartY + 22.0f; dy < chartY + chartH - 4.0f; dy += 10.0f) {
            rt_->DrawLine(D2D1::Point2F(exitX, dy), D2D1::Point2F(exitX, std::min(dy + 5.0f, chartY + chartH)), brYellow_, 1.0f);
        }
        DrawTextStr(L"MAX EXIT " + std::to_wstring(cfg_.manModeExit) + uStr,
                    D2D1::RectF(std::max(chartX + 4.0f, exitX - 96.0f), chartY + chartH - 18.0f, exitX - 4.0f, chartY + chartH - 2.0f),
                    fmtMonoSmall_, brYellow_, DWRITE_TEXT_ALIGNMENT_TRAILING);

        // Live MaxTemp Crosshair & Coordinate HUD
        const float liveX = mapX(static_cast<float>(dispMax));
        rt_->DrawLine(D2D1::Point2F(liveX, chartY), D2D1::Point2F(liveX, chartY + chartH), brCrimsonGlow_, 5.0f);
        rt_->DrawLine(D2D1::Point2F(liveX, chartY), D2D1::Point2F(liveX, chartY + chartH), brCrimson_, 1.5f);
        const std::wstring hudTxt = L"PROBE " + std::to_wstring(dispMax) + uStr + L"  ·  DRAG NODES TO EDIT";
        DrawTextStr(hudTxt, D2D1::RectF(chartX + 8.0f, chartY + 4.0f, chartX + chartW - 8.0f, chartY + 22.0f),
                    fmtMonoSmall_, brMuted_, DWRITE_TEXT_ALIGNMENT_TRAILING);

        // Right-side Full Breakpoint Editor (Temp, Level, Hysteresis Up/Down, Add/Remove)
        const float tblX = chartX + chartW + 14.0f;
        const auto& activeCurve = (selectedCurveFan_ == 1 && cfg_.dualFanIndependent) ? c2 : c1;
        DrawTextStr(selectedCurveFan_ == 1 && cfg_.dualFanIndependent ? L"FAN 2 BREAKPOINTS" : L"FAN 1 BREAKPOINTS",
                    D2D1::RectF(tblX, chartY - 4.0f, contentRight - 72.0f, chartY + 18.0f), fmtUiBold_, brText_);
        drawButton({contentRight - 66.0f, chartY - 6.0f, contentRight, chartY + 18.0f},
                   L"+ Step", false, false, "add_step", selectedCurveFan_);

        float ry = chartY + 24.0f;
        for (int i = 0; i < static_cast<int>(activeCurve.size()) && ry + 26.0f < stageBottom - 10.0f; ++i) {
            const auto& pt = activeCurve[static_cast<size_t>(i)];
            char lbl[48];
            std::snprintf(lbl, sizeof(lbl), "%d%s %-5s H+%d/-%d",
                          pt.tempC, cfg_.fahrenheit ? "F" : "C",
                          FormatFanStopLabel(pt.fanLevel).c_str(), pt.hystUp, pt.hystDown);
            const float btnRight = contentRight;
            DrawTextStr(ToWide(lbl), D2D1::RectF(tblX, ry, btnRight - 188.0f, ry + 24.0f), fmtMonoSmall_, brText_);

            const float bw = 24.0f;
            float bx = btnRight - 184.0f;
            drawButton({bx, ry + 1.0f, bx + bw, ry + 23.0f}, L"-T", false, false, "pt_temp", selectedCurveFan_, i * 100 - 1); bx += 26.0f;
            drawButton({bx, ry + 1.0f, bx + bw, ry + 23.0f}, L"+T", false, false, "pt_temp", selectedCurveFan_, i * 100 + 1); bx += 26.0f;
            drawButton({bx, ry + 1.0f, bx + bw, ry + 23.0f}, L"-L", false, false, "pt_lvl", selectedCurveFan_, i * 100 - 1); bx += 26.0f;
            drawButton({bx, ry + 1.0f, bx + bw, ry + 23.0f}, L"+L", false, false, "pt_lvl", selectedCurveFan_, i * 100 + 1); bx += 26.0f;
            drawButton({bx, ry + 1.0f, bx + bw, ry + 23.0f}, L"H+", false, false, "pt_hup", selectedCurveFan_, i); bx += 26.0f;
            drawButton({bx, ry + 1.0f, bx + bw, ry + 23.0f}, L"H-", false, false, "pt_hdn", selectedCurveFan_, i); bx += 26.0f;
            drawButton({bx, ry + 1.0f, btnRight, ry + 23.0f}, L"×", false, false, "del_step", selectedCurveFan_, i);
            ry += 28.0f;
        }
    } else if (activeTab_ == StageTab::Catalog) {
        float fx = mainX + 16.0f;
        drawButton({fx, contentTop, fx + 46.0f, contentTop + 26.0f}, L"All", !filterSeries_.has_value(), false, "flt_series", -1);
        fx += 50.0f;
        const ThinkPadSeries allSer[] = {ThinkPadSeries::X1, ThinkPadSeries::T, ThinkPadSeries::P,
                                         ThinkPadSeries::Z, ThinkPadSeries::L, ThinkPadSeries::E};
        for (int i = 0; i < 6; ++i) {
            bool active = filterSeries_.has_value() && *filterSeries_ == allSer[i];
            drawButton({fx, contentTop, fx + 36.0f, contentTop + 26.0f},
                       ToWide(SeriesToString(allSer[i])), active, false, "flt_series", i);
            fx += 40.0f;
        }
        fx += 14.0f;
        drawButton({fx, contentTop, fx + 64.0f, contentTop + 26.0f}, L"All CPU", !filterArch_.has_value(), false, "flt_arch", -1);
        fx += 68.0f;
        drawButton({fx, contentTop, fx + 58.0f, contentTop + 26.0f}, L"Intel",
                   filterArch_.has_value() && *filterArch_ == CpuArchitecture::IntelCoreUltra, false, "flt_arch", 1);
        fx += 62.0f;
        drawButton({fx, contentTop, fx + 58.0f, contentTop + 26.0f}, L"AMD",
                   filterArch_.has_value() && *filterArch_ == CpuArchitecture::AmdRyzenAI, false, "flt_arch", 3);
        fx += 62.0f;
        drawButton({fx, contentTop, fx + 100.0f, contentTop + 26.0f}, L"Snapdragon X",
                   filterArch_.has_value() && *filterArch_ == CpuArchitecture::SnapdragonX, false, "flt_arch", 4);

        const auto filtered = ModelDatabase::FilterModels(filterSeries_, filterArch_, "");
        float cy = contentTop + 38.0f;
        for (size_t idx = static_cast<size_t>(std::clamp(catalogScroll_, 0, std::max(0, static_cast<int>(filtered.size()) - 1)));
             idx < filtered.size() && cy + 62.0f < stageBottom - 10.0f; ++idx) {
            const auto* m = filtered[idx];
            const bool isCurrent = (m->id == model_.id);
            D2D1_RECT_F rowR{mainX + 16.0f, cy, contentRight, cy + 56.0f};
            FillChamferedPanel(rowR, 7.0f, isCurrent ? brSubtle_ : brWell_, isCurrent ? brCyan_ : brBorder_,
                               isCurrent ? brCyan_ : nullptr);

            std::wstring title = ToWide(m->modelName) + L"  ·  " + ToWide(ArchToString(m->cpuArch));
            std::wstring sub = ToWide(m->generations) + L"  ·  " +
                               std::to_wstring(m->fanCount) + L" Fan(s)" +
                               (m->independentDualFanControl ? L" (Independent 0x31)" : L"") +
                               (m->hasVaporChamber ? L" · Vapor Chamber" : L"") +
                               L" · " + ToWide(EcPortToString(m->ecPortType));
            DrawTextStr(title, D2D1::RectF(mainX + 28.0f, cy + 4.0f, contentRight - 134.0f, cy + 28.0f), fmtUiBold_, brText_);
            DrawTextStr(sub, D2D1::RectF(mainX + 28.0f, cy + 28.0f, contentRight - 134.0f, cy + 50.0f), fmtMonoSmall_, brMuted_);

            drawButton({contentRight - 122.0f, cy + 12.0f, contentRight - 10.0f, cy + 42.0f},
                       isCurrent ? L"Active" : L"Apply Preset", isCurrent, isCurrent,
                       "apply_model", 0, 0, m->id);
            cy += 62.0f;
        }
    } else {
        const float splitX = mainX + (mainW - 32.0f) * 0.46f;
        DrawTextStr(L"SAFETY & SCHEMA VALIDATION", D2D1::RectF(mainX + 16.0f, contentTop, splitX, contentTop + 22.0f),
                    fmtUiBold_, brMuted_);

        float vy = contentTop + 28.0f;
        for (const auto& iss : validation_.issues) {
            if (vy + 54.0f > stageBottom - 10.0f) break;
            D2D1_RECT_F vr{mainX + 16.0f, vy, splitX - 10.0f, vy + 48.0f};
            FillChamferedPanel(vr, 6.0f, brWell_, brBorder_, nullptr);

            ID2D1SolidColorBrush* sBr = brMint_;
            std::wstring prefix = L"[PASS] ";
            if (iss.severity == ValidationSeverity::Error) {
                sBr = brCrimson_;
                prefix = L"[ERR]  ";
            } else if (iss.severity == ValidationSeverity::Warning) {
                sBr = brYellow_;
                prefix = L"[WARN] ";
            }
            DrawTextStr(prefix + ToWide(iss.field + ": " + iss.message),
                        D2D1::RectF(mainX + 24.0f, vy + 2.0f, splitX - 18.0f, vy + 24.0f), fmtUiBold_, sBr);
            DrawTextStr(ToWide(iss.suggestion),
                        D2D1::RectF(mainX + 24.0f, vy + 24.0f, splitX - 18.0f, vy + 44.0f), fmtUi_, brMuted_);
            vy += 54.0f;
        }

        DrawTextStr(L"TPFANCONTROL.INI PREVIEW", D2D1::RectF(splitX + 8.0f, contentTop, contentRight - 118.0f, contentTop + 22.0f),
                    fmtUiBold_, brMuted_);
        drawButton({contentRight - 112.0f, contentTop - 2.0f, contentRight, contentTop + 24.0f},
                   L"Save As .ini", false, true, "export_ini");

        D2D1_RECT_F previewBox{splitX + 8.0f, contentTop + 28.0f, contentRight, stageBottom - 12.0f};
        FillChamferedPanel(previewBox, 6.0f, brWell_, brBorder_, nullptr);

        std::istringstream iss(iniPreview_);
        std::string line;
        int lineNum = 0;
        float py = contentTop + 34.0f;
        while (std::getline(iss, line) && py + 16.0f < stageBottom - 14.0f) {
            if (lineNum++ < iniScroll_) continue;
            DrawTextStr(ToWide(line), D2D1::RectF(splitX + 16.0f, py, contentRight - 8.0f, py + 16.0f),
                        fmtMonoSmall_, brText_);
            py += 16.0f;
        }
    }

    // =========================================================================
    // 4. BOTTOM TELEMETRY SPARKLINE & LOG PERSISTENCE TRAY
    // =========================================================================
    D2D1_RECT_F botCard{12.0f, stageBottom + 10.0f, W - 12.0f, H - 10.0f};
    FillChamferedPanel(botCard, 10.0f, brSurface_, brBorder_, nullptr);

    // Left 270px Sparkline Plot
    const float spX0 = 24.0f;
    const float spY0 = stageBottom + 36.0f;
    const float spX1 = 276.0f;
    const float spY1 = H - 18.0f;
    DrawTextStr(L"THERMAL / RPM TRACE (60 SAMPLES)", D2D1::RectF(spX0, stageBottom + 14.0f, spX1, stageBottom + 34.0f),
                fmtMonoSmall_, brMuted_);
    rt_->FillRectangle(D2D1::RectF(spX0, spY0, spX1, spY1), brWell_);
    rt_->DrawRectangle(D2D1::RectF(spX0, spY0, spX1, spY1), brBorder_, 1.0f);

    if (snap_.tempHistory.size() >= 2) {
        const size_t n = snap_.tempHistory.size();
        for (size_t i = 1; i < n; ++i) {
            const float x0 = spX0 + (static_cast<float>(i - 1) / 59.0f) * (spX1 - spX0);
            const float x1 = spX0 + (static_cast<float>(i) / 59.0f) * (spX1 - spX0);
            const float ty0 = spY1 - std::clamp(static_cast<float>(snap_.tempHistory[i - 1] - 25) / 75.0f, 0.0f, 1.0f) * (spY1 - spY0 - 8.0f) - 4.0f;
            const float ty1 = spY1 - std::clamp(static_cast<float>(snap_.tempHistory[i] - 25) / 75.0f, 0.0f, 1.0f) * (spY1 - spY0 - 8.0f) - 4.0f;
            rt_->DrawLine(D2D1::Point2F(x0, ty0), D2D1::Point2F(x1, ty1), brCrimson_, 1.8f);

            if (i < snap_.fan1RpmHistory.size()) {
                const float denom = static_cast<float>(std::max(1, model_.maxSafeRpm1));
                const float ry0 = spY1 - std::clamp(static_cast<float>(snap_.fan1RpmHistory[i - 1]) / denom, 0.0f, 1.0f) * (spY1 - spY0 - 8.0f) - 4.0f;
                const float ry1 = spY1 - std::clamp(static_cast<float>(snap_.fan1RpmHistory[i]) / denom, 0.0f, 1.0f) * (spY1 - spY0 - 8.0f) - 4.0f;
                rt_->DrawLine(D2D1::Point2F(x0, ry0), D2D1::Point2F(x1, ry1), brCyan_, 1.5f);
            }
            if (model_.fanCount >= 2 && i < snap_.fan2RpmHistory.size()) {
                const int maxR2 = model_.maxSafeRpm2 > 0 ? model_.maxSafeRpm2 : model_.maxSafeRpm1;
                const float denom2 = static_cast<float>(std::max(1, maxR2));
                const float r2y0 = spY1 - std::clamp(static_cast<float>(snap_.fan2RpmHistory[i - 1]) / denom2, 0.0f, 1.0f) * (spY1 - spY0 - 8.0f) - 4.0f;
                const float r2y1 = spY1 - std::clamp(static_cast<float>(snap_.fan2RpmHistory[i]) / denom2, 0.0f, 1.0f) * (spY1 - spY0 - 8.0f) - 4.0f;
                rt_->DrawLine(D2D1::Point2F(x0, r2y0), D2D1::Point2F(x1, r2y1), brYellow_, 1.3f);
            }
        }
    }

    // Right: Status line, Log2File/Log2Csv toggles & Log lines
    const float logLeft = 294.0f;
    DrawTextStr(ToWide(snap_.statusLine), D2D1::RectF(logLeft, stageBottom + 14.0f, W - 220.0f, stageBottom + 36.0f),
                fmtMonoSmall_, brText_);
    drawButton({W - 210.0f, stageBottom + 13.0f, W - 118.0f, stageBottom + 37.0f},
               cfg_.log2File ? L"Log2File: ON" : L"Log2File", cfg_.log2File, false, "toggle_log2file", 0, 0, "", brMint_);
    drawButton({W - 112.0f, stageBottom + 13.0f, W - 20.0f, stageBottom + 37.0f},
               cfg_.log2Csv ? L"Log2Csv: ON" : L"Log2Csv", cfg_.log2Csv, false, "toggle_log2csv", 0, 0, "", brMint_);

    rt_->DrawLine(D2D1::Point2F(logLeft, stageBottom + 40.0f), D2D1::Point2F(W - 20.0f, stageBottom + 40.0f), brBorder_, 1.0f);

    float ly = stageBottom + 46.0f;
    const size_t startLog = snap_.logs.size() > 5 ? snap_.logs.size() - 5 : 0;
    for (size_t i = startLog; i < snap_.logs.size() && ly + 17.0f < H - 14.0f; ++i) {
        DrawTextStr(ToWide(snap_.logs[i]), D2D1::RectF(logLeft, ly, W - 20.0f, ly + 17.0f), fmtMonoSmall_, brMuted_);
        ly += 17.0f;
    }

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        DiscardDeviceResources();
    }
}

int ModernConsoleWindow::MapXToSliderLevel(float x, const D2D1_RECT_F& trackRect) const {
    const float w = std::max(1.0f, trackRect.right - trackRect.left);
    const float norm = std::clamp((x - trackRect.left) / w, 0.0f, 1.0f);
    const size_t idx = static_cast<size_t>(std::round(norm * static_cast<float>(kDiscreteFanStops.size() - 1)));
    return kDiscreteFanStops[std::min(idx, kDiscreteFanStops.size() - 1)];
}

void ModernConsoleWindow::UpdateSliderFromPoint(int fanIndex, float x) {
    const D2D1_RECT_F& track = (fanIndex == 0) ? fan1TrackRect_ : fan2TrackRect_;
    const int lvl = MapXToSliderLevel(x, track);
    if (callbacks_.onSetFanManualLevel) {
        callbacks_.onSetFanManualLevel(fanIndex, lvl);
    }
}

void ModernConsoleWindow::UpdateCurveNodeFromPoint(float x, float y) {
    if (dragNodeIdx_ < 0 || !callbacks_.onEditCurvePoint) return;
    const float chartW = std::max(1.0f, chartRect_.right - chartRect_.left);
    const float chartH = std::max(1.0f, chartRect_.bottom - chartRect_.top);
    const float minT = cfg_.fahrenheit ? 95.0f : 35.0f;
    const float maxT = cfg_.fahrenheit ? 212.0f : 100.0f;

    const float nx = std::clamp((x - chartRect_.left) / chartW, 0.0f, 1.0f);
    const float ny = std::clamp((chartRect_.bottom - 11.0f - y) / std::max(1.0f, chartH - 22.0f), 0.0f, 1.0f);

    const int newTemp = static_cast<int>(std::round(minT + nx * (maxT - minT)));
    const size_t stopIdx = static_cast<size_t>(std::round(ny * static_cast<float>(kDiscreteFanStops.size() - 1)));
    const int newLvl = kDiscreteFanStops[std::min(stopIdx, kDiscreteFanStops.size() - 1)];

    const auto& c = (dragNodeFan_ == 1 && cfg_.dualFanIndependent)
        ? (snap_.smartProfileIndex == 0 ? cfg_.fan2SmartLevels1 : cfg_.fan2SmartLevels2)
        : (snap_.smartProfileIndex == 0 ? cfg_.smartLevels1 : cfg_.smartLevels2);
    if (dragNodeIdx_ < static_cast<int>(c.size())) {
        int loTemp = cfg_.fahrenheit ? 95 : 35;
        int hiTemp = cfg_.fahrenheit ? 210 : 99;
        if (dragNodeIdx_ > 0) loTemp = std::max(loTemp, c[static_cast<size_t>(dragNodeIdx_ - 1)].tempC + 1);
        if (dragNodeIdx_ + 1 < static_cast<int>(c.size())) hiTemp = std::min(hiTemp, c[static_cast<size_t>(dragNodeIdx_ + 1)].tempC - 1);
        SmartLevelPoint pt = c[static_cast<size_t>(dragNodeIdx_)];
        pt.tempC = std::clamp(newTemp, loTemp, std::max(loTemp, hiTemp));
        pt.fanLevel = newLvl;
        callbacks_.onEditCurvePoint(dragNodeFan_, dragNodeIdx_, pt);
    }
}

void ModernConsoleWindow::OnPointerDown(float x, float y) {
    // Prioritize curve node drag when in Curves tab
    if (activeTab_ == StageTab::Curves) {
        for (size_t i = 0; i < curveNodes_.size(); ++i) {
            const auto& nd = curveNodes_[i];
            const float dx = x - nd.cx;
            const float dy = y - nd.cy;
            if ((dx * dx + dy * dy) <= 100.0f) {
                dragTarget_ = DragTarget::CurveNode;
                dragNodeFan_ = nd.fanIndex;
                dragNodeIdx_ = nd.pointIdx;
                SetCapture(hwnd_);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
        }
    }

    for (const auto& h : hitRects_) {
        if (x >= h.rect.left && x <= h.rect.right && y >= h.rect.top && y <= h.rect.bottom) {
            if (h.action == "slider_fan1") {
                dragTarget_ = DragTarget::Fan1Slider;
                SetCapture(hwnd_);
                UpdateSliderFromPoint(0, x);
                return;
            }
            if (h.action == "slider_fan2") {
                dragTarget_ = DragTarget::Fan2Slider;
                SetCapture(hwnd_);
                UpdateSliderFromPoint(1, x);
                return;
            }
            if (h.action == "mode" && callbacks_.onSetMode) {
                callbacks_.onSetMode(static_cast<FanMode>(h.arg1));
            } else if (h.action == "smart" && callbacks_.onSetSmartProfile) {
                callbacks_.onSetSmartProfile(h.arg1);
            } else if (h.action == "toggle_unit" && callbacks_.onSetFahrenheit) {
                callbacks_.onSetFahrenheit(!cfg_.fahrenheit);
            } else if (h.action == "toggle_classic" && callbacks_.onToggleUiStyle) {
                callbacks_.onToggleUiStyle();
            } else if (h.action == "export_ini" && callbacks_.onExportIni) {
                callbacks_.onExportIni();
            } else if (h.action == "toggle_link" && callbacks_.onSetManualFansLinked) {
                callbacks_.onSetManualFansLinked(!snap_.manualFansLinked);
            } else if (h.action == "show_all" && callbacks_.onSetShowAll) {
                callbacks_.onSetShowAll(h.arg1 != 0);
            } else if (h.action == "toggle_ignore" && callbacks_.onToggleIgnoreSensor) {
                callbacks_.onToggleIgnoreSensor(h.strArg);
            } else if (h.action == "toggle_log2file" && callbacks_.onSetLog2File) {
                callbacks_.onSetLog2File(!cfg_.log2File);
            } else if (h.action == "toggle_log2csv" && callbacks_.onSetLog2Csv) {
                callbacks_.onSetLog2Csv(!cfg_.log2Csv);
            } else if (h.action == "tab") {
                activeTab_ = static_cast<StageTab>(h.arg1);
                InvalidateRect(hwnd_, nullptr, FALSE);
            } else if (h.action == "preset_prof" && callbacks_.onApplyModelPreset) {
                callbacks_.onApplyModelPreset(model_.id, static_cast<ThermalProfileKind>(h.arg1));
            } else if (h.action == "toggle_dual" && callbacks_.onToggleDualFanIndependent) {
                callbacks_.onToggleDualFanIndependent(!cfg_.dualFanIndependent);
            } else if (h.action == "sel_fan") {
                selectedCurveFan_ = h.arg1;
                InvalidateRect(hwnd_, nullptr, FALSE);
            } else if (h.action == "add_step" && callbacks_.onAddCurvePoint) {
                callbacks_.onAddCurvePoint(h.arg1);
            } else if (h.action == "del_step" && callbacks_.onRemoveCurvePoint) {
                callbacks_.onRemoveCurvePoint(h.arg1, h.arg2);
            } else if ((h.action == "pt_temp" || h.action == "pt_lvl" || h.action == "pt_hup" || h.action == "pt_hdn") &&
                       callbacks_.onEditCurvePoint) {
                const auto& c = (h.arg1 == 1 && cfg_.dualFanIndependent)
                    ? (snap_.smartProfileIndex == 0 ? cfg_.fan2SmartLevels1 : cfg_.fan2SmartLevels2)
                    : (snap_.smartProfileIndex == 0 ? cfg_.smartLevels1 : cfg_.smartLevels2);
                int idx = h.arg2;
                int delta = 0;
                if (h.action == "pt_temp" || h.action == "pt_lvl") {
                    idx = (h.arg2 >= 0) ? (h.arg2 / 100) : ((-h.arg2 + 99) / 100);
                    delta = (h.arg2 >= 0) ? 1 : -1;
                }
                if (idx >= 0 && idx < static_cast<int>(c.size())) {
                    SmartLevelPoint pt = c[static_cast<size_t>(idx)];
                    if (h.action == "pt_temp") {
                        pt.tempC += delta;
                    } else if (h.action == "pt_lvl") {
                        pt.fanLevel = StepDiscreteFanStop(pt.fanLevel, delta);
                    } else if (h.action == "pt_hup") {
                        pt.hystUp = (pt.hystUp + 1) % 6;
                    } else if (h.action == "pt_hdn") {
                        pt.hystDown = (pt.hystDown + 1) % 6;
                    }
                    callbacks_.onEditCurvePoint(h.arg1, idx, pt);
                }
            } else if (h.action == "flt_series") {
                filterSeries_ = (h.arg1 < 0) ? std::nullopt : std::optional<ThinkPadSeries>(static_cast<ThinkPadSeries>(h.arg1));
                catalogScroll_ = 0;
                InvalidateRect(hwnd_, nullptr, FALSE);
            } else if (h.action == "flt_arch") {
                filterArch_ = (h.arg1 < 0) ? std::nullopt : std::optional<CpuArchitecture>(static_cast<CpuArchitecture>(h.arg1));
                catalogScroll_ = 0;
                InvalidateRect(hwnd_, nullptr, FALSE);
            } else if (h.action == "apply_model" && callbacks_.onApplyModelPreset) {
                callbacks_.onApplyModelPreset(h.strArg, cfg_.thermalProfile);
            }
            break;
        }
    }
}

void ModernConsoleWindow::OnPointerMove(float x, float y) {
    if (dragTarget_ == DragTarget::Fan1Slider) {
        UpdateSliderFromPoint(0, x);
        return;
    }
    if (dragTarget_ == DragTarget::Fan2Slider) {
        UpdateSliderFromPoint(1, x);
        return;
    }
    if (dragTarget_ == DragTarget::CurveNode) {
        UpdateCurveNodeFromPoint(x, y);
        return;
    }

    int nextNodeHover = -1;
    if (activeTab_ == StageTab::Curves) {
        for (size_t i = 0; i < curveNodes_.size(); ++i) {
            const float dx = x - curveNodes_[i].cx;
            const float dy = y - curveNodes_[i].cy;
            if ((dx * dx + dy * dy) <= 100.0f) {
                nextNodeHover = static_cast<int>(i);
                break;
            }
        }
    }

    int nextHitHover = -1;
    if (nextNodeHover < 0) {
        for (size_t i = 0; i < hitRects_.size(); ++i) {
            const auto& r = hitRects_[i].rect;
            if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom) {
                nextHitHover = static_cast<int>(i);
                break;
            }
        }
    }

    if (nextNodeHover != hoverNodeIdx_ || nextHitHover != hoverHitIdx_) {
        hoverNodeIdx_ = nextNodeHover;
        hoverHitIdx_ = nextHitHover;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void ModernConsoleWindow::OnPointerUp(float /*x*/, float /*y*/) {
    if (dragTarget_ != DragTarget::None) {
        dragTarget_ = DragTarget::None;
        dragNodeIdx_ = -1;
        ReleaseCapture();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void ModernConsoleWindow::OnWheel(int delta) {
    const int step = (delta > 0) ? -1 : 1;
    if (activeTab_ == StageTab::Catalog) {
        catalogScroll_ = std::max(0, catalogScroll_ + step);
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if (activeTab_ == StageTab::IniValidator) {
        iniScroll_ = std::max(0, iniScroll_ + step * 3);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void ModernConsoleWindow::OnKeyDown(WPARAM vk) {
    if (vk == '1') { activeTab_ = StageTab::Curves; InvalidateRect(hwnd_, nullptr, FALSE); }
    else if (vk == '2') { activeTab_ = StageTab::Catalog; InvalidateRect(hwnd_, nullptr, FALSE); }
    else if (vk == '3') { activeTab_ = StageTab::IniValidator; InvalidateRect(hwnd_, nullptr, FALSE); }
    else if (vk == 'U' && callbacks_.onSetFahrenheit) { callbacks_.onSetFahrenheit(!cfg_.fahrenheit); }
    else if (vk == 'C' && callbacks_.onToggleUiStyle) { callbacks_.onToggleUiStyle(); }
}

LRESULT CALLBACK ModernConsoleWindow::WndProcStatic(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ModernConsoleWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<ModernConsoleWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<ModernConsoleWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT ModernConsoleWindow::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    const float dpiScale = 96.0f / static_cast<float>(std::max<UINT>(96, GetDpiForWindow(hwnd_)));
    switch (msg) {
        case WM_PAINT:
        case WM_DISPLAYCHANGE: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            Render();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_SIZE:
            if (rt_) {
                rt_->Resize(D2D1::SizeU(LOWORD(lp), HIWORD(lp)));
            }
            return 0;
        case WM_DPICHANGED: {
            if (rt_) {
                const float newDpi = static_cast<float>(std::max<UINT>(96, HIWORD(wp)));
                rt_->SetDpi(newDpi, newDpi);
            }
            const auto* suggested = reinterpret_cast<const RECT*>(lp);
            if (suggested) {
                SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left,
                             suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN:
            SetFocus(hwnd_);
            OnPointerDown(static_cast<float>(static_cast<short>(LOWORD(lp))) * dpiScale,
                          static_cast<float>(static_cast<short>(HIWORD(lp))) * dpiScale);
            return 0;
        case WM_MOUSEMOVE: {
            if (!mouseTracked_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                mouseTracked_ = true;
            }
            OnPointerMove(static_cast<float>(static_cast<short>(LOWORD(lp))) * dpiScale,
                          static_cast<float>(static_cast<short>(HIWORD(lp))) * dpiScale);
            return 0;
        }
        case WM_LBUTTONUP:
            OnPointerUp(static_cast<float>(static_cast<short>(LOWORD(lp))) * dpiScale,
                        static_cast<float>(static_cast<short>(HIWORD(lp))) * dpiScale);
            return 0;
        case WM_CAPTURECHANGED:
            dragTarget_ = DragTarget::None;
            dragNodeIdx_ = -1;
            return 0;
        case WM_MOUSELEAVE:
            mouseTracked_ = false;
            hoverHitIdx_ = -1;
            hoverNodeIdx_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            if (mmi) {
                const float invScale = static_cast<float>(std::max<UINT>(96, GetDpiForWindow(hwnd_))) / 96.0f;
                mmi->ptMinTrackSize.x = static_cast<LONG>(1080.0f * invScale);
                mmi->ptMinTrackSize.y = static_cast<LONG>(700.0f * invScale);
            }
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                if (hoverNodeIdx_ >= 0 || dragTarget_ == DragTarget::CurveNode) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                    return TRUE;
                }
                if (dragTarget_ == DragTarget::Fan1Slider || dragTarget_ == DragTarget::Fan2Slider ||
                    (hoverHitIdx_ >= 0 && hitRects_[static_cast<size_t>(hoverHitIdx_)].useSizeCursor)) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                    return TRUE;
                }
                if (hoverHitIdx_ >= 0) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            break;
        case WM_MOUSEWHEEL:
            OnWheel(GET_WHEEL_DELTA_WPARAM(wp));
            return 0;
        case WM_KEYDOWN:
            OnKeyDown(wp);
            return 0;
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
