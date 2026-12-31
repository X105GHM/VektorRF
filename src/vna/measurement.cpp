#include "network.h"
#include <fftw3.h>
#include <algorithm>
#include <numbers>
#include <random>
#include <stdexcept>

namespace vna
{
    namespace
    {
        constexpr double tau = 2 * std::numbers::pi;

        class Transform
        {
            fftwf_plan plan;

        public:
            std::vector<IQ> data;

            explicit Transform(int n, int direction) : data(n)
            {
                auto buffer = reinterpret_cast<fftwf_complex*>(data.data());
                plan = fftwf_plan_dft_1d(n, buffer, buffer, direction, FFTW_ESTIMATE);
                if (!plan)
                    throw std::runtime_error("VNA FFT");
            }

            Transform(const Transform&) = delete;

            ~Transform()
            {
                fftwf_destroy_plan(plan);
            }

            void run()
            {
                fftwf_execute(plan);
            }
        };

        void validate(const Config& cfg)
        {
            if ((cfg.points != 65 && cfg.points != 129 && cfg.points != 257 && cfg.points != 513) || cfg.averages < 4 ||
                cfg.averages > 128 || cfg.gain < 0 || cfg.gain > 60 || !std::isfinite(cfg.center) || cfg.hz(0) < 70e6 ||
                cfg.hz(cfg.points - 1) > 6e9)
                throw std::invalid_argument("VNA-Messbereich ungültig");
        }
    } // namespace

    SweepData correlate(const Config& cfg, std::span<const IQ> reference, std::span<const IQ> response)
    {
        validate(cfg);
        const int n = cfg.size();
        if (reference.size() != size_t(n) * cfg.averages || reference.size() != response.size())
            throw std::invalid_argument("Unvollständige Zweikanalmessung");
        Transform a(n, FFTW_FORWARD), b(n, FFTW_FORWARD);

        struct Bin
        {
            double aa = 0, bb = 0;
            C ba{};
        };

        std::vector<Bin> sum(cfg.points);
        Trace window(n);
        for (int i = 0; i < n; ++i)
            window[i] = float((cfg.simulation ? 1. : 1. - std::cos(tau * i / n)) / n);
        auto check = [](IQ x)
        {
            if (!std::isfinite(std::norm(x)) || std::abs(x.real()) >= .98f || std::abs(x.imag()) >= .98f)
                throw std::runtime_error("IQ ungültig oder übersteuert. Eingangspegel und Gain prüfen.");
        };
        for (int j = 0; j < cfg.averages; ++j)
        {
            for (int i = 0; i < n; ++i)
            {
                int k = j * n + i;
                check(reference[k]);
                check(response[k]);
                a.data[i] = reference[k] * window[i];
                b.data[i] = response[k] * window[i];
            }
            a.run();
            b.run();
            for (int i = 0; i < cfg.points; ++i)
            {
                C x = a.data[n / 8 + i], y = b.data[n / 8 + i];
                sum[i].aa += std::norm(x);
                sum[i].bb += std::norm(y);
                sum[i].ba += y * std::conj(x);
            }
        }
        SweepData out(cfg.points);
        for (int i = 0; i < cfg.points; ++i)
        {
            auto [aa, bb, ba] = sum[i];
            auto& m = out[i];
            m.refDb = 10 * std::log10(std::max(1e-16, aa / cfg.averages));
            if (aa > 0 && bb > 0)
            {
                m.coherence = std::min(1., std::norm(ba) / (aa * bb));
                m.ratio = ba / aa;
                m.valid = m.refDb >= -70 && m.coherence >= .8;
            }
        }
        return out;
    }

    #ifdef VECTORRF_TEST
        // Passive series impedance with a matched delay on each side.
        Ports model(double hz, double center)
        {
            double x = (hz - center) / 50e6;
            C z(6, 140 * x), t = 100. / (100. + z), g = z / (100. + z);
            C cable = std::polar(.97, -tau * hz * 12e-9);
            return {t * cable, t * cable, g * cable, g * cable};
        }

        SweepData simulate(const Config& cfg, Port port, Standard standard)
        {
            validate(cfg);
            if (!cfg.simulation)
                throw std::invalid_argument("Simulation deaktiviert");
            int n = cfg.size();
            std::vector<IQ> ref(n * cfg.averages), meas(ref.size());
            Transform tx(n, FFTW_BACKWARD), rx(n, FFTW_BACKWARD);
            std::mt19937 gen(123);
            std::uniform_real_distribution<double> phase(-std::numbers::pi, std::numbers::pi);
            std::vector<C> h(cfg.points);
            for (int i = 0; i < cfg.points; ++i)
            {
                double f = cfg.hz(i);
                auto s = model(f, cfg.center);
                if (standard == Through)
                    s = {1., 1., 0., 0.};
                bool reverse = port == S12 || port == S22;
                C d = std::polar(.035, reverse ? .53 : .3);
                C source = std::polar(.09, reverse ? -.45 : .6);
                C load = std::polar(.075, reverse ? .8 : -.3);
                C tracking = std::polar(reverse ? .76 : .83, -tau * f * 3.1e-9);
                C out = s[reverse ? S11 : S22];
                C g = s[reverse ? S22 : S11] + load * s[S12] * s[S21] / (1. - load * out);
                if (standard >= Open)
                    g = standard == Open ? 1. : standard == Short ? -1. : 0.;
                h[i] = port >= S11 ? d + tracking * g / (1. - source * g) : tracking * s[port] / ((1. - load * out) * (1. - source * g));
            }
            for (int j = 0; j < cfg.averages; ++j)
            {
                std::fill(tx.data.begin(), tx.data.end(), IQ{});
                std::fill(rx.data.begin(), rx.data.end(), IQ{});
                for (int i = 0; i < cfg.points; ++i)
                {
                    C reference = std::polar(.12 / std::sqrt(cfg.points), phase(gen));
                    tx.data[n / 8 + i] = IQ(reference);
                    rx.data[n / 8 + i] = IQ(reference * h[i]);
                }
                tx.run();
                rx.run();
                std::copy(tx.data.begin(), tx.data.end(), ref.begin() + j * n);
                std::copy(rx.data.begin(), rx.data.end(), meas.begin() + j * n);
            }
            return correlate(cfg, ref, meas);
        }
    #endif
} // namespace vna
