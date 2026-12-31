#include <functional>
#include <span>
#include <stdexcept>

#include "audio/input.hpp"
#include "audio/output.hpp"

namespace {
template <typename Function>
void expectInvalid(Function function) {
    try {
        function();
    } catch (const std::invalid_argument&) {
        return;
    }

    throw std::runtime_error("Expected invalid audio input to be rejected");
}
}

int main() {
    const tapefs::audio::DeviceSettings settings;
    const std::function<bool(std::span<const float>)> empty;
    expectInvalid([&] { tapefs::audio::record(empty, settings); });

    tapefs::audio::DeviceSettings invalidSettings;
    invalidSettings.deviceIndex = -2;
    expectInvalid([&] { tapefs::audio::play({}, invalidSettings); });
    invalidSettings.deviceIndex = -1;
    invalidSettings.sampleRateHz = 0;
    expectInvalid([&] { tapefs::audio::play({}, invalidSettings); });
    invalidSettings.sampleRateHz = 48000;
    invalidSettings.bufferSizeSamples = 0;
    expectInvalid([&] { tapefs::audio::play({}, invalidSettings); });
}
