#pragma once

#include "Types.hpp"
#include <array>
#include <cstdint>
#include <string>

namespace tpfan {

// Discrete EC fan level stops supported by ThinkPad EC register 0x2F:
// 0..7 = PWM steps, 64 = Disengaged/Full, 128 (0x80) = BIOS firmware control
constexpr std::array<int, 10> kDiscreteFanStops = {0, 1, 2, 3, 4, 5, 6, 7, 64, 128};

EcMemoryMap GetMemoryMapForProfile(const ThinkPadModelProfile& profile);

int DecodeTachometerRpm(uint8_t lowByte, uint8_t highByte, int lastValidRpm, int glitchThreshold = 0x1FFF);

int SnapToDiscreteFanStop(int rawLevel);
int StepDiscreteFanStop(int currentLevel, int delta);
std::string FormatFanStopLabel(int level);

} // namespace tpfan
