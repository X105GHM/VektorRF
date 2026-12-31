#include "reference.h"
#include "profile.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <stdexcept>

#include <uhd/device.hpp>

namespace
{
    bool validSerial(const QByteArray& value)
    {
        if (value.isEmpty() || value.size() > 40)
            return false;
        for (char c : value)
            if (!(('0' <= c && c <= '9') || ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z')))
                return false;
        return true;
    }

    QByteArray selectBoard()
    {
        const auto requested = qgetenv("VECTORRF_SERIAL");
        QFile file(hardwareDirectory().filePath("board-serial.txt"));
        if (file.exists())
        {
            if (!file.open(QIODevice::ReadOnly) || file.size() > 64)
                throw std::runtime_error("board-serial.txt nicht lesbar oder zu lang.");
            auto value = file.read(65);
            if (value.startsWith("\xef\xbb\xbf"))
                value.remove(0, 3);
            value = value.trimmed();
            if (!validSerial(value) || (!requested.isEmpty() && requested != value))
                throw std::runtime_error("board-serial.txt ungültig oder abweichend von VECTORRF_SERIAL.");
            return value;
        }
        if (!requested.isEmpty())
        {
            if (!validSerial(requested))
                throw std::runtime_error("VECTORRF_SERIAL ist ungültig.");
            return requested;
        }

        QByteArray selected;
        for (const auto& device : uhd::device::find(uhd::device_addr_t("type=b200")))
        {
            if (device.get("name", "") != "LibreSDR_B220mini")
                continue;
            if (!selected.isEmpty())
                throw std::runtime_error("Mehrere B220 Mini gefunden. VECTORRF_SERIAL setzen und neu starten.");
            selected = QByteArray::fromStdString(device.get("serial", ""));
            if (!validSerial(selected))
                throw std::runtime_error("B220 Mini meldet keine gültige Seriennummer.");
        }
        if (selected.isEmpty())
            throw std::runtime_error("Kein B220 Mini gefunden. USB-Verbindung und Zugriffsrechte prüfen.");
        return selected;
    }
} // namespace

const char* boardSerial()
{
    // Keep the receiver fixed across mode changes. Failed discovery can be retried.
    static const QByteArray serial = selectBoard();
    return serial.constData();
}

void requireImages()
{
    QDir dir(qEnvironmentVariable("UHD_IMAGES_DIR"));
    auto verify = [&](QString name, QByteArray hash)
    {
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::ReadOnly) || QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex() != hash)
            throw std::runtime_error(("B220-Referenz fehlt oder abweichend: " + name).toStdString());
    };
    verify("usrp_b210_fpga.bin", "7322a2a9052520c8a50646e773bd7359e683cc9bdcf159ee9068753751246ce5");
    verify("usrp_b200_fw.hex", "cc8e4bc968d91d1a67c63871ce5b2c1613c49676fe363bf2f6e336059899ae5c");
    boardSerial();
}
