#include "protocols/stream.h"
#include "protocols/schema.h"
#include <QFile>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QtEndian>
#include <iostream>
#include <random>
#include <stdexcept>
using namespace protocol;
using namespace std::chrono_literals;

void check(bool valid, const char* message) {
    if (!valid)
        throw std::runtime_error(message);
}
QByteArray trailer(QByteArray b) {
    char crc[4];
    qToLittleEndian(crc32(b), crc);
    return b.append(crc, 4);
}
void write(const QString& path, const QByteArray& data) {
    QFile f(path);
    check(f.open(QIODevice::WriteOnly) && f.write(data) == data.size(), "write");
}

// Offline fixture only. Scrambler here uses a shift array, separate from the decoder.
std::vector<IQ> waveform(QByteArray bytes, bool corrupt = false) {
    char header[6] = {10};
    qToLittleEndian<quint16>(quint16(bytes.size() * 8), header + 2);
    qToLittleEndian<quint16>(plcpCrc({header, 4}), header + 4);
    if (corrupt)
        header[4] ^= 1;
    auto stream = QByteArray(16, '\xff') + QByteArray::fromHex("a0f3") + QByteArray(header, 6) + bytes;
    int delay[] = {0, 1, 1, 0, 1, 1, 0};
    std::vector<IQ> result(893);
    std::mt19937 gen(37);
    std::normal_distribution<float> noise(0, .035f);
    int sign = 1;
    for (quint8 byte : stream)
        for (int k = 0; k < 8; k++) {
            int raw = ((byte >> k) & 1) ^ delay[3] ^ delay[6];
            for (int i = 6; i > 0; i--)
                delay[i] = delay[i - 1];
            delay[0] = raw;
            if (raw)
                sign = -sign;
            for (char chip : QByteArray("+-++-+++---"))
                for (int i = 0; i < 2; i++) {
                    float phase = float(.012 * result.size() + .7);
                    result.push_back(float(sign * (chip == '+' ? 1 : -1)) * std::polar(.3f, phase) +
                                     IQ(noise(gen), noise(gen)));
                }
        }
    return result;
}

