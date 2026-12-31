#pragma once
#include "demod.h"

namespace audio
{
    // Consumes complex channel samples, produces decoded mono speech at 8 kHz.
    class Digital
    {
    public:
        explicit Digital(Mode mode);
        ~Digital();
        void push(std::span<const IQ> channel, std::vector<float>& speech);
        bool synced() const;

    private:
        struct State;
        std::unique_ptr<State> state;
    };
} // namespace audio
