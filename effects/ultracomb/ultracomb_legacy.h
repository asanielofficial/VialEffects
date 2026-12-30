// Ultracomb values saved before its retune (50 ms delays, new phasing and speed ranges, feedback in Strength).
// Licensed under GPL-3.0-or-later.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>

namespace vital_ultracomb {
// The built-in Ultracomb had other ranges than the pack: brings a stored value to the pack's knob position that sounds
// closest (delays longer than the pack's maximum are capped). Modulation amounts are not converted.
template <typename Json>
inline void convertLegacyValue(const std::string& name, Json& value) {
  if (!value.is_number())
    return;
  const float v = value.template get<float>();
  if (name == "strength")
    value = 0.5f * std::min(std::max(v, 0.0f), 1.0f);        // the upper half is feedback now
  else if (name == "flanging" || name == "chaos")            // was v^4 * 2.5 s, is v^2 * 50 ms
    value = std::min(std::sqrt(v * v * v * v * 2.5f / 0.05f), 1.0f);
  else if (name == "speed")                                  // was Hz, is +-sqrt(Hz / 200)
    value = std::copysign(std::sqrt(std::min(std::fabs(v), 200.0f) / 200.0f), v);
  else if (name == "phasing") {                              // same all-pass centre frequency
    const float p = std::min(std::max(v, 0.0f), 1.0f) * 100.0f;
    const float hz = p < 10.0f ? 23000.0f - 1300.0f * p : p < 30.0f ? 10000.0f - (p - 10.0f) * 250.0f
                   : p < 80.0f ? 5000.0f - (p - 30.0f) * 70.0f : 1500.0f - (p - 80.0f) * 25.0f;
    value = std::min(std::max(std::log(hz / 16000.0f) / std::log(100.0f / 16000.0f), 0.0f), 1.0f);
  }
}
} // namespace vital_ultracomb
