#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>
#include <vector>

#include "dsp/FloatChecks.h"
#include "dsp/Noise.h"
#include "dsp/Oscillator.h"
#include "dsp/WaveBank.h"

using namespace racso;
using Catch::Approx;

namespace
{
// Plain iterative radix-2 FFT (test-only).
void fft(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * std::numbers::pi / static_cast<double>(len);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w(1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k];
                const auto v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// Average power spectral density (mean |X[k]|^2 per bin) over [f0, f1] Hz.
double bandAverage(const std::vector<double>& psd, double sr, int fftSize, double f0, double f1)
{
    const int k0 = static_cast<int>(std::ceil(f0 / sr * fftSize));
    const int k1 = static_cast<int>(std::floor(f1 / sr * fftSize));
    double s = 0.0;
    for (int k = k0; k <= k1; ++k)
        s += psd[static_cast<size_t>(k)];
    return s / (k1 - k0 + 1);
}

std::vector<double> averagedPsd(Noise& n, int fftSize, int frames, bool hann)
{
    std::vector<double> psd(static_cast<size_t>(fftSize / 2), 0.0);
    for (int f = 0; f < frames; ++f)
    {
        std::vector<std::complex<double>> buf(static_cast<size_t>(fftSize));
        for (int i = 0; i < fftSize; ++i)
        {
            const double w = hann ? 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / fftSize) : 1.0;
            buf[static_cast<size_t>(i)] = w * n.process();
        }
        fft(buf);
        for (int k = 0; k < fftSize / 2; ++k)
            psd[static_cast<size_t>(k)] += std::norm(buf[static_cast<size_t>(k)]);
    }
    return psd;
}

double advance(double ph, double inc)
{
    ph += inc;
    return ph >= 1.0 ? ph - 1.0 : ph;
}
} // namespace

TEST_CASE("oscillator frequency is accurate", "[oscillator]")
{
    const double sr = 96000.0;
    const double inc = 440.0 / sr;
    WaveBank bank;
    Oscillator osc;
    osc.reset();
    osc.setWave(Waveform::Saw, bank);

    int crossings = 0;
    float prev = osc.process(inc);
    for (int i = 1; i < static_cast<int>(sr); ++i)
    {
        const float x = osc.process(inc);
        if (prev < 0.0f && x >= 0.0f)
            ++crossings;
        prev = x;
    }
    REQUIRE(crossings == Approx(440).margin(1));
}

TEST_CASE("pulse duty cycle follows pw", "[oscillator]")
{
    const double sr = 96000.0;
    const double inc = 100.0 / sr;
    WaveBank bank;

    for (const float pw : {0.25f, 0.5f, 0.8f})
    {
        Oscillator osc;
        osc.reset();
        osc.setWave(Waveform::Pulse, bank);
        osc.setPulseWidth(pw);

        const int n = 96000; // exactly 100 cycles
        int positive = 0;
        double sum = 0.0;
        float peak = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float x = osc.process(inc);
            positive += x > 0.0f ? 1 : 0;
            sum += x;
            peak = std::max(peak, std::abs(x));
        }
        INFO("pw = " << pw);
        REQUIRE(static_cast<double>(positive) / n == Approx(pw).margin(0.02));
        REQUIRE(sum / n == Approx(0.0).margin(0.01));
        REQUIRE(peak > 0.9f); // stays near full scale
        REQUIRE(peak < 1.4f);
    }
}

TEST_CASE("pulse stays DC free at a high pitch", "[oscillator]")
{
    const double inc = 3000.0 / 96000.0;
    WaveBank bank;
    Oscillator osc;
    osc.reset();
    osc.setWave(Waveform::Pulse, bank);
    osc.setPulseWidth(0.1f);
    double sum = 0.0;
    const int n = 96000;
    for (int i = 0; i < n; ++i)
        sum += osc.process(inc);
    REQUIRE(sum / n == Approx(0.0).margin(0.01));
}

