#include "codec/demodulator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>
#include <stdexcept>
#include <vector>

namespace tapefs::codec {
namespace {
constexpr double powerEpsilon = 1e-15;

std::vector<double> calculateHannWeights(std::size_t windowSize) {
    std::vector<double> weights;

    weights.reserve(windowSize);

    for (std::size_t index = 0; index < windowSize; ++index) {
        const double phase = 2 * std::numbers::pi * static_cast<double>(index)
            / static_cast<double>(windowSize - 1);

        weights.push_back(0.5 - 0.5 * std::cos(phase));
    }

    return weights;
}

std::vector<double> calculateBandCoefficients(
    double centerHz,
    double tolerance,
    unsigned sampleRateHz,
    std::size_t windowSize
) {
    std::vector<double> coefficients;

    const double lowHz = centerHz * (1 - tolerance);
    const double highHz = centerHz * (1 + tolerance);

    for (std::size_t bin = 1; bin <= windowSize / 2; ++bin) {
        const double frequencyHz =
            static_cast<double>(bin) * sampleRateHz / static_cast<double>(windowSize);

        if (frequencyHz >= lowHz && frequencyHz <= highHz) {
            const double phase = 2 * std::numbers::pi * static_cast<double>(bin)
                / static_cast<double>(windowSize);

            coefficients.push_back(2 * std::cos(phase));
        }
    }

    if (coefficients.empty()) {
        throw std::invalid_argument("Frequency band contains no analysis bins");
    }

    return coefficients;
}

double calculateGoertzelPower(std::span<const double> samples, double coefficient) {
    double previous = 0;
    double previousTwo = 0;

    for (double sample : samples) {
        const double next = sample + coefficient * previous - previousTwo;

        previousTwo = previous;
        previous = next;
    }

    return previous * previous + previousTwo * previousTwo
        - coefficient * previous * previousTwo;
}
}
Demodulator::Demodulator(
    unsigned sampleRateHz,
    const SignalParameters& parameters
)
    : parameters_(parameters) {
    validateDemodulationParameters(parameters, sampleRateHz);

    windowSizeSamples_ = sampleCount(parameters.windowDurationSeconds, sampleRateHz);
    hopSizeSamples_ = sampleCount(parameters.hopDurationSeconds, sampleRateHz);
    windowedSamples_.resize(windowSizeSamples_);

    hannWeights_ = calculateHannWeights(windowSizeSamples_);

    const std::array frequencies{
        parameters.zeroFrequencyHz,
        parameters.oneFrequencyHz,
    };

    for (std::size_t band = 0; band < frequencies.size(); ++band) {
        bandCoefficients_[band] = calculateBandCoefficients(
            frequencies[band],
            parameters.bandTolerance,
            sampleRateHz,
            windowSizeSamples_
        );
    }
}

void Demodulator::reset() {
    samples_.clear();
    windowsSeen_ = 0;
}

std::vector<SignalObservation> Demodulator::feed(std::span<const float> samples) {
    std::vector<SignalObservation> observations;

    for (float sample : samples) {
        samples_.push_back(sample);

        if (samples_.size() < windowSizeSamples_) {
            continue;
        }

        observations.push_back(analyzeWindow());
        ++windowsSeen_;

        for (std::size_t sampleIndex = 0; sampleIndex < hopSizeSamples_; ++sampleIndex) {
            samples_.pop_front();
        }
    }

    return observations;
}

SignalObservation Demodulator::analyzeWindow() {
    double energy = 0;
    double dc = 0;
    double nyquist = 0;

    for (std::size_t sampleIndex = 0; sampleIndex < windowSizeSamples_; ++sampleIndex) {
        const float sample = samples_[sampleIndex];
        const double weightedSample =
            std::isfinite(sample) ? sample * hannWeights_[sampleIndex] : 0;

        windowedSamples_[sampleIndex] = weightedSample;
        energy += weightedSample * weightedSample;
        dc += weightedSample;
        nyquist += (sampleIndex % 2 == 0 ? 1 : -1) * weightedSample;
    }

    // Parseval gives the one-sided FFT power excluding DC; odd windows have no Nyquist bin.
    const double nyquistPower = windowSizeSamples_ % 2 == 0 ? nyquist * nyquist : 0;
    const double totalPower =
        (static_cast<double>(windowSizeSamples_) * energy - dc * dc + nyquistPower) / 2;

    if (totalPower <= parameters_.minimumPower) {
        return {.windowIndex = windowsSeen_};
    }

    std::array<double, 2> bandPowers{};

    for (std::size_t band = 0; band < bandCoefficients_.size(); ++band) {
        for (double coefficient : bandCoefficients_[band]) {
            const double power = calculateGoertzelPower(windowedSamples_, coefficient);

            bandPowers[band] += std::max(0.0, power);
        }
    }

    const double zeroPower = bandPowers[0];
    const double onePower = bandPowers[1];
    const double bandPower = zeroPower + onePower;
    const double toneRatio =
        std::max(zeroPower, onePower) / (std::min(zeroPower, onePower) + powerEpsilon);

    const bool isValid =
        bandPower / (totalPower + powerEpsilon) > parameters_.minimumBandFraction
        && toneRatio > parameters_.minimumToneRatio;

    return {
        .windowIndex = windowsSeen_,
        .score = (onePower - zeroPower) / (bandPower + powerEpsilon),
        .isValid = isValid,
    };
}
}
