#pragma once

#include <span>

#include "audio/settings.hpp"

namespace tapefs::audio {
void play(
    std::span<const float> samples,
    const DeviceSettings& settings
);
}
