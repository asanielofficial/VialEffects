// Values saved by the built-in Ultracomb, brought to the ranges it has now (20 ms delays, +-30 Hz shift).
// Licensed under GPL-3.0-or-later.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>

namespace vital_ultracomb {
// Brings a stored value to the knob position that sounds closest (delays and shifts beyond the range are capped).
// Strength and Phasing mean what they did. Modulation amounts are not converted.
template <typename Json>
inline void convertLegacyValue(const std::string& name, Json& value) {
  if (!value.is_number())
    return;
  const float v = value.template get<float>();
  if (name == "flanging" || name == "chaos")                 // was v^4 * 2.5 s, is v^2 * 20 ms
    value = std::min(std::sqrt(v * v * v * v * 2.5f / 0.02f), 1.0f);
  else if (name == "speed")                                  // was Hz, is +-sqrt(Hz / 30)
    value = std::copysign(std::sqrt(std::min(std::fabs(v), 30.0f) / 30.0f), v);
}
} // namespace vital_ultracomb
