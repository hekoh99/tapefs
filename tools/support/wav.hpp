#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <span>

namespace tapefs::devsupport {
class WavReader {
public:
    explicit WavReader(const std::filesystem::path& path);
    ~WavReader();

    std::size_t read(std::span<float> output);
    unsigned sampleRateHz() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> implementation_;
};

void writeWav(
    const std::filesystem::path& path,
    std::span<const float> samples,
    unsigned sampleRateHz
);
}
