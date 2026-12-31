#pragma once

#include <functional>
#include <span>

#include "audio/settings.hpp"

namespace tapefs::audio {
// The sample span is valid only during consume(). Return false to stop recording.
// Overflows throw because dropped samples invalidate fixed symbol timing.
void record(
    const std::function<bool(std::span<const float>)>& consume,
    const DeviceSettings& settings
);
}