TEST_CASE("shape morph endpoints", "[oscillator]")
{
    const double inc = 523.25 / 48000.0;
    WaveBank bank;
    const auto blend = WaveTable::selectMip(inc);

    struct Case
    {
        Waveform wave;
        const WaveTable* from;
        const WaveTable* to;
    };
    const auto* c = bank.custom();
    REQUIRE(c != nullptr);
    const Case cases[] = {
        {Waveform::Saw, &bank.saw(), &c->tables[0]},
        {Waveform::Triangle, &bank.triangle(), &c->tables[0]},
        {Waveform::Sine, &bank.sine(), &c->tables[0]},
        {Waveform::Custom1, &c->tables[0], &c->tables[1]},
        {Waveform::Custom4, &c->tables[3], &c->tables[4]},
        {Waveform::Custom8, &c->tables[7], &c->tables[0]}, // wraps to Custom1
    };

    for (const auto& cs : cases)
    {
        for (const float shape : {0.0f, 1.0f})
        {
            Oscillator osc;
            osc.reset(0.125);
            osc.setWave(cs.wave, bank);
            osc.setShape(shape);

            const WaveTable& ref = shape == 0.0f ? *cs.from : *cs.to;
            double ph = 0.125;
            float maxDiff = 0.0f;
            for (int i = 0; i < 4000; ++i)
            {
                const float expected = ref.read(ph, blend);
                maxDiff = std::max(maxDiff, std::abs(osc.process(inc) - expected));
                ph = advance(ph, inc);
            }
            INFO("wave " << static_cast<int>(cs.wave) << " shape " << shape);
            REQUIRE(maxDiff < 1e-5f);
        }
    }

    // A mid morph is the linear mix of the two endpoints.
    Oscillator osc;
    osc.reset(0.0);
    osc.setWave(Waveform::Saw, bank);
    osc.setShape(0.25f);
    double ph = 0.0;
    for (int i = 0; i < 500; ++i)
    {
        const float expected = 0.75f * bank.saw().read(ph, blend) + 0.25f * c->tables[0].read(ph, blend);
        REQUIRE(osc.process(inc) == Approx(expected).margin(1e-5));
        ph = advance(ph, inc);
    }
}

TEST_CASE("pulse morph endpoint matches custom 1", "[oscillator]")
{
    const double inc = 200.0 / 48000.0;
    WaveBank bank;
    const auto blend = WaveTable::selectMip(inc);
    Oscillator osc;
    osc.reset(0.0);
    osc.setWave(Waveform::Pulse, bank);
    osc.setShape(1.0f);
    double ph = 0.0;
    for (int i = 0; i < 1000; ++i)
    {
        REQUIRE(osc.process(inc) == Approx(bank.custom()->tables[0].read(ph, blend)).margin(1e-5));
        ph = advance(ph, inc);
    }
}

TEST_CASE("oscillator follows a republished custom set after refreshTables", "[oscillator]")
{
    const double inc = 300.0 / 48000.0;
    WaveBank bank;
    Oscillator osc;
    osc.reset(0.0);
    osc.setWave(Waveform::Custom1, bank);

    auto h = WaveBank::defaultCustomHarmonics();
    h[0] = h[3]; // Custom1 now holds the bell recipe
    bank.publishCustom(makeCustomWaveSet(h));
    osc.refreshTables();

    const auto blend = WaveTable::selectMip(inc);
    double ph = 0.0;
    for (int i = 0; i < 300; ++i)
    {
        REQUIRE(osc.process(inc) == Approx(bank.custom()->tables[0].read(ph, blend)).margin(1e-5));
        ph = advance(ph, inc);
    }
}

TEST_CASE("wrapped flags the sample the phase wrapped", "[oscillator]")
{
    Oscillator osc;
    WaveBank bank;
    osc.reset(0.0);
    osc.setWave(Waveform::Sine, bank);
    const double inc = 0.1;
    int wraps = 0;
    for (int i = 1; i <= 100; ++i)
    {
        osc.process(inc);
        if (osc.wrapped())
        {
            ++wraps;
            REQUIRE(osc.fracSinceWrap() >= 0.0);
            REQUIRE(osc.fracSinceWrap() < 1.0);
        }
    }
    REQUIRE(wraps >= 9);
    REQUIRE(wraps <= 10);
}

TEST_CASE("hard sync locks slave period to master", "[oscillator]")
{
    const double sr = 96000.0;
    const double masterInc = 100.0 / sr;
    const double slaveInc = 270.0 / sr;
    WaveBank bank;

    Oscillator master, slave;
    master.reset(0.0);
    slave.reset(0.37);
    master.setWave(Waveform::Saw, bank);
    slave.setWave(Waveform::Saw, bank);

    const int settle = static_cast<int>(0.1 * sr);
    const int length = static_cast<int>(0.5 * sr);
    const int period = 960;
    std::vector<float> out(static_cast<size_t>(settle + length + period));
    for (auto& s : out)
    {
        master.process(masterInc);
        if (master.wrapped())
            slave.hardSync(master.fracSinceWrap(), slaveInc);
        s = slave.process(slaveInc);
    }

    float maxDiff = 0.0f;
    for (int i = settle; i < settle + length; ++i)
        maxDiff = std::max(maxDiff, std::abs(out[static_cast<size_t>(i)] - out[static_cast<size_t>(i + period)]));
    REQUIRE(maxDiff < 1e-3f);

    // It really is synced: a free-running 270 Hz slave does not repeat every 960 samples.
    Oscillator free;
    free.reset(0.37);
    free.setWave(Waveform::Saw, bank);
    std::vector<float> f(out.size());
    for (auto& s : f)
        s = free.process(slaveInc);
    float freeDiff = 0.0f;
    for (int i = settle; i < settle + length; ++i)
        freeDiff = std::max(freeDiff, std::abs(f[static_cast<size_t>(i)] - f[static_cast<size_t>(i + period)]));
    REQUIRE(freeDiff > 0.1f);
}

