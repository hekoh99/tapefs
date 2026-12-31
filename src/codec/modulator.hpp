#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "codec/parameters.hpp"

namespace tapefs::codec {
std::size_t transmissionSampleCount(
    std::size_t bitCount,
    unsigned sampleRateHz,
    const SignalParameters& parameters = {}
);

std::vector<float> modulate(
    std::span<const std::uint8_t> bits,
    unsigned sampleRateHz,
    const SignalParameters& parameters = {}
);
}
