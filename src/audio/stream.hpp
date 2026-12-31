#pragma once

#include <stdexcept>
#include <string>

#include <portaudio.h>

#include "audio/settings.hpp"

namespace tapefs::audio::detail {
enum class StreamDirection {
    Input,
    Output,
};

inline void checkAudioError(PaError error) {
    if (error != paNoError) {
        throw std::runtime_error(std::string("PortAudio: ") + Pa_GetErrorText(error));
    }
}

class AudioStream {
public:
    AudioStream(
        StreamDirection direction,
        const DeviceSettings& settings
    ) {
        if (settings.sampleRateHz == 0 || settings.bufferSizeSamples == 0) {
            throw std::invalid_argument("Audio sample rate and buffer size must be positive");
        }

        const auto initializeError = Pa_Initialize();

        checkAudioError(initializeError);

        try {
            const bool isInput = direction == StreamDirection::Input;
            const auto defaultDevice =
                isInput ? Pa_GetDefaultInputDevice() : Pa_GetDefaultOutputDevice();

            const auto device = settings.deviceIndex < 0 ? defaultDevice : settings.deviceIndex;

            const auto* deviceInfo = Pa_GetDeviceInfo(device);

            if (!deviceInfo) {
                throw std::runtime_error("PortAudio: audio device is unavailable");
            }

            const PaStreamParameters parameters{
                .device = device,
                .channelCount = 1,
                .sampleFormat = paFloat32,
                .suggestedLatency = isInput ? deviceInfo->defaultHighInputLatency
                                            : deviceInfo->defaultHighOutputLatency,
                .hostApiSpecificStreamInfo = nullptr,
            };

            const auto openError = Pa_OpenStream(
                &stream_,
                isInput ? &parameters : nullptr,
                isInput ? nullptr : &parameters,
                settings.sampleRateHz,
                settings.bufferSizeSamples,
                paNoFlag,
                nullptr,
                nullptr
            );

            checkAudioError(openError);

            const auto startError = Pa_StartStream(stream_);

            checkAudioError(startError);
        } catch (...) {
            if (stream_) {
                Pa_CloseStream(stream_);
            }

            Pa_Terminate();

            throw;
        }
    }

    ~AudioStream() {
        Pa_CloseStream(stream_);
        Pa_Terminate();
    }

    AudioStream(const AudioStream&) = delete;
    AudioStream& operator=(const AudioStream&) = delete;

    PaStream* get() const {
        return stream_;
    }

private:
    PaStream* stream_ = nullptr;
};
}
