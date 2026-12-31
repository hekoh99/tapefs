#include "audio/output.hpp"

#include <algorithm>
#include <cstddef>

#include "audio/stream.hpp"

namespace tapefs::audio {
void play(
    std::span<const float> samples,
    const DeviceSettings& settings
) {
    AudioStream stream{
        StreamDirection::Output,
        settings,
    };

    while (!samples.empty()) {
        const auto count = std::min<std::size_t>(settings.bufferSizeSamples, samples.size());
        stream.write(samples.first(count));

        samples = samples.subspan(count);
    }

    // Drain the final hardware buffer before closing.
    stream.stop();
}
}
