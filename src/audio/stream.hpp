#pragma once

#include <span>

#include <portaudio.h>

#include "audio/settings.hpp"

namespace tapefs::audio {
enum class StreamDirection {
    Input,
    Output,
};

class AudioStream {
public:
    AudioStream(StreamDirection direction, const DeviceSettings& settings);
    ~AudioStream();

    AudioStream(const AudioStream&) = delete;
    AudioStream& operator=(const AudioStream&) = delete;

    void read(std::span<float> samples);
    void write(std::span<const float> samples);
    void stop();

private:
    PaStream* stream_ = nullptr;
};
}
