#pragma once
#include "frame.h"
#include "dsp/fft.h"

namespace protocol
{
    struct Block
    {
        Frames frames;
        std::vector<IQ> constellation;
        int headers = 0;
    };

    class Decoder
    {
    public:
        virtual ~Decoder() = default;
        virtual double rate() const = 0;
        virtual void reset() = 0;
        virtual Block feed(std::span<const IQ> iq, double start, int channel) = 0;
    };

    quint16 plcpCrc(QByteArrayView bytes);

    class Dsss final : public Decoder
    {
    public:
        double rate() const override
        {
            return 22e6;
        }

        void reset() override
        {
            buffer.clear();
        }

        Block feed(std::span<const IQ> iq, double start, int channel) override;

    private:
        std::vector<IQ> buffer;
    };
} // namespace protocol
