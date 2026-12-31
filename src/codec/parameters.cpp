#include "codec/parameters.hpp"

#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

namespace tapefs::codec {
namespace {
void validateSampleRate(unsigned sampleRateHz) {
    if (sampleRateHz < 8000 || sampleRateHz > 384000) {
        throw std::invalid_argument("Sample rate must be between 8000 and 384000 Hz");
    }
}

void validateBitDuration(const SignalParameters& parameters, unsigned sampleRateHz) {
    if (!std::isfinite(parameters.bitDurationSeconds) || parameters.bitDurationSeconds <= 0
        || sampleCount(parameters.bitDurationSeconds, sampleRateHz) == 0) {
        throw std::invalid_argument("Bit duration must produce a positive sample count");
    }
}

void validateFrequencies(const SignalParameters& parameters, unsigned sampleRateHz) {
    if (!std::isfinite(parameters.zeroFrequencyHz) || !std::isfinite(parameters.oneFrequencyHz)
        || parameters.zeroFrequencyHz <= 0
        || parameters.oneFrequencyHz <= parameters.zeroFrequencyHz
        || parameters.oneFrequencyHz >= sampleRateHz / 2.0) {
        throw std::invalid_argument("Tone frequencies must be ordered and below Nyquist");
    }
}

void validateTiming(const SignalParameters& parameters, unsigned sampleRateHz) {
    validateBitDuration(parameters, sampleRateHz);

    if (!std::isfinite(parameters.hopDurationSeconds) || parameters.hopDurationSeconds <= 0
        || !std::isfinite(parameters.windowDurationSeconds)
        || parameters.windowDurationSeconds <= 0) {
        throw std::invalid_argument("Window and hop durations must be positive and finite");
    }

    const auto hop = sampleCount(parameters.hopDurationSeconds, sampleRateHz);
    const auto window = sampleCount(parameters.windowDurationSeconds, sampleRateHz);
    const auto bit = sampleCount(parameters.bitDurationSeconds, sampleRateHz);

    if (hop == 0) {
        throw std::invalid_argument("Hop must contain at least one sample");
    }

    if (window < 3) {
        throw std::invalid_argument("Analysis window must contain at least three samples");
    }

    if (hop > window) {
        throw std::invalid_argument("Hop must not exceed the analysis window");
    }

    if (bit <= window) {
        throw std::invalid_argument("Bit length must exceed the analysis window");
    }
}
}

std::size_t sampleCount(double durationSeconds, unsigned sampleRateHz) {
    if (durationSeconds < 0 || sampleRateHz == 0) {
        throw std::invalid_argument("Invalid audio duration or sample rate");
    }

    const double count = std::nearbyint(durationSeconds * sampleRateHz);

    if (!std::isfinite(count) || count < 0
        || count >= static_cast<double>(std::numeric_limits<std::size_t>::max())) {
        throw std::invalid_argument("Invalid audio duration");
    }

    return static_cast<std::size_t>(count);
}

void validateModulationParameters(const SignalParameters& parameters, unsigned sampleRateHz) {
    validateSampleRate(sampleRateHz);
    validateFrequencies(parameters, sampleRateHz);
    validateBitDuration(parameters, sampleRateHz);

    if (!std::isfinite(parameters.toneAmplitude) || parameters.toneAmplitude <= 0
        || parameters.toneAmplitude > 1) {
        throw std::invalid_argument("Tone amplitude must be in (0, 1]");
    }

    sampleCount(parameters.leadingSilenceSeconds, sampleRateHz);
    sampleCount(parameters.trailingSilenceSeconds, sampleRateHz);
}

void validateDemodulationParameters(const SignalParameters& parameters, unsigned sampleRateHz) {
    validateSampleRate(sampleRateHz);
    validateFrequencies(parameters, sampleRateHz);
    validateTiming(parameters, sampleRateHz);

    if (!std::isfinite(parameters.bandTolerance) || parameters.bandTolerance <= 0
        || parameters.bandTolerance >= 1
        || parameters.oneFrequencyHz * (1 + parameters.bandTolerance) >= sampleRateHz / 2.0) {
        throw std::invalid_argument("Invalid frequency band tolerance or upper frequency");
    }

    if (parameters.zeroFrequencyHz * (1 + parameters.bandTolerance)
        >= parameters.oneFrequencyHz * (1 - parameters.bandTolerance)) {
        throw std::invalid_argument("Frequency bands must not overlap or touch");
    }

    if (!std::isfinite(parameters.minimumPower) || parameters.minimumPower < 0
        || !std::isfinite(parameters.minimumBandFraction) || parameters.minimumBandFraction <= 0
        || parameters.minimumBandFraction >= 1 || !std::isfinite(parameters.minimumToneRatio)
        || parameters.minimumToneRatio <= 1) {
        throw std::invalid_argument("Invalid signal detection thresholds");
    }
}

void validateSynchronizationParameters(const SignalParameters& parameters, unsigned sampleRateHz) {
    validateSampleRate(sampleRateHz);
    validateBitDuration(parameters, sampleRateHz);

    if (!std::isfinite(parameters.hopDurationSeconds) || parameters.hopDurationSeconds <= 0) {
        throw std::invalid_argument("Hop duration must be positive and finite");
    }

    const auto hop = sampleCount(parameters.hopDurationSeconds, sampleRateHz);
    const auto bit = sampleCount(parameters.bitDurationSeconds, sampleRateHz);

    if (hop == 0 || hop >= bit) {
        throw std::invalid_argument("Hop length must be positive and shorter than the bit length");
    }
}
}
