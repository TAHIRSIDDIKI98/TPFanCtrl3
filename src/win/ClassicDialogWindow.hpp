#pragma once

#include "../core/Types.hpp"
#include <functional>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace tpfan {

struct WindowCallbacks {
    std::function<void(FanMode)> onSetMode;
    std::function<void(int)> onSetSmartProfile;
    std::function<void(int)> onSetManualLevel;
    std::function<void(int fanIndex, int level)> onSetFanManualLevel;
    std::function<void(bool linked)> onSetManualFansLinked;
    std::function<void(bool)> onSetShowAll;
    std::function<void(const std::string& sensorName)> onToggleIgnoreSensor;
    std::function<void(int sensorIdx, int delta)> onAdjustSensorOffset;
    std::function<void()> onResetPeaks;
    std::function<void(bool enabled)> onSetAutoPowerSwitch;
    std::function<void()> onToggleMiniHud;
    std::function<void(bool enabled)> onToggleDryRunSandbox;
    std::function<void(int cpuPct, int gpuPct, int ambientC)> onSetSandboxWorkload;
    std::function<void()> onInjectEcReadError;
    std::function<void()> onToggleSimFanStall;
    std::function<void(bool fahrenheit)> onSetFahrenheit;
    std::function<void(bool enabled)> onSetLog2File;
    std::function<void(bool enabled)> onSetLog2Csv;
    std::function<void()> onToggleUiStyle;
    std::function<void()> onExportIni;
    std::function<void(const std::string& modelId, ThermalProfileKind)> onApplyModelPreset;
    std::function<void(bool independent)> onToggleDualFanIndependent;
    std::function<void(int fanIndex, int pointIdx, SmartLevelPoint updated)> onEditCurvePoint;
    std::function<void(int fanIndex)> onAddCurvePoint;
    std::function<void(int fanIndex, int pointIdx)> onRemoveCurvePoint;
    std::function<void()> onMinimizeToTray;
    std::function<void()> onRequestExit;
    std::function<void(const std::vector<std::string>&)> onFlushFrameBudgetLogs;
};

class ClassicDialogWindow {
public:
    ClassicDialogWindow() = default;
    ~ClassicDialogWindow();

#ifdef _WIN32
    bool Create(HINSTANCE hInstance, WindowCallbacks callbacks, bool stayOnTop, bool slim);
    void Show(bool visible);
    void SyncFromState(const TelemetrySnapshot& snap, const AppConfig& cfg, const ThinkPadModelProfile& model);
    HWND Hwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK WndProcStatic(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);
    void BuildControls();

    HWND hwnd_ = nullptr;
    HINSTANCE hInstance_ = nullptr;
    HFONT uiFont_ = nullptr;
    HFONT monoFont_ = nullptr;
    WindowCallbacks callbacks_;
    bool slim_ = false;
    bool updating_ = false;
#endif
};

} // namespace tpfan
