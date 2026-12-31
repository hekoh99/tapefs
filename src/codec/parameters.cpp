#include "codec/parameters.hpp"

#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace tapefs::codec {
std::size_t sampleCount(
    double durationSeconds,
    unsigned sampleRateHz
) {
    if (durationSeconds < 0 || sampleRateHz == 0) {
        throw std::invalid_argument("Invalid audio duration or sample rate");
    }

    const double count = std::nearbyint(durationSeconds * sampleRateHz);

    if (!std::isfinite(count)
        || count < 0
        || count >= static_cast<double>(std::numeric_limits<std::size_t>::max())) {
        throw std::invalid_argument("Invalid audio duration");
    }

    return static_cast<std::size_t>(count);
}

void validateParameters(
    const SignalParameters& parameters,
    unsigned sampleRateHz
) {
    const std::array values{
        parameters.zeroFrequencyHz,
        parameters.oneFrequencyHz,
        parameters.toneAmplitude,
        parameters.bitDurationSeconds,
        parameters.leadingSilenceSeconds,
        parameters.trailingSilenceSeconds,
        parameters.windowDurationSeconds,
        parameters.hopDurationSeconds,
        parameters.bandTolerance,
        parameters.minimumPower,
        parameters.minimumBandFraction,
        parameters.minimumToneRatio,
        parameters.powerEpsilon,
    };

    for (double value : values) {
        if (!std::isfinite(value)) {
            throw std::invalid_argument("Signal parameters must be finite");
        }
    }

    const bool hasValidRate = sampleRateHz >= 8000 && sampleRateHz <= 384000;
    const bool hasValidTones = parameters.zeroFrequencyHz > 0
        && parameters.oneFrequencyHz > parameters.zeroFrequencyHz
        && parameters.bandTolerance > 0
        && parameters.bandTolerance < 1
        && parameters.oneFrequencyHz * (1 + parameters.bandTolerance) < sampleRateHz / 2.0
        && parameters.toneAmplitude > 0
        && parameters.toneAmplitude <= 1;

    const bool hasValidTiming = parameters.hopDurationSeconds > 0
        && parameters.windowDurationSeconds >= parameters.hopDurationSeconds
        && parameters.bitDurationSeconds > parameters.windowDurationSeconds
        && parameters.leadingSilenceSeconds >= 0
        && parameters.trailingSilenceSeconds >= 0;

    const bool hasValidThresholds = parameters.minimumPower >= 0
        && parameters.minimumBandFraction > 0
        && parameters.minimumBandFraction <= 1
        && parameters.minimumToneRatio > 1
        && parameters.powerEpsilon > 0;

    if (!hasValidRate || !hasValidTones || !hasValidTiming || !hasValidThresholds) {
        throw std::invalid_argument("Invalid FSK signal parameters or sample rate");
    }

    if (sampleCount(parameters.hopDurationSeconds, sampleRateHz) == 0
        || sampleCount(parameters.windowDurationSeconds, sampleRateHz) < 3) {
        throw std::invalid_argument("Analysis window and hop are too short");
    }
}
}