Snapshot waitFor(Stream& stream, bool live = false) {
    auto deadline = std::chrono::steady_clock::now() + 15s;
    Frames received;
    do {
        std::this_thread::sleep_for(20ms);
        auto s = stream.poll();
        if (!s.error.isEmpty())
            throw std::runtime_error(s.error.toStdString());
        if (!live)
            received.insert(received.end(), s.frames.begin(), s.frames.end());
        if (s.done || (live && s.samples >= 66000000)) {
            s.frames = std::move(received);
            return s;
        }
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("timeout");
}

int main(int argc, char** argv) try {
    if (argc == 2 && std::string(argv[1]) == "--hardware") {
        Stream stream(6, 28);
        auto s = waitFor(stream, true);
        std::cout << s.samples << " samples at 22 MS/s, " << s.gaps << " gaps\n";
        return s.gaps ? 1 : 0;
    }
    check(crc32("123456789") == 0xcbf43926 && plcpCrc("123456789") == 0x906e, "CRC");
    check(plcpCrc(QByteArray::fromHex("0a00c000")) == 0xeada, "IEEE PLCP example");
    auto head = QByteArray::fromHex("d0000000 ffffffffffff 020304050607 ffffffffffff 3012 7f18fe3401020304");
    auto payload = head + QByteArray::fromHex("dd0718fe340412aabb dd0618fe340402cc");
    auto bytes = trailer(payload);
    auto f = parse(bytes, {});
    check(f && f->sequence == 0x123 && f->matches("ESP-NOW", "02:03") && f->payload.toHex() == "aabbcc",
          "v2");
    check(!parse(trailer(payload.chopped(1)), {}), "truncated");
    payload[38] = 2;
    check(!parse(trailer(payload), {}), "bad chain");
    auto bad = bytes;
    bad.back() ^= 1;
    check(parse(bad, {})->fcs == Fcs::Bad && parse(bad, {})->payload.isEmpty(), "bad FCS");
    payload[1] = 0x40;
    check(parse(trailer(payload), {})->kind == "Geschützt" && parse(trailer(payload), {})->payload.isEmpty(),
          "protected");
    check(example(0, 6).info.contains("RF-Labor") && example(1, 6).payload.size() == 5, "examples");
    // Independent AESCCM fixture, synthetic unicast action, PN 060504030201.
    auto protectedBytes =
        QByteArray::fromHex("d0400000 020000000009 020304050607 ffffffffffff 3012 0102002003040506"
                            "b5616edb61a7d4ef73397ae0bdc457ce1aea079bfe53ec3e87d1");
    auto locked = parse(trailer(protectedBytes), {}).value();
    PeerKey key;
    check(!key.configure("02:03:04:05:06:07", "invalid"), "invalid LMK");
    check(key.configure("02:03:04:05:06:07", "000102030405060708090a0b0c0d0e0f"), "LMK");
    key.apply(locked);
    check(locked.kind == "ESP-NOW" && locked.payload.toHex() == "aabbcc", "authenticated LMK");
    protectedBytes.back() ^= 1;
    auto altered = parse(trailer(protectedBytes), {}).value();
    key.apply(altered);
    check(altered.kind == "Geschützt" && altered.payload.isEmpty(), "invalid tag");
    key.clear();
    key.apply(locked);
    check(locked.kind == "Geschützt" && locked.payload.isEmpty(), "key removal");

    auto fields = schema(R"([{"name":"a","type":"int16_t","offset":0,"endian":"big","scale":2,"bias":1},
        {"name":"b","type":"bits","offset":2,"bit":1,"width":3},
        {"name":"c","type":"uint64_t","offset":3},{"name":"d","type":"string","offset":11,"size":2},
        {"name":"e","type":"float","offset":13},{"name":"f","type":"double","offset":17},
        {"name":"g","type":"int64_t","offset":3},{"name":"h","type":"bool","offset":2}])");
    auto data = QByteArray::fromHex("fffe 0a ffffffffffffffff 4142 0000803f 0000000000000040");
    QStringList values;
    for (auto& field : fields)
        values << field.read(data).text;
    check(values.join(",") == "-3,5,18446744073709551615,AB,1,2,-1,true", "values");
    check(!std::isfinite(fields[0].read({}).number), "short payload");
    try {
        schema(R"([{"name":"a","offset":0,"type":"bits","bit":2,"width":64}])");
        return 1;
    } catch (const std::invalid_argument&) {
    }

    auto wave = waveform(bytes);
    Dsss d;
    auto broken = waveform(bytes, true);
    check(d.feed(broken, 0, 6).headers == 0, "bad PLCP");
    d.reset();
    int count = 0;
    for (size_t i = 0; i < wave.size(); i += 509) {
        auto block =
            d.feed(std::span(wave).subspan(i, std::min<size_t>(509, wave.size() - i)), i / d.rate(), 6);
        for (auto& frame : block.frames) {
            check(frame.fcs == Fcs::Good && frame.payload == f->payload &&
                      std::abs(frame.rx.seconds - 893 / d.rate()) < 1e-8,
                  "DSSS");
            count++;
        }
    }
    check(count == 1, "stream split");
    auto large = head;
    for (int i = 0; i < 6; i++) {
        large += QByteArray::fromHex("ddfa18fe3404");
        large += char(i == 5 ? 2 : 18);
        large += QByteArray(245, char(i));
    }
    auto longWave = waveform(trailer(large));
    for (int ppm : {-40, 40}) {
        std::vector<IQ> drifted;
        for (size_t i = 0;; i++) {
            auto index = size_t(std::llround(i * (1 + ppm * 1e-6)));
            if (index >= longWave.size())
                break;
            drifted.push_back(longWave[index]);
        }
        drifted.resize(drifted.size() + 32);
        d.reset();
        auto block = d.feed(drifted, 0, 6);
        check(block.frames.size() == 1 && block.frames.front().payload.size() == 1470, "v2 clock drift");
    }
    d.reset();
    d.feed(std::span(wave).first(6000), 0, 6);
    d.reset();
    check(d.feed(std::span(wave).subspan(6000), 0, 6).frames.empty(), "stream gap");

    QTemporaryDir tmp;
    check(tmp.isValid(), "tmp");
    auto path = tmp.filePath("test.cf32");
    write(path,
          QByteArray::fromRawData(reinterpret_cast<const char*>(wave.data()), wave.size() * sizeof(IQ)));
    Stream stream(6, 20, path);
    auto capture = waitFor(stream);
    check(capture.frames.size() == 1 && capture.constellation.size() == 256 && capture.windows > 0, "file");
    auto mismatch = tmp.filePath("B220_2437000000Hz_8000000sps_RX0.cf32");
    write(mismatch, QByteArray(8, 0));
    Stream wrong(6, 20, mismatch);
    try {
        waitFor(wrong);
        return 1;
    } catch (const std::runtime_error& e) {
        check(std::string(e.what()).find("22 MS/s") != std::string::npos, "rate mismatch");
    }
    auto pcap = QByteArray::fromHex(
        "d4c3b2a1 02000400 00000000 00000000 ffff0000 7f000000 01000000 20a10700 00000000 00000000");
    auto record = QByteArray::fromHex("00000f00 2e000000 1002 8509 a000 c0") + bytes;
    for (int i : {32, 36})
        qToLittleEndian<quint32>(quint32(record.size()), pcap.data() + i);
    auto file = tmp.filePath("test.pcap");
    write(file, pcap + record);
    auto result = readPcap(file);
    check(result.size() == 1 && result[0].rx.seconds == 1.5 && result[0].rx.channel == 6 &&
              result[0].rx.level == -64 && result[0].fcs == Fcs::Good,
          "radiotap");
    write(file, pcap + record.chopped(1));
    try {
        readPcap(file);
        return 1;
    } catch (const std::runtime_error&) {
    }
    for (bool json : {true, false}) {
        saveFrames(file, result, "Test", json);
        QFile input(file);
        check(input.open(QIODevice::ReadOnly), "export file");
        auto text = input.readAll();
        check(text.contains("aabbcc") &&
                  (json ? QJsonDocument::fromJson(text).isArray() : text.count('\n') == 2),
              "export");
    }
    std::cout << "Protocol checks passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 2;
}
