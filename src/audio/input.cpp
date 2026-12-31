#include "audio/input.hpp"
#include <stdexcept>
#include <vector>

#include "audio/stream.hpp"

namespace tapefs::audio {
void record(
    const std::function<bool(std::span<const float>)>& consume,
    const DeviceSettings& settings
) {
    if (!consume) {
        throw std::invalid_argument("Recording callback must be callable");
    }

    AudioStream stream{
        StreamDirection::Input,
        settings,
    };

    std::vector<float> samples(settings.bufferSizeSamples);

    do {
        stream.read(samples);
    } while (consume(samples));
}
}
