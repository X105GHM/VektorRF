#include "protocols/pulses.h"
#include "spectrum/worker.h"
#include <QTemporaryDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <iostream>

int main()
try
{
    auto check = [](bool pass, const char* s)
    {
        if (!pass)
            throw std::runtime_error(s);
    };
    std::vector<IQ> iq;
    auto run = [&](int us, float v)
    {
        iq.insert(iq.end(), 2 * us, IQ(v, 0));
    };
    run(65000, .0004f);
    run(24, .5f); // less than four ticks, no edge
    run(800, .0004f);
    const QString payload = "101000110011001100001111";
    for (int repeat = 0; repeat < 2; repeat++)
    {
        for (auto bit : payload)
        {
            run(bit == '0' ? 464 : 1392, .08f);
            run(bit == '0' ? 1392 : 464, .0004f);
        }
        run(464, .08f);
        run(12000, .0004f);
    }
    run(35000, .0004f);
    for (bool automatic : {true, false})
    {
        pulses::Detector detector(automatic ? std::optional<double>{} : -45.);
        bool done = false;
        for (size_t i = 0; i < iq.size() && !done; i += 1001)
            done = detector.push(std::span(iq).subspan(i, std::min<size_t>(1001, iq.size() - i)));
        auto& result = detector.result();
        check(done && !result.limited && result.packets.size() == 2, "trigger");
        for (auto& packet : result.packets)
        {
            check(packet.bits == payload && packet.hex == "A3330F", "PWM");
            check(packet.profile.contains("EV1527"), "profile");
            check(packet.edges[0].highUs == 1392 && packet.edges[0].lowUs == 464, "width");
        }
    }
    std::vector<pulses::Pair> ppm;
    for (auto b : payload)
        ppm.push_back({320, b == '0' ? 480 : 960});
    auto p = pulses::decode(ppm);
    check(p.bits == payload && p.profile.isEmpty(), "PPM");
    check(pulses::decode({{200, 500}, {80, 290}}).bits.isEmpty(), "insufficient");
    QTemporaryDir tmp;
    check(tmp.isValid(), "tmp");
    Recorder recorder;
    Settings config;
    config.rate = 2e6;
    config.simulation = true;
    auto path = tmp.filePath("capture.cf32");
    recorder.begin(path, config);
    for (size_t i = 0; i < iq.size(); i += 16384)
        recorder.push(std::span(iq).subspan(i, std::min<size_t>(16384, iq.size() - i)), 2 + i / config.rate);
    check(recorder.finish().isEmpty(), "finish");
    QFile file(path), meta(path + ".json");
    check(file.open(QIODevice::ReadOnly) && meta.open(QIODevice::ReadOnly), "files");
    check(file.readAll() == QByteArray::fromRawData(reinterpret_cast<const char*>(iq.data()), iq.size() * sizeof(IQ)), "IQ exact");
    auto header = QJsonDocument::fromJson(meta.readAll()).object();
    check(header["first_device_s"].toDouble() == 2 && header["samples"].toInteger() == qint64(iq.size()), "header");
    recorder.begin(path, config);
    check(!recorder.finish().isEmpty(), "overwrite");
    recorder.begin(tmp.filePath("gap.cf32"), config);
    recorder.push(std::span(iq).first(100), 1);
    recorder.fail("gap");
    recorder.push(std::span(iq).first(100), 2);
    check(recorder.finish() == "gap" && recorder.samples() == 100, "loss handling");
    std::cout << "Trigger, PWM, PPM and CF32 checks passed\n";
}
catch (const std::exception& e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
