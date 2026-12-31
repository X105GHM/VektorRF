#pragma once
#include <memory>
#include <span>

namespace audio
{
    class Speaker
    {
        struct Output;
        std::unique_ptr<Output> out;

    public:
        Speaker();
        ~Speaker();
        void write(std::span<const float> pcm, int volume);
        int drops() const;
    };
} // namespace audio
