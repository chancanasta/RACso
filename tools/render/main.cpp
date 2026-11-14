// racso_render: renders RACso patches offline through the real (headless) processor.
//
//   racso_render --patch <file.racso|factory:Name> [--notes "60,64,67"] [--dur 4] [--sr 48000]
//                [--block 256] [--vel 0.8] --out out.wav
//   racso_render --all-factory <dir> [--notes ...] [--dur ...] [--sr ...] [--block ...]
//
// Per render it prints the peak (dBFS), the peak before the safety limiter, the DC offset of each
// channel, the NaN/Inf count and a denormal warning when a block took more than 5x the median.
// Exit code: 0 when every render is clean, 1 when any render has NaN/Inf, |DC| > 0.01 or a peak
// above 0 dBFS, 2 for usage / file errors.

#include <cstdio>
#include <map>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include "plugin/OfflineRender.h"
#include "plugin/Patch.h"
#include "plugin/PluginProcessor.h"

using namespace racso;

namespace
{
void usage()
{
    std::fprintf(stderr,
                 "usage: racso_render --patch <file.racso|factory:Name> --out out.wav\n"
                 "                    [--notes \"60,64,67\"] [--dur 4] [--sr 48000] [--block 256] [--vel 0.8]\n"
                 "       racso_render --all-factory <dir> [--notes ...] [--dur ...] [--sr ...] [--block ...]\n");
}

// Prints one result line; returns true when the render is clean.
bool report(const juce::String& label, const RenderStats& st)
{
    const bool ok = st.clean();
    std::printf("%-22s peak %7.2f dBFS  pre-limiter %7.2f dBFS%s  DC L %+.5f R %+.5f  NaN/Inf %d  %s\n",
                label.toRawUTF8(), st.peakDb(), st.preLimiterPeakDb(), st.limiterEngaged() ? " (LIMITING)" : "",
                st.dcL, st.dcR, st.nonFinite, ok ? "OK" : "FAIL");
    if (st.slowBlocks > 0)
        std::printf("%-22s WARNING: %d block(s) took > 5x the median (%.3f ms, max %.3f ms): possible denormals\n",
                    label.toRawUTF8(), st.slowBlocks, st.medianBlockMs, st.maxBlockMs);
    std::fflush(stdout);
    return ok;
}

struct TempFolder
{
    TempFolder()
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile("racso_render_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64())))
    {
        dir.createDirectory();
    }
    ~TempFolder() { dir.deleteRecursively(); }
    juce::File dir;
};

bool loadPatch(RacsoProcessor& proc, const juce::String& spec)
{
    if (spec.startsWith("factory:"))
    {
        const auto name = spec.fromFirstOccurrenceOf("factory:", false, false);
        const int index = proc.presets().indexOf(name);
        if (index < 0 || !proc.presets().at(index).factory)
        {
            std::fprintf(stderr, "no factory preset named '%s'\n", name.toRawUTF8());
            return false;
        }
        return proc.presets().load(index);
    }

    const juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile(spec);
    const auto xml = juce::parseXML(file);
    if (xml == nullptr)
    {
        std::fprintf(stderr, "cannot read '%s'\n", file.getFullPathName().toRawUTF8());
        return false;
    }
    juce::String warning;
    const auto patch = patchFromXml(*xml, warning);
    if (!patch)
    {
        std::fprintf(stderr, "'%s' is not a RACso patch\n", file.getFullPathName().toRawUTF8());
        return false;
    }
    if (warning.isNotEmpty())
        std::fprintf(stderr, "warning: %s\n", warning.toRawUTF8());
    proc.applyPatch(*patch);
    return true;
}
} // namespace

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    std::map<juce::String, juce::String> args;
    for (int i = 1; i < argc; ++i)
    {
        const juce::String key(argv[i]);
        if (!key.startsWith("--") || i + 1 >= argc)
        {
            usage();
            return 2;
        }
        args[key.substring(2)] = juce::String(argv[++i]);
    }

    RenderOptions opts;
    opts.seconds = 4.0;
    if (args.count("notes") != 0)
    {
        opts.notes.clear();
        for (const auto& t : juce::StringArray::fromTokens(args["notes"], ", ", ""))
            if (t.isNotEmpty())
                opts.notes.push_back(juce::jlimit(0, 127, t.getIntValue()));
    }
    if (args.count("dur") != 0)
        opts.seconds = juce::jlimit(0.01, 600.0, args["dur"].getDoubleValue());
    if (args.count("sr") != 0)
        opts.sampleRate = juce::jlimit(8000.0, 384000.0, args["sr"].getDoubleValue());
    if (args.count("block") != 0)
        opts.blockSize = juce::jlimit(1, 8192, args["block"].getIntValue());
    if (args.count("vel") != 0)
        opts.velocity = juce::jlimit(0.01f, 1.0f, args["vel"].getFloatValue());

    TempFolder userFolder; // the processor's user presets / settings never touch the real ones

    if (args.count("all-factory") != 0)
    {
        const juce::File dir = juce::File::getCurrentWorkingDirectory().getChildFile(args["all-factory"]);
        if (!dir.createDirectory())
        {
            std::fprintf(stderr, "cannot create '%s'\n", dir.getFullPathName().toRawUTF8());
            return 2;
        }
        bool allOk = true;
        int count = 0;
        RacsoProcessor lister(userFolder.dir);
        for (int i = 0; i < lister.presets().size(); ++i)
        {
            const auto info = lister.presets().at(i);
            if (!info.factory)
                continue;
            RacsoProcessor proc(userFolder.dir); // fresh processor per preset: no state carries over
            if (!proc.presets().load(i))
            {
                std::fprintf(stderr, "cannot load factory preset '%s'\n", info.name.toRawUTF8());
                allOk = false;
                continue;
            }
            juce::AudioBuffer<float> audio;
            const auto st = renderNotes(proc, opts, &audio);
            allOk = report(info.name, st) && allOk;
            const auto out = dir.getChildFile(info.name + ".wav");
            if (!writeWav(out, audio, opts.sampleRate))
            {
                std::fprintf(stderr, "cannot write '%s'\n", out.getFullPathName().toRawUTF8());
                return 2;
            }
            ++count;
        }
        std::printf("%d factory preset(s) rendered to %s\n", count, dir.getFullPathName().toRawUTF8());
        return allOk ? 0 : 1;
    }

    if (args.count("patch") == 0 || args.count("out") == 0)
    {
        usage();
        return 2;
    }

    RacsoProcessor proc(userFolder.dir);
    if (!loadPatch(proc, args["patch"]))
        return 2;
    juce::AudioBuffer<float> audio;
    const auto st = renderNotes(proc, opts, &audio);
    const bool ok = report(args["patch"], st);
    const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(args["out"]);
    if (!writeWav(out, audio, opts.sampleRate))
    {
        std::fprintf(stderr, "cannot write '%s'\n", out.getFullPathName().toRawUTF8());
        return 2;
    }
    return ok ? 0 : 1;
}
