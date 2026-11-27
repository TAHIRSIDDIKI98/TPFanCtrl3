#include "IniConfig.hpp"
#include "ModelDatabase.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <ranges>
#include <sstream>

namespace tpfan {

namespace {

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

std::string ToLower(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::vector<int> ParseIntList(const std::string& s) {
    std::vector<int> out;
    std::istringstream iss(s);
    int v = 0;
    while (iss >> v) {
        out.push_back(v);
    }
    return out;
}

SmartLevelPoint ParseLevelLine(const std::string& val) {
    auto nums = ParseIntList(val);
    SmartLevelPoint pt;
    if (!nums.empty()) pt.tempC = nums[0];
    if (nums.size() >= 2) pt.fanLevel = nums[1];
    if (nums.size() >= 3) pt.hystUp = nums[2];
    if (nums.size() >= 4) pt.hystDown = nums[3];
    return pt;
}

bool IsValidFanLevel(int lvl) {
    return (lvl >= 0 && lvl <= 7) || lvl == 64 || lvl == 128;
}

void ValidateCurve(
    const std::vector<SmartLevelPoint>& curve,
    const std::string& curveName,
    bool lev64Norm,
    bool fahrenheit,
    ValidationReport& report) {
    if (curve.empty()) {
        report.issues.push_back({
            ValidationSeverity::Error,
            "CURVE_EMPTY",
            curveName,
            curveName + " has no temperature breakpoints.",
            "Add at least two Level= steps (e.g. off threshold and cooling ramp)."
        });
        report.errorCount++;
        return;
    }

    int prevTemp = -999;
    bool hasZeroOff = false;
    bool hasBiosFallback = false;

    for (size_t i = 0; i < curve.size(); ++i) {
        const auto& pt = curve[i];
        if (pt.fanLevel == 0) hasZeroOff = true;
        if (pt.fanLevel == 128) hasBiosFallback = true;

        if (!IsValidFanLevel(pt.fanLevel)) {
            report.issues.push_back({
                ValidationSeverity::Error,
                "INVALID_FAN_LEVEL",
                curveName,
                curveName + " step " + std::to_string(i + 1) + " uses unsupported fan level " + std::to_string(pt.fanLevel) + ".",
                "Use standard EC levels 0-7, 64 (full/emergency), or 128 (0x80 BIOS control)."
            });
            report.errorCount++;
        }

        if (pt.tempC <= prevTemp) {
            report.issues.push_back({
                ValidationSeverity::Error,
                "NON_MONOTONIC_TEMP",
                curveName,
                curveName + " temperatures must strictly increase (step " + std::to_string(i + 1) + " is " + std::to_string(pt.tempC) + ").",
                "Sort all Level= entries in ascending temperature order."
            });
            report.errorCount++;
        }
        prevTemp = pt.tempC;

        if (pt.fanLevel == 64 && !lev64Norm) {
            report.issues.push_back({
                ValidationSeverity::Warning,
                "LEV64_PULSING_RISK",
                "Lev64Norm",
                curveName + " uses Level 64 while Lev64Norm=0, which can cause rapid fan pulsing.",
                "Set Lev64Norm=1 so Level 64 uses hysteresis down to the previous step."
            });
            report.warningCount++;
        }

        if (pt.hystUp < 0 || pt.hystDown < 0) {
            report.issues.push_back({
                ValidationSeverity::Error,
                "NEGATIVE_HYSTERESIS",
                curveName,
                curveName + " step " + std::to_string(i + 1) + " has negative hysteresis.",
                "Set hystUp and hystDown to non-negative integers (>= 0)."
            });
            report.errorCount++;
        }
    }

    if (!hasZeroOff) {
        report.issues.push_back({
            ValidationSeverity::Warning,
            "NO_FAN_OFF_STEP",
            curveName,
            curveName + " has no Level 0 (fan off) threshold; fan will never stop at idle.",
            "Consider starting with Level=" + std::to_string(fahrenheit ? 118 : 48) + " 0 0 0."
        });
        report.warningCount++;
    }

    if (!hasBiosFallback) {
        report.issues.push_back({
            ValidationSeverity::Warning,
            "NO_BIOS_FALLBACK_STEP",
            curveName,
            curveName + " has no Level 128 (0x80 BIOS handoff) emergency threshold.",
            "Add a high-temp step (e.g. 92C -> 128) so EC firmware resumes control under extreme load."
        });
        report.warningCount++;
    }
}

} // namespace

std::string IniConfig::DefaultIniText() {
    return
        "// TPFanControl.ini — TPFanCtrl3 (2020-2026 ThinkPad Edition)\n"
        "Hotkeys=1\n"
        "Active=2\n"
        "ManFanSpeed=0\n"
        "ManModeExit=78\n"
        "StayOnTop=1\n"
        "SlimDialog=0\n"
        "BluetoothEDR=0\n"
        "ProcessPriority=2\n"
        "NoBallons=1\n"
        "Cycle=5\n"
        "NoExtSensor=0\n"
        "StartMinimized=0\n"
        "IconCycle=1\n"
        "ShowTempIcon=1\n"
        "IconLevels=65 75 80\n"
        "FanBeep=0 0\n"
        "MaxReadErrors=10\n"
        "Log2File=0\n"
        "Log2csv=0\n"
        "IgnoreSensors=no5\n"
        "SensorName5=no5\n"
        "ShowBiasedTemps=1\n"
        "ShowAll=0\n"
        "MenuLabelSM1=Balanced/\n"
        "Level=48 0 0 0\n"
        "Level=56 1 0 3\n"
        "Level=64 3 0 3\n"
        "Level=74 5 0 3\n"
        "Level=82 7 0 3\n"
        "Level=91 128 0 0\n"
        "MenuLabelSM2=Performance/\n"
        "Level2=42 0 0 0\n"
        "Level2=50 2 0 2\n"
        "Level2=60 4 0 3\n"
        "Level2=70 6 0 3\n"
        "Level2=78 7 0 2\n"
        "Level2=86 64 0 3\n"
        "Level2=94 128 0 0\n"
        "IconColorFan=1\n"
        "Lev64Norm=1\n"
        "// TPFanCtrl3 Extensions (ignored by legacy TPFanCtrl2)\n"
        "ModelProfile=p1-gen7-9-ultra\n"
        "ThermalProfile=Balanced\n"
        "DualFanIndependent=1\n"
        "ManFanSpeed2=0\n"
        "ManualFansLinked=0\n"
        "Fan1SensorSource=cpu\n"
        "Fan2SensorSource=gpu\n"
        "Fan2Level=44 0 0 0\n"
        "Fan2Level=54 2 0 3\n"
        "Fan2Level=64 4 0 3\n"
        "Fan2Level=74 6 0 3\n"
        "Fan2Level=82 7 0 2\n"
        "Fan2Level=90 128 0 0\n"
        "TransportMode=Auto\n"
        "UiTheme=ModernDark\n"
        "AutoPowerSwitch=1\n"
        "AcThermalProfile=Balanced\n"
        "BatteryThermalProfile=Whisper\n"
        "CriticalTempC=95\n"
        "UseTWR=0\n";
}

AppConfig IniConfig::CreateDefault() {
    AppConfig cfg = Parse(DefaultIniText());
    return cfg;
}

AppConfig IniConfig::Parse(const std::string& iniText) {
    AppConfig cfg;
    cfg.smartLevels1.clear();
    cfg.smartLevels2.clear();
    cfg.fan2SmartLevels1.clear();
    cfg.fan2SmartLevels2.clear();

    std::optional<bool> explicitFahrenheit;
    std::optional<int> explicitCriticalTemp;
    std::istringstream stream(iniText);
    std::string rawLine;
    while (std::getline(stream, rawLine)) {
        std::string trimmed = Trim(rawLine);
        if (trimmed.empty() || trimmed[0] == '/' || trimmed[0] == '#' || trimmed[0] == ';') {
            continue;
        }

        const size_t eqIdx = trimmed.find('=');
        if (eqIdx == std::string::npos) continue;

        const std::string keyLower = ToLower(Trim(trimmed.substr(0, eqIdx)));
        std::string val = trimmed.substr(eqIdx + 1);

        if (keyLower == "menulabelsm1") {
            const size_t slash = val.find('/');
            std::string label = Trim(slash != std::string::npos ? val.substr(0, slash) : val);
            if (!label.empty()) cfg.menuLabelSm1 = label;
            continue;
        }
        if (keyLower == "menulabelsm2") {
            const size_t slash = val.find('/');
            std::string label = Trim(slash != std::string::npos ? val.substr(0, slash) : val);
            if (!label.empty()) cfg.menuLabelSm2 = label;
            continue;
        }

        const size_t commentIdx = val.find("//");
        if (commentIdx != std::string::npos) {
            val = val.substr(0, commentIdx);
        }
        val = Trim(val);
        const std::string valLower = ToLower(val);

        auto safeInt = [&](int fallback) {
            try {
                return std::stoi(val);
            } catch (...) {
                return fallback;
            }
        };

        if (keyLower == "active") cfg.activeMode = safeInt(2);
        else if (keyLower == "manfanspeed") cfg.manFanSpeed = std::clamp(safeInt(0), 0, 255);
        else if (keyLower == "manfanspeed2") cfg.manFanSpeed2 = std::clamp(safeInt(0), 0, 255);
        else if (keyLower == "manualfanslinked") cfg.manualFansLinked = safeInt(1) != 0;
        else if (keyLower == "manmodeexit") cfg.manModeExit = safeInt(78);
        else if (keyLower == "criticaltempc") explicitCriticalTemp = safeInt(95);
        else if (keyLower == "stayontop") cfg.stayOnTop = safeInt(1) != 0;
        else if (keyLower == "slimdialog") cfg.slimDialog = safeInt(0) != 0;
        else if (keyLower == "bluetoothedr") cfg.bluetoothEdr = safeInt(0) != 0;
        else if (keyLower == "processpriority") cfg.processPriority = std::clamp(safeInt(2), 0, 5);
        else if (keyLower == "noballons") cfg.noBallons = safeInt(1) != 0;
        else if (keyLower == "cycle") cfg.cycleSeconds = std::clamp(safeInt(5), 1, 60);
        else if (keyLower == "noextsensor") cfg.noExtSensor = safeInt(0) != 0;
        else if (keyLower == "startminimized") cfg.startMinimized = safeInt(0) != 0;
        else if (keyLower == "iconcycle") cfg.iconCycleSeconds = std::clamp(safeInt(1), 1, 60);
        else if (keyLower == "reiccycle") cfg.reIcCycleSeconds = std::max(0, safeInt(0));
        else if (keyLower == "showtempicon") cfg.showTempIcon = safeInt(1) != 0;
        else if (keyLower == "maxreaderrors") cfg.maxReadErrors = std::max(1, safeInt(10));
        else if (keyLower == "log2file") cfg.log2File = safeInt(0) != 0;
        else if (keyLower == "log2csv") cfg.log2Csv = safeInt(0) != 0;
        else if (keyLower == "showbiasedtemps") cfg.showBiasedTemps = safeInt(1) != 0;
        else if (keyLower == "showall") cfg.showAll = safeInt(0) != 0;
        else if (keyLower == "iconcolorfan") cfg.iconColorFan = safeInt(1) != 0;
        else if (keyLower == "lev64norm") cfg.lev64Norm = safeInt(1) != 0;
        else if (keyLower == "hotkeys") cfg.hotkeys = safeInt(1) != 0;
        else if (keyLower == "usetwr") cfg.useTwr = safeInt(0) != 0;
        else if (keyLower == "ignoresensors") {
            std::string cleaned;
            for (char c : valLower) {
                if (!std::isspace(static_cast<unsigned char>(c))) cleaned.push_back(c);
            }
            cfg.ignoreSensors = cleaned;
        } else if (keyLower == "iconlevels") {
            auto nums = ParseIntList(val);
            if (nums.size() >= 3) cfg.iconLevels = {nums[0], nums[1], nums[2]};
        } else if (keyLower == "fanbeep") {
            auto nums = ParseIntList(val);
            if (nums.size() >= 2) cfg.fanBeep = {nums[0], nums[1]};
        } else if (keyLower == "level") {
            if (!ParseIntList(val).empty()) cfg.smartLevels1.push_back(ParseLevelLine(val));
        } else if (keyLower == "level2") {
            if (!ParseIntList(val).empty()) cfg.smartLevels2.push_back(ParseLevelLine(val));
        } else if (keyLower == "fan2level") {
            if (!ParseIntList(val).empty()) cfg.fan2SmartLevels1.push_back(ParseLevelLine(val));
        } else if (keyLower == "fan2level2") {
            if (!ParseIntList(val).empty()) cfg.fan2SmartLevels2.push_back(ParseLevelLine(val));
        } else if (keyLower.starts_with("sensorname")) {
            try {
                int idx = std::stoi(keyLower.substr(10)) - 1;
                if (idx >= 0 && idx < 12 && !val.empty()) {
                    cfg.sensorNames[static_cast<size_t>(idx)] = val.substr(0, 3);
                }
            } catch (...) {}
        } else if (keyLower.starts_with("sensoroffset")) {
            try {
                int idx = std::stoi(keyLower.substr(12)) - 1;
                auto nums = ParseIntList(val);
                if (idx >= 0 && idx < 12 && !nums.empty()) {
                    cfg.sensorOffsets[static_cast<size_t>(idx)] = {
                        nums[0],
                        nums.size() >= 2 ? nums[1] : -1,
                        nums.size() >= 3 ? nums[2] : -1
                    };
                }
            } catch (...) {}
        } else if (keyLower == "modelprofile") {
            if (!val.empty()) cfg.modelProfileId = val;
        } else if (keyLower == "dualfanindependent") {
            cfg.dualFanIndependent = safeInt(0) != 0;
        } else if (keyLower == "fan1sensorsource") {
            if (valLower == "cpu" || valLower == "max") cfg.fan1SensorSource = valLower;
        } else if (keyLower == "fan2sensorsource") {
            if (valLower == "gpu" || valLower == "max") cfg.fan2SensorSource = valLower;
        } else if (keyLower == "thermalprofile") {
            if (valLower == "whisper") cfg.thermalProfile = ThermalProfileKind::Whisper;
            else if (valLower == "performance") cfg.thermalProfile = ThermalProfileKind::Performance;
            else cfg.thermalProfile = ThermalProfileKind::Balanced;
        } else if (keyLower == "transportmode") {
            if (valLower == "auto") cfg.transportPreference = TransportTier::Auto;
            else if (valLower == "directec") cfg.transportPreference = TransportTier::DirectEc;
            else if (valLower == "virtualdryrun") cfg.transportPreference = TransportTier::VirtualDryRun;
            else cfg.transportPreference = TransportTier::NativeWmiAcpi;
        } else if (keyLower == "uitheme") {
            if (valLower == "classicdialog") cfg.uiStyle = UiStyle::ClassicDialog;
            else if (valLower == "minihud") cfg.uiStyle = UiStyle::MiniHud;
            else cfg.uiStyle = UiStyle::ModernDark;
        } else if (keyLower == "autopowerswitch") {
            cfg.autoPowerSwitch = safeInt(1) != 0;
        } else if (keyLower == "acthermalprofile") {
            if (valLower == "whisper") cfg.acThermalProfile = ThermalProfileKind::Whisper;
            else if (valLower == "performance") cfg.acThermalProfile = ThermalProfileKind::Performance;
            else cfg.acThermalProfile = ThermalProfileKind::Balanced;
        } else if (keyLower == "batterythermalprofile") {
            if (valLower == "balanced") cfg.batteryThermalProfile = ThermalProfileKind::Balanced;
            else if (valLower == "performance") cfg.batteryThermalProfile = ThermalProfileKind::Performance;
            else cfg.batteryThermalProfile = ThermalProfileKind::Whisper;
        } else if (keyLower == "fahrenheit") {
            explicitFahrenheit = (safeInt(0) != 0);
        }
    }

    if (cfg.smartLevels1.empty()) {
        cfg.smartLevels1 = {{50, 0, 0, 0}, {60, 1, 0, 0}, {70, 2, 0, 0}, {80, 4, 0, 0}, {90, 7, 0, 0}};
    }
    if (cfg.smartLevels2.empty()) {
        cfg.smartLevels2 = cfg.smartLevels1;
    }
    if (cfg.fan2SmartLevels1.empty()) {
        cfg.fan2SmartLevels1 = cfg.smartLevels1;
    }
    if (cfg.fan2SmartLevels2.empty()) {
        cfg.fan2SmartLevels2 = cfg.smartLevels2;
    }

    if (explicitFahrenheit.has_value()) {
        cfg.fahrenheit = *explicitFahrenheit;
    } else if (!cfg.smartLevels1.empty() && cfg.smartLevels1.front().tempC >= 80) {
        cfg.fahrenheit = true;
    }

    if (explicitCriticalTemp.has_value()) {
        cfg.criticalTempC = *explicitCriticalTemp;
    } else {
        cfg.criticalTempC = cfg.fahrenheit ? 203 : 95;
    }

    return cfg;
}

std::string IniConfig::Serialize(const AppConfig& cfg, const ThinkPadModelProfile* model) {
    std::ostringstream out;
    out << "// =====================================================================\n";
    out << "// TPFanControl.ini — Exported by TPFanCtrl3 v" << kAppVersion << "\n";
    if (model) {
        out << "// Target Hardware: " << model->modelName << " (" << ArchToString(model->cpuArch) << ")\n";
        out << "// Cooling Topology: " << model->fanCount << " Fan(s)"
            << (model->hasVaporChamber ? ", Vapor Chamber" : "")
            << ", " << EcPortToString(model->ecPortType) << "\n";
    }
    out << "// =====================================================================\n\n";

    out << "Hotkeys=" << (cfg.hotkeys ? 1 : 0) << "\n";
    out << "Active=" << cfg.activeMode << "\n";
    out << "ManFanSpeed=" << cfg.manFanSpeed << "\n";
    out << "ManModeExit=" << cfg.manModeExit << "\n";
    out << "StayOnTop=" << (cfg.stayOnTop ? 1 : 0) << "\n";
    out << "SlimDialog=" << (cfg.slimDialog ? 1 : 0) << "\n";
    out << "BluetoothEDR=" << (cfg.bluetoothEdr ? 1 : 0) << "\n";
    out << "ProcessPriority=" << cfg.processPriority << "\n";
    out << "NoBallons=" << (cfg.noBallons ? 1 : 0) << "\n";
    out << "Cycle=" << cfg.cycleSeconds << "\n";
    out << "NoExtSensor=" << (cfg.noExtSensor ? 1 : 0) << "\n";
    out << "StartMinimized=" << (cfg.startMinimized ? 1 : 0) << "\n";
    out << "IconCycle=" << cfg.iconCycleSeconds << "\n";
    if (cfg.reIcCycleSeconds > 0) {
        out << "ReIcCycle=" << cfg.reIcCycleSeconds << "\n";
    }
    out << "ShowTempIcon=" << (cfg.showTempIcon ? 1 : 0) << "\n";
    out << "IconLevels=" << cfg.iconLevels[0] << " " << cfg.iconLevels[1] << " " << cfg.iconLevels[2] << "\n";
    out << "FanBeep=" << cfg.fanBeep[0] << " " << cfg.fanBeep[1] << "\n";
    out << "MaxReadErrors=" << cfg.maxReadErrors << "\n";
    out << "Log2File=" << (cfg.log2File ? 1 : 0) << "\n";
    out << "Log2csv=" << (cfg.log2Csv ? 1 : 0) << "\n";
    out << "IgnoreSensors=" << cfg.ignoreSensors << "\n";

    for (size_t i = 0; i < 12; ++i) {
        out << "SensorName" << (i + 1) << "=" << cfg.sensorNames[i] << "\n";
    }
    for (size_t i = 0; i < 12; ++i) {
        const auto& off = cfg.sensorOffsets[i];
        if (off.offs != 0 || off.hystMin != -1 || off.hystMax != -1) {
            out << "SensorOffset" << (i + 1) << "=" << off.offs << " " << off.hystMin << " " << off.hystMax << "\n";
        }
    }

    out << "ShowBiasedTemps=" << (cfg.showBiasedTemps ? 1 : 0) << "\n";
    out << "ShowAll=" << (cfg.showAll ? 1 : 0) << "\n\n";

    out << "// Smart Mode 1 (Fan 1 / Linked Primary Curve)\n";
    out << "MenuLabelSM1=" << cfg.menuLabelSm1 << "/\n";
    for (const auto& pt : cfg.smartLevels1) {
        out << "Level=" << pt.tempC << " " << pt.fanLevel << " " << pt.hystUp << " " << pt.hystDown << "\n";
    }

    out << "\n// Smart Mode 2\n";
    out << "MenuLabelSM2=" << cfg.menuLabelSm2 << "/\n";
    for (const auto& pt : cfg.smartLevels2) {
        out << "Level2=" << pt.tempC << " " << pt.fanLevel << " " << pt.hystUp << " " << pt.hystDown << "\n";
    }

    out << "\nIconColorFan=" << (cfg.iconColorFan ? 1 : 0) << "\n";
    out << "Lev64Norm=" << (cfg.lev64Norm ? 1 : 0) << "\n";

    out << "\n// TPFanCtrl3 Extended Keys (safely ignored by legacy TPFanCtrl2)\n";
    out << "ModelProfile=" << cfg.modelProfileId << "\n";
    out << "ThermalProfile=" << ThermalProfileToString(cfg.thermalProfile) << "\n";
    out << "DualFanIndependent=" << (cfg.dualFanIndependent ? 1 : 0) << "\n";
    out << "ManFanSpeed2=" << cfg.manFanSpeed2 << "\n";
    out << "ManualFansLinked=" << (cfg.manualFansLinked ? 1 : 0) << "\n";
    out << "Fan1SensorSource=" << cfg.fan1SensorSource << "\n";
    out << "Fan2SensorSource=" << cfg.fan2SensorSource << "\n";

    for (const auto& pt : cfg.fan2SmartLevels1) {
        out << "Fan2Level=" << pt.tempC << " " << pt.fanLevel << " " << pt.hystUp << " " << pt.hystDown << "\n";
    }
    for (const auto& pt : cfg.fan2SmartLevels2) {
        out << "Fan2Level2=" << pt.tempC << " " << pt.fanLevel << " " << pt.hystUp << " " << pt.hystDown << "\n";
    }

    const char* transportName = "Auto";
    if (cfg.transportPreference == TransportTier::NativeWmiAcpi) transportName = "NativeWmiAcpi";
    else if (cfg.transportPreference == TransportTier::DirectEc) transportName = "DirectEc";
    else if (cfg.transportPreference == TransportTier::VirtualDryRun) transportName = "VirtualDryRun";
    out << "TransportMode=" << transportName << "\n";
    const char* uiName = "ModernDark";
    if (cfg.uiStyle == UiStyle::ClassicDialog) uiName = "ClassicDialog";
    else if (cfg.uiStyle == UiStyle::MiniHud) uiName = "MiniHud";
    out << "UiTheme=" << uiName << "\n";
    out << "AutoPowerSwitch=" << (cfg.autoPowerSwitch ? 1 : 0) << "\n";
    out << "AcThermalProfile=" << ThermalProfileToString(cfg.acThermalProfile) << "\n";
    out << "BatteryThermalProfile=" << ThermalProfileToString(cfg.batteryThermalProfile) << "\n";
    out << "CriticalTempC=" << cfg.criticalTempC << "\n";
    out << "UseTWR=" << (cfg.useTwr ? 1 : 0) << "\n";
    if (cfg.fahrenheit) {
        out << "Fahrenheit=1\n";
    }

    return out.str();
}

ValidationReport IniConfig::Validate(const AppConfig& config, const ThinkPadModelProfile* model) {
    ValidationReport report;

    if (config.cycleSeconds < 1 || config.cycleSeconds > 60) {
        report.issues.push_back({
            ValidationSeverity::Error,
            "CYCLE_OUT_OF_RANGE",
            "Cycle",
            "Polling Cycle=" + std::to_string(config.cycleSeconds) + " must be between 1 and 60 seconds.",
            "Set Cycle=2 to Cycle=5 for responsive thermal control."
        });
        report.errorCount++;
    }

    if (config.activeMode < 0 || config.activeMode > 3) {
        report.issues.push_back({
            ValidationSeverity::Error,
            "ACTIVE_MODE_INVALID",
            "Active",
            "Active=" + std::to_string(config.activeMode) + " is outside valid range 0..3.",
            "Use Active=2 for Smart Mode startup or Active=1 for BIOS monitoring."
        });
        report.errorCount++;
    }

    const int manExitLimitMax = config.fahrenheit ? 210 : 98;
    const int manExitLimitMin = config.fahrenheit ? 105 : 40;
    if (config.manModeExit < manExitLimitMin || config.manModeExit > manExitLimitMax) {
        report.issues.push_back({
            ValidationSeverity::Warning,
            "MAN_EXIT_BOUNDS",
            "ManModeExit",
            "ManModeExit=" + std::to_string(config.manModeExit) + " is unusually low or dangerously high.",
            "Recommended safety range is 75-90 C (167-194 F)."
        });
        report.warningCount++;
    }

    const int critLimitMin = config.fahrenheit ? 167 : 75;
    const int critLimitMax = config.fahrenheit ? 221 : 105;
    if (config.criticalTempC < critLimitMin || config.criticalTempC > critLimitMax) {
        report.issues.push_back({
            ValidationSeverity::Warning,
            "CRITICAL_TEMP_BOUNDS",
            "CriticalTempC",
            "CriticalTempC=" + std::to_string(config.criticalTempC) + " is outside recommended safety range.",
            "Recommended Emergency Protocol threshold is 92-100 C (default 95 C / 203 F)."
        });
        report.warningCount++;
    }

    const std::string ignoredLower = ToLower(config.ignoreSensors);
    if (ignoredLower.contains("cpu") || ignoredLower.contains("gpu")) {
        report.issues.push_back({
            ValidationSeverity::Warning,
            "CRITICAL_SENSOR_IGNORED",
            "IgnoreSensors",
            "Critical primary sensor (cpu or gpu) is listed in IgnoreSensors.",
            "Remove cpu and gpu from IgnoreSensors so thermal ramps respond accurately."
        });
        report.warningCount++;
    }

    if (!(config.iconLevels[0] < config.iconLevels[1] && config.iconLevels[1] < config.iconLevels[2])) {
        report.issues.push_back({
            ValidationSeverity::Warning,
            "ICON_LEVELS_ORDER",
            "IconLevels",
            "IconLevels should increase strictly (Yellow < Orange < Red).",
            "Example: IconLevels=65 75 80 (or 149 167 176 in Fahrenheit)."
        });
        report.warningCount++;
    }

    ValidateCurve(config.smartLevels1, "Smart Mode 1 (Fan 1)", config.lev64Norm, config.fahrenheit, report);
    ValidateCurve(config.smartLevels2, "Smart Mode 2", config.lev64Norm, config.fahrenheit, report);

    if (config.dualFanIndependent) {
        ValidateCurve(config.fan2SmartLevels1, "Fan 2 Smart Curve", config.lev64Norm, config.fahrenheit, report);
    }

    if (model) {
        if (config.dualFanIndependent && !model->independentDualFanControl) {
            report.issues.push_back({
                ValidationSeverity::Warning,
                "UNIFIED_EC_HARDWARE",
                "DualFanIndependent",
                model->modelName + " uses unified EC fan control; Fan 2 cannot spin at a separate duty cycle.",
                "Keep DualFanIndependent=0 or select a P1 / P16 / X1 Extreme / Z16 workstation profile."
            });
            report.warningCount++;
        }
        if (model->cpuArch == CpuArchitecture::SnapdragonX && config.transportPreference == TransportTier::DirectEc) {
            report.issues.push_back({
                ValidationSeverity::Warning,
                "ARM64_NO_X86_EC_IO",
                "TransportMode",
                "Snapdragon X (ARM64) laptops do not expose x86 EC ports (0x62/0x66 or 0x1600/0x1604).",
                "Switch TransportMode=NativeWmiAcpi for HVCI-safe ARM64 operation."
            });
            report.warningCount++;
        }
    }

    report.valid = (report.errorCount == 0);
    if (report.issues.empty()) {
        report.issues.push_back({
            ValidationSeverity::Info,
            "CONFIG_VALID",
            "All",
            std::string("Configuration passed all safety and schema checks (") +
                (config.fahrenheit ? "Fahrenheit" : "Celsius") + " mode).",
            "Ready to deploy as TPFanControl.ini."
        });
    }

    return report;
}

void IniConfig::ConvertTemperatureUnit(AppConfig& config, bool toFahrenheit) {
    if (config.fahrenheit == toFahrenheit) return;

    auto convTemp = [toFahrenheit](int t) -> int {
        return toFahrenheit
            ? static_cast<int>(std::round(static_cast<double>(t) * 9.0 / 5.0 + 32.0))
            : static_cast<int>(std::round((static_cast<double>(t) - 32.0) * 5.0 / 9.0));
    };
    auto convDelta = [toFahrenheit](int d) -> int {
        if (d <= 0) return 0;
        return toFahrenheit
            ? std::max(1, static_cast<int>(std::round(static_cast<double>(d) * 9.0 / 5.0)))
            : std::max(0, static_cast<int>(std::round(static_cast<double>(d) * 5.0 / 9.0)));
    };
    auto convCurve = [&](std::vector<SmartLevelPoint>& curve) {
        for (auto& pt : curve) {
            pt.tempC = convTemp(pt.tempC);
            pt.hystUp = convDelta(pt.hystUp);
            pt.hystDown = convDelta(pt.hystDown);
        }
    };

    config.manModeExit = convTemp(config.manModeExit);
    config.criticalTempC = convTemp(config.criticalTempC);
    for (int& lvl : config.iconLevels) {
        lvl = convTemp(lvl);
    }
    convCurve(config.smartLevels1);
    convCurve(config.smartLevels2);
    convCurve(config.fan2SmartLevels1);
    convCurve(config.fan2SmartLevels2);
    config.fahrenheit = toFahrenheit;
}

} // namespace tpfan
