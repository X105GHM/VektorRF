#pragma once
#include <QByteArray>
#include <QString>
#include <optional>
#include <cmath>
#include <array>
#include <vector>

namespace protocol
{
    enum class Fcs
    {
        Unknown,
        Good,
        Bad
    };
    enum class Trailer
    {
        Absent,
        Present,
        Auto
    };

    struct Metadata
    {
        double seconds = 0;
        int channel = 0;
        double mbps = 0;
        double level = NAN;
        bool dbm = false;
    };

    struct Frame
    {
        Metadata rx;
        QString kind, source, destination, info;
        int sequence = 0, bytes = 0;
        Fcs fcs = Fcs::Unknown;
        QByteArray payload;
        QByteArray protectedAction;
        bool matches(const QString& kindFilter, const QString& mac) const;
    };

    class PeerKey
    {
    public:
        PeerKey() = default;
        PeerKey(const PeerKey&) = delete;
        PeerKey& operator=(const PeerKey&) = delete;
        ~PeerKey();
        void clear();
        bool configure(QString peer, QByteArrayView hex);
        void apply(Frame& frame) const;

        QString peer() const
        {
            return address;
        }

    private:
        QString address;
        std::array<unsigned char, 16> key{};
    };

    using Frames = std::vector<Frame>;
    quint32 crc32(QByteArrayView bytes);
    std::optional<Frame> parse(QByteArrayView bytes, Metadata rx, Trailer trailer = Trailer::Present, bool bad = false);
    Frame example(int index, int channel);
    Frames readPcap(const QString& path);
    void saveFrames(const QString& path, const Frames& frames, const QString& origin, bool json);
} // namespace protocol
