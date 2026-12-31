#include "audio/output.hpp"
#include "audio/stream.hpp"

#include <algorithm>
#include <cstddef>


namespace tapefs::audio {
void play(
    std::span<const float> samples,
    const DeviceSettings& settings
) {
    detail::AudioStream stream{
        detail::StreamDirection::Output,
        settings,
    };

    while (!samples.empty()) {
        const auto count = std::min<std::size_t>(settings.bufferSizeSamples, samples.size());
        const auto writeError = Pa_WriteStream(
            stream.get(),
            samples.data(),
            static_cast<unsigned long>(count)
        );

        detail::checkAudioError(writeError);

        samples = samples.subspan(count);
    }

    // Drain the final hardware buffer before closing.
    detail::checkAudioError(Pa_StopStream(stream.get()));
}
}
