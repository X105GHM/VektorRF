#include "protocols/frame.h"
#include <QtEndian>

namespace protocol
{
    Frame example(int index, int channel)
    {
        bool beaconFrame = index % 5 == 0;
        auto b = QByteArray::fromHex("d0000000 ffffffffffff 020000000001 ffffffffffff 0000");
        qToLittleEndian<quint16>(quint16((index & 4095) << 4), b.data() + 22);
        if (beaconFrame)
        {
            b[0] = '\x80';
            b[15] = 2;
            b.replace(16, 6, b.mid(10, 6));
            b += QByteArray::fromHex("0000000000000000 64000100 0008");
            b += "RF-Labor";
            b += QByteArray::fromHex("010482848b960301");
            b += char(channel);
        }
        else
        {
            b += QByteArray::fromHex("7f18fe34 00010203 dd0a18fe340401");
            char body[5];
            qToLittleEndian<qint16>(qint16(2220 + 130 * std::sin(index * .18)), body);
            qToLittleEndian<quint16>(quint16(3300 - index % 100), body + 2);
            body[4] = char(index % 2);
            b.append(body, 5);
        }
        char fcs[4];
        qToLittleEndian(crc32(b), fcs);
        b.append(fcs, 4);
        return parse(b, {index * .1, channel, 1, -45. + 4 * std::sin(index * .29), true}).value();
    }

} // namespace protocol
