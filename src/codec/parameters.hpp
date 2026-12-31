#pragma once

#include <cstddef>

namespace tapefs::codec {
struct SignalParameters {
    double zeroFrequencyHz = 1200;
    double oneFrequencyHz = 2400;
    double toneAmplitude = 0.5;
    double bitDurationSeconds = 0.1;
    double leadingSilenceSeconds = 10;
    double trailingSilenceSeconds = 1;
    double windowDurationSeconds = 0.04;
    double hopDurationSeconds = 0.005;
    double bandTolerance = 0.125;
    double minimumPower = 1e-8;
    double minimumBandFraction = 0.5;
    double minimumToneRatio = 2;
};

std::size_t sampleCount(
    double durationSeconds,
    unsigned sampleRateHz
);

void validateModulationParameters(
    const SignalParameters& parameters,
    unsigned sampleRateHz
);
void validateDemodulationParameters(
    const SignalParameters& parameters,
    unsigned sampleRateHz
);

void validateSynchronizationParameters(
    const SignalParameters& parameters,
    unsigned sampleRateHz
);
}
