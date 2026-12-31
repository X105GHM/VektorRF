#pragma once
#include "fft.h"
#include <memory>
#include <string>

class GpuFft
{
    struct Resources;
    std::unique_ptr<Resources> r;

public:
    explicit GpuFft(std::span<const float> window);
    ~GpuFft();
    std::span<const float> batch(std::span<const IQ> iq, int stride);
    const std::string& device() const;
};
