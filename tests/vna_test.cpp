#include "vna/receiver.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <numbers>
using namespace vna;

void check(bool pass, const char* s)
{
    if (!pass)
        throw std::runtime_error(s);
}

// Independent scalar error equations for a non-reciprocal DUT. A symmetric
// through or attenuator alone would hide swaps between measurement paths.
void asymmetricSolt()
{
    Book b;
    const Ports dut{C(.71, -.13), C(.02, .031), C(-.15, .22), C(.27, .08)};
    auto measure = [&](Port in, Port out, Port tx, C direct, C match, C load, C reflect, C transfer)
    {
        auto put = [&](Port p, Standard st, C v)
        {
            b.data[p][st] = {{v, 1, -20, true}};
        };
        put(in, Load, direct);
        put(in, Open, direct + reflect / (1. - match));
        put(in, Short, direct - reflect / (1. + match));
        put(in, Through, direct + reflect * load / (1. - match * load));
        put(tx, Through, transfer / (1. - match * load));
        C det = dut[S11] * dut[S22] - dut[S21] * dut[S12];
        C den = 1. - match * dut[in] - load * dut[out] + match * load * det;
        put(in, Dut, direct + reflect * (dut[in] - load * det) / den);
        put(tx, Dut, transfer * dut[tx] / den);
    };
    measure(S11, S22, S21, {.06, .02}, {.15, -.04}, {-.09, .1}, {.8, .12}, {.61, -.3});
    measure(S22, S11, S12, {-.02, .04}, {-.1, .03}, {.12, .08}, {.71, -.12}, {.7, .1});
    for (auto p : {S21, S12, S11, S22})
    {
        auto value = b.value(p, 0, Solt);
        check(value && std::abs(*value - dut[p]) < 1e-12, "asymmetric SOLT");
    }
    b.data[S22][Open] = b.data[S22][Short];
    check(!b.value(S21, 0, Solt), "degenerate reverse standards");
    check(b.value(S11, 0, Local).has_value(), "independent forward OSL");
}
int main(int argc, char** argv)
try
{
    Config cfg;
    if (argc == 2 && std::string(argv[1]) == "--hardware")
    {
        cfg.simulation = false;
        Receiver rx;
        for (int i = 0; i < 3; ++i)
        {
            auto d = rx.read(cfg);
            auto count = std::count_if(d.begin(), d.end(),
                [](auto& x)
                {
                    return x.valid;
                });
            check(std::all_of(d.begin(), d.end(),
                      [](auto& x)
                      {
                          return std::isfinite(x.coherence) && x.refDb > -160;
                      }),
                "no data");
            std::cout << "Dual RX at " << rx.time() << " s, delay " << rx.latency * 1e6 << " us, " << d.size() << " bins, " << count
                      << " pass reference and coherence checks\n";
        }
        return 0;
    }
    asymmetricSolt();
    Book book;
    for (auto p : {S21, S12, S11, S22})
    {
        for (auto st : {Open, Short, Load, Through, Dut})
        {
            if (p < S11 && st >= Open)
                continue;
            book.data[p][st] = simulate(cfg, p, st);
        }
    }
    for (auto p : {S21, S12, S11, S22})
    {
        check(book.ready(p, Solt), "missing standard");
        auto c = calculate(cfg, book, p, Solt);
        for (auto pt : c)
        {
            check(pt.valid && std::abs(pt.s - model(pt.hz, cfg.center)[p]) < 2e-5, "SOLT");
            check(std::isfinite(pt.delayNs), "group delay");
        }
    }
    book.data[S21][Dut] = book.data[S21][Through];
    auto thru = calculate(cfg, book, S21, Local);
    for (auto pt : thru)
        check(std::abs(pt.s - 1.) < 1e-8, "through");
    for (auto [st, v] : {std::pair{Open, 1.}, {Short, -1.}, {Load, 0.}})
    {
        book.data[S11][Dut] = book.data[S11][st];
        for (auto pt : calculate(cfg, book, S11, Local))
            check(std::abs(pt.s - v) < 1e-7, "OSL");
    }
    auto matched = calculate(cfg, book, S11, Local)[0];
    check(std::abs(*matched.impedance() - 50.) < 1e-7 && std::abs(matched.scalar(Vswr) - 1) < 1e-7, "match");
    for (int i = 0; i < cfg.points; ++i)
    {
        auto z = std::polar(.5, -2 * std::numbers::pi * cfg.hz(i) * 10e-9);
        book.data[S21][Dut][i].ratio = z;
    }
    for (auto pt : calculate(cfg, book, S21, Raw))
        check(std::abs(pt.delayNs - 10) < 1e-6 && std::abs(pt.scalar(InsertionLoss) - 6.0206) < .0001, "delay");
    for (auto pt : calculate(cfg, book, S21, Raw, {5, 3.0103}, {5, 3.0103}))
        check(std::abs(pt.s - 1.) < 1e-6, "extension");
    book.data[S21][Dut][4].valid = false;
    auto c = calculate(cfg, book, S21, Raw);
    check(!c[4].valid && !std::isfinite(c[3].delayNs) && !std::isfinite(c[5].delayNs), "gap");
    book.data[S21][Through][0].ratio = 0;
    check(!book.value(S21, 0, Local), "singular");
    cfg.simulation = false;
    std::vector<IQ> a(cfg.size() * cfg.averages), b(a.size());
    for (auto& m : correlate(cfg, a, b))
        check(!m.valid, "no reference");
    for (int k = 0; k < int(a.size()); ++k)
    {
        a[k] = std::polar(.1f, float((k % 4) * std::numbers::pi / 2));
        b[k] = a[k] * IQ(.25f, -.5f);
    }
    auto tone = correlate(cfg, a, b);
    check(tone[128].valid && std::abs(tone[128].ratio - C(.25, -.5)) < 1e-5, "tone ratio");
    for (int k = 0; k < int(a.size()); ++k)
        if ((k / cfg.size()) % 2)
            b[k] = -b[k];
    check(!correlate(cfg, a, b)[128].valid, "uncorrelated");
    a[0] = IQ(1, 0);
    try
    {
        correlate(cfg, a, b);
        return 1;
    }
    catch (const std::runtime_error&)
    {
    }
    std::cout << "VNA calibration, wave reconstruction and dual RX checks passed\n";
}
catch (const std::exception& e)
{
    std::cerr << "VNA: " << e.what() << '\n';
    return 2;
}
