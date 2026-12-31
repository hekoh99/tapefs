#include "audio/stream.hpp"

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>

#include <portaudio.h>

namespace tapefs::audio {
namespace {
void checkAudioError(PaError error) {
    if (error != paNoError) {
        throw std::runtime_error(std::string("PortAudio: ") + Pa_GetErrorText(error));
    }
}

unsigned long toPortAudioFrameCount(std::size_t size) {
    if (size > std::numeric_limits<unsigned long>::max()) {
        throw std::length_error("Audio buffer is too large");
    }

    return static_cast<unsigned long>(size);
}
}

AudioStream::AudioStream(StreamDirection direction, const DeviceSettings& settings) {
    if (settings.sampleRateHz == 0 || settings.bufferSizeSamples == 0) {
        throw std::invalid_argument("Audio sample rate and buffer size must be positive");
    }

    if (settings.deviceIndex < -1) {
        throw std::invalid_argument("Audio device index must be -1 or nonnegative");
    }

    checkAudioError(Pa_Initialize());

    try {
        const bool isInput = direction == StreamDirection::Input;
        PaDeviceIndex device = settings.deviceIndex;

        if (device == -1) {
            device = isInput ? Pa_GetDefaultInputDevice() : Pa_GetDefaultOutputDevice();
        }

        const auto* deviceInfo = Pa_GetDeviceInfo(device);

        if (!deviceInfo) {
            throw std::runtime_error("PortAudio: selected audio device is unavailable");
        }

        if ((isInput ? deviceInfo->maxInputChannels : deviceInfo->maxOutputChannels) < 1) {
            throw std::runtime_error(
                "PortAudio: selected device does not support the requested "
                "direction and channel count"
            );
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
        checkAudioError(Pa_StartStream(stream_));
    } catch (...) {
        if (stream_) {
            Pa_CloseStream(stream_);
        }

        Pa_Terminate();

        throw;
    }
}

AudioStream::~AudioStream() {
    Pa_CloseStream(stream_);
    Pa_Terminate();
}

void AudioStream::read(std::span<float> samples) {
    const auto error = Pa_ReadStream(
        stream_,
        samples.data(),
        toPortAudioFrameCount(samples.size())
    );

    checkAudioError(error);
}

void AudioStream::write(std::span<const float> samples) {
    const auto error = Pa_WriteStream(
        stream_,
        samples.data(),
        toPortAudioFrameCount(samples.size())
    );

    checkAudioError(error);
}

void AudioStream::stop() {
    checkAudioError(Pa_StopStream(stream_));
}
}
