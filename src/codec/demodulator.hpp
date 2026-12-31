#pragma once

#include <cstddef>
#include <deque>
#include <span>
#include <vector>

#include "codec/parameters.hpp"

namespace tapefs::codec {
struct SignalObservation {
    std::size_t windowIndex = 0;
    double score = 0;
    bool isValid = false;
};

class Demodulator {
public:
    Demodulator(
        unsigned sampleRateHz,
        const SignalParameters& parameters = {}
    );

    std::vector<SignalObservation> feed(std::span<const float> samples);

    void reset();

private:
    SignalObservation analyzeWindow();

    SignalParameters parameters_;
    std::size_t windowSizeSamples_ = 0;
    std::size_t hopSizeSamples_ = 0;
    std::size_t windowsSeen_ = 0;
    std::size_t zeroBandBinCount_ = 0;
    std::deque<float> samples_;
    std::vector<double> hannWeights_;
    std::vector<double> windowedSamples_;
    std::vector<double> coefficients_;
};
}
