#include "reference.h"
#include "profile.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <stdexcept>

const char* boardSerial()
{
    #ifdef VECTORRF_PUBLIC_PACKAGE
        // Pin one explicitly configured receiver for the entire session, including calibration.
        static const auto serial = []() -> QByteArray
        {
            QFile file(hardwareDirectory().filePath("board-serial.txt"));
            if (!file.open(QIODevice::ReadOnly) || file.size() > 64)
                return {};
            auto value = file.read(65);
            if (value.startsWith("\xef\xbb\xbf"))
                value.remove(0, 3);
            value = value.trimmed();
            if (value.size() > 40)
                return {};
            for (char c : value)
                if (!(('0' <= c && c <= '9') || ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z')))
                    return {};
            return value;
        }();
        return serial.constData();
    #else
        return VECTORRF_BOARD_SERIAL;
    #endif
}

void requireImages()
{
    if (!*boardSerial())
    {
        #ifdef VECTORRF_PUBLIC_PACKAGE
            throw std::runtime_error(
                ("Seriennummer fehlt oder ungültig. Datei prüfen und neu starten: " + hardwareDirectory().filePath("board-serial.txt"))
                    .toStdString());
        #else
            throw std::runtime_error("Kein Board konfiguriert. .local/board-serial.txt setzen und neu bauen.");
        #endif
    }
    const auto requested = qgetenv("VECTORRF_SERIAL");
    if (!requested.isEmpty() && requested != boardSerial())
        throw std::runtime_error("Seriennummer stimmt nicht mit dem konfigurierten B220 Mini überein.");
    QDir dir(qEnvironmentVariable("UHD_IMAGES_DIR"));
    auto verify = [&](QString name, QByteArray hash)
    {
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::ReadOnly) || QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex() != hash)
            throw std::runtime_error(("B220-Referenz fehlt oder abweichend: " + name).toStdString());
    };
    verify("usrp_b210_fpga.bin", "7322a2a9052520c8a50646e773bd7359e683cc9bdcf159ee9068753751246ce5");
    verify("usrp_b200_fw.hex", "cc8e4bc968d91d1a67c63871ce5b2c1613c49676fe363bf2f6e336059899ae5c");
}
