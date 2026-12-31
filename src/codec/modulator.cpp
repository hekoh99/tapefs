#include "codec/modulator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace tapefs::codec {
std::size_t transmissionSampleCount(
    std::size_t bitCount,
    unsigned sampleRateHz,
    const SignalParameters& parameters
) {
    validateModulationParameters(parameters, sampleRateHz);

    const auto samplesPerBit = sampleCount(parameters.bitDurationSeconds, sampleRateHz);
    const auto leadingSamples = sampleCount(parameters.leadingSilenceSeconds, sampleRateHz);
    const auto trailingSamples = sampleCount(parameters.trailingSilenceSeconds, sampleRateHz);
    const auto maxSamples = std::vector<float>().max_size();

    if (leadingSamples > maxSamples || trailingSamples > maxSamples - leadingSamples) {
        throw std::length_error("Audio duration is too large");
    }

    const auto silenceSamples = leadingSamples + trailingSamples;

    if (bitCount > (maxSamples - silenceSamples) / samplesPerBit) {
        throw std::length_error("Bit sequence is too large");
    }

    return silenceSamples + bitCount * samplesPerBit;
}

std::vector<float> modulate(
    std::span<const std::uint8_t> bits,
    unsigned sampleRateHz,
    const SignalParameters& parameters
) {
    const auto totalSamples = transmissionSampleCount(
        bits.size(),
        sampleRateHz,
        parameters
    );

    const auto samplesPerBit = sampleCount(parameters.bitDurationSeconds, sampleRateHz);
    std::vector<float> samples(totalSamples);
    std::array<std::vector<float>, 2> tones;

    for (std::size_t bit = 0; bit < tones.size(); ++bit) {
        const double frequencyHz =
            bit == 0 ? parameters.zeroFrequencyHz : parameters.oneFrequencyHz;

        tones[bit].resize(samplesPerBit);

        for (std::size_t sampleIndex = 0; sampleIndex < samplesPerBit; ++sampleIndex) {
            const double phase = 2 * std::numbers::pi * frequencyHz
                * static_cast<double>(sampleIndex) / sampleRateHz;

            tones[bit][sampleIndex] =
                static_cast<float>(parameters.toneAmplitude * std::sin(phase));
        }
    }

    const auto leadingSamples = sampleCount(parameters.leadingSilenceSeconds, sampleRateHz);
    auto output = samples.begin() + static_cast<std::ptrdiff_t>(leadingSamples);

    for (auto bit : bits) {
        if (bit > 1) {
            throw std::invalid_argument("A bit must be zero or one");
        }

        output = std::copy(
            tones[bit].begin(),
            tones[bit].end(),
            output
        );
    }

    return samples;
}
}
