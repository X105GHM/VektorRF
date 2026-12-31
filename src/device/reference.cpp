#include "reference.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <stdexcept>

const char* boardSerial() {
    return VECTORRF_BOARD_SERIAL;
}

void requireImages() {
    if (!*boardSerial())
        throw std::runtime_error("Kein Board konfiguriert. .local/board-serial.txt setzen und neu bauen.");
    const auto requested = qgetenv("VECTORRF_SERIAL");
    if (!requested.isEmpty() && requested != boardSerial())
        throw std::runtime_error("Seriennummer stimmt nicht mit dem konfigurierten B220 Mini überein.");
    QDir dir(qEnvironmentVariable("UHD_IMAGES_DIR"));
    auto verify = [&](QString name, QByteArray hash) {
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::ReadOnly) ||
            QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex() != hash)
            throw std::runtime_error(("B220-Referenz fehlt oder abweichend: " + name).toStdString());
    };
    verify("usrp_b210_fpga.bin", "7322a2a9052520c8a50646e773bd7359e683cc9bdcf159ee9068753751246ce5");
    verify("usrp_b200_fw.hex", "cc8e4bc968d91d1a67c63871ce5b2c1613c49676fe363bf2f6e336059899ae5c");
}
