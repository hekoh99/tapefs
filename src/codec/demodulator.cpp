#include "codec/demodulator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace tapefs::codec {
Demodulator::Demodulator(
    unsigned sampleRateHz,
    const SignalParameters& parameters
)
    : parameters_(parameters) {
    validateParameters(parameters, sampleRateHz);

    windowSizeSamples_ = sampleCount(parameters.windowDurationSeconds, sampleRateHz);
    hopSizeSamples_ = sampleCount(parameters.hopDurationSeconds, sampleRateHz);
    windowedSamples_.resize(windowSizeSamples_);

    for (std::size_t sampleIndex = 0; sampleIndex < windowSizeSamples_; ++sampleIndex) {
        const double phase = 2 * std::numbers::pi * static_cast<double>(sampleIndex)
            / static_cast<double>(windowSizeSamples_ - 1);

        hannWeights_.push_back(0.5 - 0.5 * std::cos(phase));
    }

    const std::array frequencies{
        parameters.zeroFrequencyHz,
        parameters.oneFrequencyHz,
    };

    for (double centerHz : frequencies) {
        const double lowHz = centerHz * (1 - parameters.bandTolerance);
        const double highHz = centerHz * (1 + parameters.bandTolerance);

        for (std::size_t bin = 1; bin <= windowSizeSamples_ / 2; ++bin) {
            const double frequencyHz =
                static_cast<double>(bin) * sampleRateHz / static_cast<double>(windowSizeSamples_);

            if (frequencyHz >= lowHz && frequencyHz <= highHz) {
                const double phase = 2 * std::numbers::pi * static_cast<double>(bin)
                    / static_cast<double>(windowSizeSamples_);

                coefficients_.push_back(2 * std::cos(phase));
            }
        }

        if (centerHz == parameters.zeroFrequencyHz) {
            zeroBandBinCount_ = coefficients_.size();
        }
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

    for (std::size_t bin = 0; bin < coefficients_.size(); ++bin) {
        const double coefficient = coefficients_[bin];
        double previous = 0;
        double previousTwo = 0;

        for (double sample : windowedSamples_) {
            const double next = sample + coefficient * previous - previousTwo;

            previousTwo = previous;
            previous = next;
        }

        const double power =
            previous * previous + previousTwo * previousTwo - coefficient * previous * previousTwo;

        const std::size_t bandIndex = bin < zeroBandBinCount_ ? 0 : 1;

        bandPowers[bandIndex] += std::max(0.0, power);
    }

    const double zeroPower = bandPowers[0];
    const double onePower = bandPowers[1];
    const double bandPower = zeroPower + onePower;
    const double toneRatio =
        std::max(zeroPower, onePower) / (std::min(zeroPower, onePower) + parameters_.powerEpsilon);

    const bool isValid =
        bandPower / (totalPower + parameters_.powerEpsilon) > parameters_.minimumBandFraction
        && toneRatio > parameters_.minimumToneRatio;

    return {
        .windowIndex = windowsSeen_,
        .score = (onePower - zeroPower) / (bandPower + parameters_.powerEpsilon),
        .isValid = isValid,
    };
}
}
