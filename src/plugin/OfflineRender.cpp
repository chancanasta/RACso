#include "plugin/OfflineRender.h"

#include <algorithm>
#include <chrono>

#include <juce_audio_formats/juce_audio_formats.h>

#include "dsp/FloatChecks.h"
#include "dsp/Limiter.h"
#include "plugin/PluginProcessor.h"

namespace racso
{
bool RenderStats::limiterEngaged() const
{
    return preLimiterPeak > SafetyLimiter::kThreshold;
}

RenderStats renderNotes(RacsoProcessor& proc, const RenderOptions& opts, juce::AudioBuffer<float>* out)
{
    using Clock = std::chrono::steady_clock;

    const int block = std::max(1, opts.blockSize);
    const int total = std::max(0, static_cast<int>(std::lround(opts.seconds * opts.sampleRate)));
    const int preroll = std::max(0, static_cast<int>(std::lround(opts.prerollSeconds * opts.sampleRate)));
    const int releaseAt = static_cast<int>(std::lround(std::clamp(opts.holdFraction, 0.0, 1.0) * total));
    const auto velocity = static_cast<juce::uint8>(std::clamp(static_cast<int>(std::lround(opts.velocity * 127.0f)), 1, 127));

    proc.setRateAndBufferSizeDetails(opts.sampleRate, block);
    proc.prepareToPlay(opts.sampleRate, block);

    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    if (out != nullptr)
        out->setSize(2, total, false, true, false);

    // Pre-roll: lets a just-loaded patch finish its fade and its smoothers settle.
    for (int done = 0; done < preroll; done += block)
    {
        const int n = std::min(block, preroll - done);
        buf.setSize(2, n, false, false, true);
        buf.clear();
        midi.clear();
        proc.processBlock(buf, midi);
    }
    proc.engine().takePreLimiterPeak();

    RenderStats st;
    std::vector<double> blockMs;
    std::vector<bool> hasEvents; // blocks with MIDI (voice starts, cold caches) are not denormal suspects
    blockMs.reserve(static_cast<size_t>(total / block + 1));
    hasEvents.reserve(static_cast<size_t>(total / block + 1));
    double sumL = 0.0, sumR = 0.0;
    bool released = false;

    for (int done = 0; done < total; done += block)
    {
        const int n = std::min(block, total - done);
        buf.setSize(2, n, false, false, true);
        buf.clear();
        midi.clear();
        if (done == 0)
            for (const int note : opts.notes)
                midi.addEvent(juce::MidiMessage::noteOn(1, juce::jlimit(0, 127, note), velocity), 0);
        if (!released && releaseAt >= done && releaseAt < done + n)
        {
            for (const int note : opts.notes)
                midi.addEvent(juce::MidiMessage::noteOff(1, juce::jlimit(0, 127, note)), releaseAt - done);
            released = true;
        }

        hasEvents.push_back(!midi.isEmpty());
        const auto t0 = Clock::now();
        proc.processBlock(buf, midi);
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        blockMs.push_back(ms);
        st.processSeconds += ms * 0.001;

        for (int ch = 0; ch < 2; ++ch)
        {
            const float* d = buf.getReadPointer(ch);
            double& sum = ch == 0 ? sumL : sumR;
            for (int i = 0; i < n; ++i)
            {
                if (!isFiniteBits(d[i])) // not std::isfinite: robust against fast-math folding
                {
                    ++st.nonFinite;
                    continue;
                }
                sum += d[i];
                st.peak = std::max(st.peak, std::abs(d[i]));
            }
            if (out != nullptr)
                out->copyFrom(ch, done, buf, ch, 0, n);
        }
    }

    st.preLimiterPeak = proc.engine().takePreLimiterPeak();
    if (total > 0)
    {
        st.dcL = sumL / total;
        st.dcR = sumR / total;
    }
    if (!blockMs.empty())
    {
        auto sorted = blockMs;
        std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2), sorted.end());
        st.medianBlockMs = sorted[sorted.size() / 2];
        st.maxBlockMs = *std::max_element(blockMs.begin(), blockMs.end());
        const double limit = 5.0 * st.medianBlockMs;
        for (size_t i = 0; i < blockMs.size(); ++i)
            if (!hasEvents[i] && blockMs[i] > limit)
                ++st.slowBlocks;
    }
    proc.releaseResources();
    return st;
}

bool writeWav(const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (stream == nullptr)
        return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wav.createWriterFor(stream.get(), sampleRate, static_cast<unsigned int>(audio.getNumChannels()), 24, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release(); // the writer owns it now
    return writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
}
} // namespace racso