TEST_CASE("hard sync crossfades the reset instead of jumping", "[oscillator]")
{
    // Sync a sine slave near its peak back to phase 0: without a crossfade the output would
    // jump by ~1 in one sample. It must instead be spread over several samples.
    WaveBank bank;
    const double inc = 0.01;
    Oscillator osc;
    osc.reset(0.0);
    osc.setWave(Waveform::Sine, bank);
    for (int i = 0; i < 25; ++i) // phase reaches 0.25 (sine peak)
        osc.process(inc);
    const float before = osc.process(inc); // sine at phase 0.25
    REQUIRE(before > 0.99f);
    osc.hardSync(0.0, inc); // new phase 0
    float prev = before;
    float maxStep = 0.0f;
    std::vector<float> seq;
    for (int i = 0; i < 8; ++i)
    {
        const float x = osc.process(inc);
        seq.push_back(x);
        maxStep = std::max(maxStep, std::abs(x - prev));
        prev = x;
    }
    REQUIRE(maxStep < 0.35f);
    // After the 4-sample fade the output follows the new phase exactly (sample k is at phase k*inc).
    REQUIRE(seq[5] == Approx(std::sin(2.0 * std::numbers::pi * 5.0 * inc)).margin(1e-3));
}

TEST_CASE("white noise is bounded, zero-mean and uniform", "[oscillator]")
{
    Noise n;
    n.setType(NoiseType::White);
    double sum = 0.0, sumSq = 0.0;
    float lo = 1.0f, hi = -1.0f;
    const int count = 200000;
    for (int i = 0; i < count; ++i)
    {
        const float x = n.process();
        lo = std::min(lo, x);
        hi = std::max(hi, x);
        sum += x;
        sumSq += static_cast<double>(x) * x;
    }
    REQUIRE(lo >= -1.0f);
    REQUIRE(hi <= 1.0f);
    REQUIRE(lo < -0.99f);
    REQUIRE(hi > 0.99f);
    REQUIRE(sum / count == Approx(0.0).margin(0.01));
    REQUIRE(sumSq / count == Approx(1.0 / 3.0).margin(0.01)); // uniform variance
}

TEST_CASE("pink noise has roughly unit peak and no DC", "[oscillator]")
{
    Noise n;
    n.setType(NoiseType::Pink);
    double sum = 0.0;
    float peak = 0.0f;
    const int count = 1000000;
    for (int i = 0; i < count; ++i)
    {
        const float x = n.process();
        peak = std::max(peak, std::abs(x));
        sum += x;
    }
    REQUIRE(peak > 0.5f);
    REQUIRE(peak < 1.5f);
    REQUIRE(std::abs(sum / count) < 0.01);
}

TEST_CASE("pink noise spectrum slopes", "[oscillator]")
{
    const double sr = 48000.0;
    const int fftSize = 4096;
    const int frames = 200;

    Noise n;
    n.setType(NoiseType::Pink);
    for (int i = 0; i < 10000; ++i) // let the filter settle
        n.process();

    const auto psd = averagedPsd(n, fftSize, frames, true);
    const double drop = 10.0 * std::log10(bandAverage(psd, sr, fftSize, 250.0, 500.0)
                                          / bandAverage(psd, sr, fftSize, 4000.0, 8000.0));
    INFO("pink band difference " << drop << " dB");
    REQUIRE(drop >= 9.0);
    REQUIRE(drop <= 15.0);

    // White noise, by contrast, is flat.
    Noise w;
    w.setType(NoiseType::White);
    const auto wpsd = averagedPsd(w, fftSize, frames, false);
    const double wdrop = 10.0 * std::log10(bandAverage(wpsd, sr, fftSize, 250.0, 500.0)
                                           / bandAverage(wpsd, sr, fftSize, 4000.0, 8000.0));
    INFO("white band difference " << wdrop << " dB");
    REQUIRE(std::abs(wdrop) < 1.5);
}

// Final review M3: a NaN / Inf phase increment (bad pitch input) is treated as 0 instead of poisoning
// the phase for good (checked with bit tests, since std::isfinite may be folded away by /fp:fast).
TEST_CASE("oscillator survives a non-finite phase increment", "[oscillator]")
{
    WaveBank bank;
    Oscillator osc;
    osc.setWave(Waveform::Saw, bank);
    osc.reset(0.25);
    for (const double bad : { std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
                              std::numeric_limits<double>::quiet_NaN() })
    {
        const float y = osc.process(bad);
        CHECK(isFiniteBits(y));
    }
    // Normal playback resumes with a finite, moving output.
    bool moved = false;
    float first = osc.process(0.01);
    for (int i = 0; i < 200; ++i)
    {
        const float y = osc.process(0.01);
        REQUIRE(isFiniteBits(y));
        moved = moved || y != first;
    }
    CHECK(moved);
}
