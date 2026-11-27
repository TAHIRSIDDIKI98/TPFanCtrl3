#pragma once

#include "Types.hpp"
#include <string>

namespace tpfan {

class IniConfig {
public:
    static std::string DefaultIniText();

    static AppConfig CreateDefault();

    static AppConfig Parse(const std::string& iniText);

    static std::string Serialize(const AppConfig& config, const ThinkPadModelProfile* model = nullptr);

    static ValidationReport Validate(const AppConfig& config, const ThinkPadModelProfile* model = nullptr);

    static void ConvertTemperatureUnit(AppConfig& config, bool toFahrenheit);
};

} // namespace tpfan
