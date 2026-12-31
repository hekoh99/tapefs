#pragma once

namespace tapefs::audio {
struct DeviceSettings {
    unsigned sampleRateHz = 48000;

    unsigned long bufferSizeSamples = 1024;
    // -1 selects the operating system's default device for the stream direction.
    int deviceIndex = -1;
};
}
