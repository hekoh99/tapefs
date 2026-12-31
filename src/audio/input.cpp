#include "audio/input.hpp"
#include "audio/stream.hpp"
#include <vector>

namespace tapefs::audio {
void record(
    const std::function<bool(std::span<const float>)>& consume,
    const DeviceSettings& settings
) {
    detail::AudioStream stream{
        detail::StreamDirection::Input,
        settings,
    };

    std::vector<float> samples(settings.bufferSizeSamples);

    do {
        const auto readError = Pa_ReadStream(
            stream.get(),
            samples.data(),
            settings.bufferSizeSamples
        );

        detail::checkAudioError(readError);
    } while (consume(samples));
}
}
