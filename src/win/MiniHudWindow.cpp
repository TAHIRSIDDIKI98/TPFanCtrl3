#include "MiniHudWindow.hpp"
#include "../../res/resource.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef _WIN32
#include <dwmapi.h>
#endif

// d2d1.h declares ID2D1RenderTarget::DrawText, which winuser.h's DrawText macro renames to
// DrawTextW while UNICODE is defined (always the case for this project), so call it as such.

namespace tpfan {

MiniHudWindow::~MiniHudWindow() {
#ifdef _WIN32
    if (hwnd_ && animRunning_) {
        KillTimer(hwnd_, kAnimTimerId);
        animRunning_ = false;
    }
    DiscardDeviceResources();
    if (roundStroke_) roundStroke_->Release();
    if (fmtUiBold_) fmtUiBold_->Release();
    if (fmtMono_) fmtMono_->Release();
    if (fmtMonoSmall_) fmtMonoSmall_->Release();
    if (fmtTemp_) fmtTemp_->Release();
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

D2D1_POINT_2F PolarPt(D2D1_POINT_2F c, float r, float degFromTop) {
    const float rad = (degFromTop - 90.0f) * kPi / 180.0f;
    return D2D1::Point2F(c.x + r * std::cos(rad), c.y + r * std::sin(rad));
}

} // namespace

bool MiniHudWindow::Create(HINSTANCE hInstance, WindowCallbacks callbacks) {
    hInstance_ = hInstance;
    callbacks_ = std::move(callbacks);

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory_))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(&dwFactory_)))) {
        return false;
    }

    D2D1_STROKE_STYLE_PROPERTIES strokeProps = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND);
    d2dFactory_->CreateStrokeStyle(&strokeProps, nullptr, 0, &roundStroke_);

    dwFactory_->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 10.5f, L"en-us", &fmtUiBold_);
    dwFactory_->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_BOLD,
                                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", &fmtMono_);
    dwFactory_->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
                                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 9.5f, L"en-us", &fmtMonoSmall_);
    dwFactory_->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_BOLD,
                                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 24.0f, L"en-us", &fmtTemp_);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProcStatic;
    wc.hInstance = hInstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance_, MAKEINTRESOURCEW(IDI_APP_MAIN));
    wc.lpszClassName = L"TPFanCtrl3MiniHudWnd";
    RegisterClassExW(&wc);

    const RECT wa = []() {
        RECT r{0, 0, 1280, 720};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0);
        return r;
    }();
    const int xPos = std::max<int>(wa.left + 20, wa.right - 424);
    const int yPos = std::max<int>(wa.top + 20, wa.bottom - 142);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        wc.lpszClassName,
        L"TPFanCtrl3 Mini-HUD",
        WS_POPUP,
        xPos, yPos, 404, 118,
        nullptr, nullptr, hInstance_, this);
    if (!hwnd_) return false;

    const UINT dpi = std::max<UINT>(96, GetDpiForWindow(hwnd_));
    if (dpi != 96) {
        const int scaledW = MulDiv(404, static_cast<int>(dpi), 96);
        const int scaledH = MulDiv(118, static_cast<int>(dpi), 96);
        SetWindowPos(hwnd_, nullptr,
                     std::max<int>(wa.left + 16, wa.right - scaledW - 18),
                     std::max<int>(wa.top + 16, wa.bottom - scaledH - 18),
                     scaledW, scaledH, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(hwnd_, 20, &darkMode, sizeof(darkMode));
    return true;
}

void MiniHudWindow::Show(bool visible) {
    if (!hwnd_) return;
    ShowWindow(hwnd_, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    if (visible) {
        if (!animRunning_) {
            SetTimer(hwnd_, kAnimTimerId, 16, nullptr);
            animRunning_ = true;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else if (animRunning_) {
        KillTimer(hwnd_, kAnimTimerId);
        animRunning_ = false;
    }
}

void MiniHudWindow::SyncFromState(
    const TelemetrySnapshot& snap,
    const AppConfig& cfg,
    const ThinkPadModelProfile& model) {
    snap_ = snap;
    cfg_ = cfg;
    model_ = model;
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

bool MiniHudWindow::CreateDeviceResources() {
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
    rt_->CreateSolidColorBrush(HexColor(0x0E121A), &brSurface_);
    rt_->CreateSolidColorBrush(HexColor(0x151B26), &brSubtle_);
    rt_->CreateSolidColorBrush(HexColor(0x1D2636), &brHover_);
    rt_->CreateSolidColorBrush(HexColor(0x1F2B3D), &brBorder_);
    rt_->CreateSolidColorBrush(HexColor(0xF1F5F9), &brText_);
    rt_->CreateSolidColorBrush(HexColor(0x8A9BB0), &brMuted_);
    rt_->CreateSolidColorBrush(HexColor(0x00F0FF), &brCyan_);
    rt_->CreateSolidColorBrush(HexColor(0x00F0FF, 0.25f), &brCyanGlow_);
    rt_->CreateSolidColorBrush(HexColor(0xFCEE0A), &brYellow_);
    rt_->CreateSolidColorBrush(HexColor(0xFCEE0A, 0.25f), &brYellowGlow_);
    rt_->CreateSolidColorBrush(HexColor(0xFF2A3C), &brCrimson_);
    rt_->CreateSolidColorBrush(HexColor(0xFF2A3C, 0.28f), &brCrimsonGlow_);
    rt_->CreateSolidColorBrush(HexColor(0x00FF9F), &brMint_);
    return true;
}

void MiniHudWindow::DiscardDeviceResources() {
    auto rel = [](auto*& p) {
        if (p) {
            p->Release();
            p = nullptr;
        }
    };
    rel(brBg_);
    rel(brSurface_);
    rel(brSubtle_);
    rel(brHover_);
    rel(brBorder_);
    rel(brText_);
    rel(brMuted_);
    rel(brCyan_);
    rel(brCyanGlow_);
    rel(brYellow_);
    rel(brYellowGlow_);
    rel(brCrimson_);
    rel(brCrimsonGlow_);
    rel(brMint_);
    rel(rt_);
}

void MiniHudWindow::StepAnimation() {
    bool dirty = snap_.overheatAlert || snap_.emergencyActive;

    const float target1 = static_cast<float>(snap_.fan1Rpm);
    const float target2 = static_cast<float>(snap_.fan2Rpm);
    if (std::fabs(target1 - animFan1Rpm_) >= 3.0f) {
        animFan1Rpm_ += (target1 - animFan1Rpm_) * 0.20f;
        dirty = true;
    } else if (animFan1Rpm_ != target1) {
        animFan1Rpm_ = target1;
        dirty = true;
    }

    if (std::fabs(target2 - animFan2Rpm_) >= 3.0f) {
        animFan2Rpm_ += (target2 - animFan2Rpm_) * 0.20f;
        dirty = true;
    } else if (animFan2Rpm_ != target2) {
        animFan2Rpm_ = target2;
        dirty = true;
    }

    if (snap_.overheatAlert || snap_.emergencyActive) {
        pulsePhase_ += 0.14f;
        if (pulsePhase_ > 2.0f * kPi) pulsePhase_ -= 2.0f * kPi;
    } else {
        pulsePhase_ = 0.0f;
    }

    if (dirty && hwnd_ && IsWindowVisible(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MiniHudWindow::DrawMiniArc(
    D2D1_POINT_2F center,
    float radius,
    float rpm,
    int maxRpm,
    const std::wstring& label,
    ID2D1SolidColorBrush* accent,
    bool enabled) {
    const float startDeg = -120.0f;
    const float sweepDeg = 240.0f;

    auto drawArcSpan = [&](float deg0, float deg1, ID2D1Brush* br, float width) {
        if (!d2dFactory_ || deg1 <= deg0 + 0.5f) return;
        ID2D1PathGeometry* geo = nullptr;
        if (SUCCEEDED(d2dFactory_->CreatePathGeometry(&geo))) {
            ID2D1GeometrySink* sink = nullptr;
            if (SUCCEEDED(geo->Open(&sink))) {
                const auto p0 = PolarPt(center, radius, deg0);
                const auto p1 = PolarPt(center, radius, deg1);
                sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
                D2D1_ARC_SEGMENT arc{};
                arc.point = p1;
                arc.size = D2D1::SizeF(radius, radius);
                arc.sweepDirection = D2D1_SWEEP_DIRECTION_CLOCKWISE;
                arc.arcSize = ((deg1 - deg0) > 180.0f) ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL;
                sink->AddArc(&arc);
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
                sink->Close();
                sink->Release();
            }
            rt_->DrawGeometry(geo, br, width, roundStroke_);
            geo->Release();
        }
    };

    drawArcSpan(startDeg, startDeg + sweepDeg, brBorder_, 3.5f);
    const float ratio = (enabled && maxRpm > 0) ? std::clamp(rpm / static_cast<float>(maxRpm), 0.0f, 1.0f) : 0.0f;
    if (enabled && ratio > 0.01f) {
        const bool redline = (ratio >= 0.85f);
        ID2D1SolidColorBrush* core = redline ? brCrimson_ : accent;
        ID2D1SolidColorBrush* glow = redline ? brCrimsonGlow_ : ((accent == brYellow_) ? brYellowGlow_ : brCyanGlow_);
        drawArcSpan(startDeg, startDeg + sweepDeg * ratio, glow, 7.5f);
        drawArcSpan(startDeg, startDeg + sweepDeg * ratio, core, 2.8f);
    }

    auto drawTxt = [&](const std::wstring& t, D2D1_RECT_F r, IDWriteTextFormat* f, ID2D1SolidColorBrush* b) {
        f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt_->DrawTextW(t.c_str(), static_cast<UINT32>(t.size()), f, r, b);
    };

    drawTxt(label, D2D1::RectF(center.x - 32.0f, center.y - 22.0f, center.x + 32.0f, center.y - 8.0f),
            fmtMonoSmall_, enabled ? accent : brMuted_);
    drawTxt(enabled ? std::to_wstring(static_cast<int>(std::round(rpm))) : L"—",
            D2D1::RectF(center.x - 32.0f, center.y - 6.0f, center.x + 32.0f, center.y + 12.0f),
            fmtMono_, enabled ? brText_ : brMuted_);
    drawTxt(L"RPM", D2D1::RectF(center.x - 32.0f, center.y + 12.0f, center.x + 32.0f, center.y + 24.0f),
            fmtMonoSmall_, brMuted_);
}

void MiniHudWindow::Render() {
    if (!CreateDeviceResources()) return;
    hitRects_.clear();

    const D2D1_SIZE_F sz = rt_->GetSize();
    const float W = sz.width;
    const float H = sz.height;

    rt_->BeginDraw();
    rt_->Clear(HexColor(0x07080D));

    // Chamfered outer frame with overheat / emergency pulse
    const bool alertState = snap_.overheatAlert || snap_.emergencyActive;
    ID2D1SolidColorBrush* frameAccent = alertState ? brCrimson_ : brCyan_;
    if (d2dFactory_) {
        ID2D1PathGeometry* geo = nullptr;
        if (SUCCEEDED(d2dFactory_->CreatePathGeometry(&geo))) {
            ID2D1GeometrySink* sink = nullptr;
            if (SUCCEEDED(geo->Open(&sink))) {
                const float c = 10.0f;
                sink->BeginFigure(D2D1::Point2F(c, 1.0f), D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine(D2D1::Point2F(W - 1.0f, 1.0f));
                sink->AddLine(D2D1::Point2F(W - 1.0f, H - c));
                sink->AddLine(D2D1::Point2F(W - c, H - 1.0f));
                sink->AddLine(D2D1::Point2F(1.0f, H - 1.0f));
                sink->AddLine(D2D1::Point2F(1.0f, c));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                sink->Release();
            }
            rt_->FillGeometry(geo, brSurface_);
            if (alertState) {
                const float alpha = 0.25f + 0.25f * std::sin(pulsePhase_);
                brCrimsonGlow_->SetOpacity(alpha * 2.5f);
                rt_->DrawGeometry(geo, brCrimsonGlow_, 4.0f);
                brCrimsonGlow_->SetOpacity(0.28f);
            }
            rt_->DrawGeometry(geo, frameAccent, 1.4f);
            geo->Release();
        }
    }

    auto drawTxt = [&](const std::wstring& t, D2D1_RECT_F r, IDWriteTextFormat* f, ID2D1SolidColorBrush* b,
                       DWRITE_TEXT_ALIGNMENT al = DWRITE_TEXT_ALIGNMENT_LEADING) {
        f->SetTextAlignment(al);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt_->DrawTextW(t.c_str(), static_cast<UINT32>(t.size()), f, r, b);
    };

    // Left Zone: Peak Temperature & Power State
    const int dispTemp = cfg_.fahrenheit ? (snap_.maxTempC * 9 / 5 + 32) : snap_.maxTempC;
    const wchar_t* uStr = cfg_.fahrenheit ? L"°F" : L"°C";
    ID2D1SolidColorBrush* tempBr = alertState ? brCrimson_
        : ((snap_.maxTempC >= 72) ? brYellow_ : ((snap_.maxTempC >= 58) ? brCyan_ : brMint_));
    const wchar_t* topTag = snap_.fanHardwareFailure ? L"FAN FAULT"
        : (snap_.overheatAlert ? L"OVERHEAT" : (snap_.onAcPower ? L"AC · PEAK" : L"BAT · PEAK"));
    drawTxt(topTag,
            D2D1::RectF(14.0f, 10.0f, 104.0f, 26.0f), fmtMonoSmall_, alertState ? brCrimson_ : brMuted_);
    drawTxt(std::to_wstring(dispTemp) + uStr, D2D1::RectF(14.0f, 28.0f, 104.0f, 64.0f), fmtTemp_, tempBr);
    drawTxt(ToWide(ThermalProfileToString(cfg_.thermalProfile)),
            D2D1::RectF(14.0f, 70.0f, 104.0f, 88.0f), fmtMonoSmall_, brText_);
    drawTxt(snap_.sandboxActive ? L"SANDBOX" : (snap_.onAcPower ? L"MAINS" : L"BATTERY"),
            D2D1::RectF(14.0f, 90.0f, 104.0f, 106.0f), fmtMonoSmall_, snap_.sandboxActive ? brYellow_ : brMint_);

    // Middle Zone: Dual 60fps Mini Radial Tachometers
    DrawMiniArc({146.0f, 58.0f}, 30.0f, animFan1Rpm_, model_.maxSafeRpm1, L"FAN 1", brCyan_, true);
    DrawMiniArc({224.0f, 58.0f}, 30.0f, animFan2Rpm_,
                model_.maxSafeRpm2 > 0 ? model_.maxSafeRpm2 : model_.maxSafeRpm1,
                L"FAN 2", brYellow_, model_.fanCount >= 2);

    // Right Zone: Mode Controls & Expand
    auto drawBtn = [&](D2D1_RECT_F r, const std::wstring& lbl, bool active, bool primary,
                       const std::string& act, int arg1 = 0) {
        const int idx = static_cast<int>(hitRects_.size());
        const bool hov = (idx == hoverHitIdx_);
        rt_->FillRectangle(r, primary ? brCrimson_ : (active ? brSubtle_ : (hov ? brHover_ : brBg_)));
        rt_->DrawRectangle(r, primary ? brCrimson_ : (active ? brCyan_ : brBorder_), 1.0f);
        drawTxt(lbl, r, fmtUiBold_, primary ? brText_ : (active ? brCyan_ : brText_), DWRITE_TEXT_ALIGNMENT_CENTER);
        hitRects_.push_back({r, act, arg1});
    };

    const float bx = 272.0f;
    drawBtn({bx, 12.0f, bx + 56.0f, 36.0f}, L"BIOS", snap_.currentMode == FanMode::Bios, false, "mode", 1);
    drawBtn({bx + 62.0f, 12.0f, W - 12.0f, 36.0f}, L"SM 1",
            snap_.currentMode == FanMode::Smart && snap_.smartProfileIndex == 0, false, "smart", 0);
    drawBtn({bx, 42.0f, bx + 56.0f, 66.0f}, L"SM 2",
            snap_.currentMode == FanMode::Smart && snap_.smartProfileIndex == 1, false, "smart", 1);
    drawBtn({bx + 62.0f, 42.0f, W - 12.0f, 66.0f}, L"MAN", snap_.currentMode == FanMode::Manual, false, "mode", 3);
    drawBtn({bx, 74.0f, bx + 78.0f, 104.0f}, L"Expand", false, true, "expand", 0);
    drawBtn({bx + 84.0f, 74.0f, W - 12.0f, 104.0f}, L"Hide", false, false, "hide", 0);

    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        DiscardDeviceResources();
    }
}

LRESULT CALLBACK MiniHudWindow::WndProcStatic(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MiniHudWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<MiniHudWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MiniHudWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT MiniHudWindow::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    const float dpiScale = 96.0f / static_cast<float>(std::max<UINT>(96, GetDpiForWindow(hwnd_)));
    switch (msg) {
        case WM_TIMER:
            if (wp == kAnimTimerId && IsWindowVisible(hwnd_)) {
                StepAnimation();
            }
            return 0;
        case WM_PAINT:
        case WM_DISPLAYCHANGE: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd_, &ps);
            Render();
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_SIZE:
            if (rt_) rt_->Resize(D2D1::SizeU(LOWORD(lp), HIWORD(lp)));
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
        case WM_LBUTTONDOWN: {
            const float x = static_cast<float>(static_cast<short>(LOWORD(lp))) * dpiScale;
            const float y = static_cast<float>(static_cast<short>(HIWORD(lp))) * dpiScale;
            for (const auto& h : hitRects_) {
                if (x >= h.rect.left && x <= h.rect.right && y >= h.rect.top && y <= h.rect.bottom) {
                    if (h.action == "mode" && callbacks_.onSetMode) {
                        callbacks_.onSetMode(static_cast<FanMode>(h.arg1));
                    } else if (h.action == "smart" && callbacks_.onSetSmartProfile) {
                        callbacks_.onSetSmartProfile(h.arg1);
                    } else if (h.action == "expand" && callbacks_.onToggleMiniHud) {
                        callbacks_.onToggleMiniHud();
                    } else if (h.action == "hide" && callbacks_.onMinimizeToTray) {
                        callbacks_.onMinimizeToTray();
                    }
                    return 0;
                }
            }
            ReleaseCapture();
            SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!mouseTracked_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                mouseTracked_ = true;
            }
            const float x = static_cast<float>(static_cast<short>(LOWORD(lp))) * dpiScale;
            const float y = static_cast<float>(static_cast<short>(HIWORD(lp))) * dpiScale;
            int nextHover = -1;
            for (size_t i = 0; i < hitRects_.size(); ++i) {
                const auto& r = hitRects_[i].rect;
                if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom) {
                    nextHover = static_cast<int>(i);
                    break;
                }
            }
            if (nextHover != hoverHitIdx_) {
                hoverHitIdx_ = nextHover;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            mouseTracked_ = false;
            hoverHitIdx_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && hoverHitIdx_ >= 0) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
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
