// DistortionBench: per-block CPU timing for Sledge Distortion, and the measured region
// for the CI instruction-count gate.
//
//   DistortionBench                      every scenario, table to stdout
//   DistortionBench --quick              the short set CI runs on every platform
//   DistortionBench --scenario a,b       only scenarios whose name contains a or b
//   DistortionBench --json out.json      also write the results as JSON (bench_ab.py reads it)
//   DistortionBench --instructions --scenario <exact name> --seconds 1
//                                        no timing: processes the blocks inside
//                                        sledge_bench_measured_region only, for
//                                        valgrind --tool=callgrind --toggle-collect
//   DistortionBench --list | --info
//
// Timing is per block with a steady clock, after a warm-up. The block's deadline is
// blockSize / sampleRate: p99 and max against it say how close a block came to a
// dropout, which an average CPU figure hides. Everything is seeded, so runs repeat.
// Build it in Release: Debug timings mean nothing.

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "../FactoryPresets.h"
#include "GitVersion.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <iostream>
#include <numeric>
#include <vector>

namespace
{
enum class Event { None, Automate, EqDraw, SubGuardToggle, Denormal };

struct Scenario
{
    juce::String name;
    double rate = 48000.0;
    int block = 64;
    int channels = 2;
    int osStages = 2;                 // 0 Off, 1 2x, 2 4x
    std::function<void(juce::AudioProcessorValueTreeState&)> setup;
    Event event = Event::None;
    bool quick = false;               // in the --quick set (CI timing smoke, every platform)
    bool gate = false;                // in the instruction-count gate (Linux CI)
};

void setParam(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

// Distortion on at a typical setting, nothing else engaged.
void drive70(juce::AudioProcessorValueTreeState& p)
{
    setParam(p, "globalMix", 100.0f);
    setParam(p, "distortionAmount", 70.0f);
    setParam(p, "distMix", 100.0f);
    setParam(p, "subGuardFreq", 0.0f);
}

void eqCurve(juce::AudioProcessorValueTreeState& p)
{
    // A smile with a notch: 12 dots off 0 dB, so a realistic number of bands run.
    const float dots[31] = { -6, 3, 4, 4, 3, 2, 1, 0, 0, -1, -2, -3, -3, -2, -12, -2, 0,
                             0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 3, 2, 1, 0 };
    setParam(p, "eqEnabled", 1.0f);
    for (int i = 0; i < 31; ++i)
        setParam(p, PluginProcessor::eqBandParamId(i), dots[i]);
}

std::vector<Scenario> allScenarios()
{
    auto with = [](std::function<void(juce::AudioProcessorValueTreeState&)> extra)
    {
        return [extra](juce::AudioProcessorValueTreeState& p) { drive70(p); extra(p); };
    };
    auto preset = [](const char* name)
    {
        return [name](juce::AudioProcessorValueTreeState& p)
        {
            FactoryPresets::apply(p, name);
            setParam(p, "globalMix", 100.0f);
        };
    };

    std::vector<Scenario> s;
    auto add = [&s](Scenario sc) { s.push_back(std::move(sc)); };

    // Reference: drive 70, stereo, 48 kHz, 64-sample buffer, 4x (the default).
    add({ "drive70-48k-b64-4x", 48000, 64, 2, 2, drive70, Event::None, true, true });
    add({ "bypass-48k-b64", 48000, 64, 2, 2,
          [](auto& p) { drive70(p); setParam(p, "distortionAmount", 0.0f); }, Event::None, true, true });

    // Buffer sizes and sample rates.
    for (int b : { 32, 128, 512, 1024 })
        add({ "drive70-48k-b" + juce::String(b) + "-4x", 48000, b, 2, 2, drive70 });
    add({ "drive70-44k-b128-4x", 44100, 128, 2, 2, drive70 });
    add({ "drive70-96k-b128-4x", 96000, 128, 2, 2, drive70, Event::None, true, false });
    add({ "drive70-192k-b256-4x", 192000, 256, 2, 2, drive70 });

    // Oversampling and channel count.
    add({ "drive70-48k-b64-os-off", 48000, 64, 2, 0, drive70, Event::None, false, true });
    add({ "drive70-48k-b64-2x", 48000, 64, 2, 1, drive70 });
    add({ "drive70-mono-48k-b64-4x", 48000, 64, 1, 2, drive70 });

    // One feature at a time on top of the reference.
    add({ "feat-subguard100", 48000, 64, 2, 2, with([](auto& p) { setParam(p, "subGuardFreq", 100.0f); }),
          Event::None, false, true });
    add({ "feat-comp", 48000, 64, 2, 2, with([](auto& p) { setParam(p, "compEnabled", 1.0f);
                                                            setParam(p, "compPeakReduction", 60.0f); }),
          Event::None, false, true });
    add({ "feat-eq", 48000, 64, 2, 2, with(eqCurve), Event::None, false, true });
    add({ "feat-extreme", 48000, 64, 2, 2, with([](auto& p) { setParam(p, "extremeEnabled", 1.0f); }) });
    add({ "feat-cleanboost", 48000, 64, 2, 2, with([](auto& p) { setParam(p, "cleanBoost", 1.0f); }) });
    add({ "feat-lfo", 48000, 64, 2, 2, with([](auto& p) { setParam(p, "lfoEnabled", 1.0f);
                                                           setParam(p, "lfoRate", 4.0f);
                                                           setParam(p, "lfoDepth", 60.0f); }) });
    add({ "feat-shape", 48000, 64, 2, 2, with([](auto& p) { setParam(p, "shape", 50.0f); }) });
    add({ "heavy-all-on", 48000, 64, 2, 2, with([](auto& p)
          {
              setParam(p, "subGuardFreq", 100.0f);
              setParam(p, "compEnabled", 1.0f);
              setParam(p, "compPeakReduction", 60.0f);
              setParam(p, "extremeEnabled", 1.0f);
              setParam(p, "cleanBoost", 1.0f);
              setParam(p, "lfoEnabled", 1.0f);
              setParam(p, "lfoRate", 4.0f);
              setParam(p, "lfoDepth", 60.0f);
              setParam(p, "shape", 50.0f);
              eqCurve(p);
          }), Event::None, true, true });

    // Factory presets.
    add({ "preset-bass-driver", 48000, 64, 2, 2, preset("Bass Driver"), Event::None, true, true });
    add({ "preset-drum-smash", 48000, 64, 2, 2, preset("Drum Smash") });

    // Events during playback: what a host does while the transport runs.
    add({ "event-automate-drive", 48000, 64, 2, 2, drive70, Event::Automate, true, false });
    add({ "event-eq-draw", 48000, 64, 2, 2, with(eqCurve), Event::EqDraw, true, false });
    add({ "event-subguard-toggle", 48000, 64, 2, 2, drive70, Event::SubGuardToggle });
    add({ "event-denormal-tail", 48000, 64, 2, 2, with([](auto& p) { setParam(p, "subGuardFreq", 100.0f); }),
          Event::Denormal });
    return s;
}

// Seeded input: a 55 Hz bass, a kick every half second, a little noise. Identical
// channels. The denormal case plays it for a second, then silence, so every
// recursive filter decays towards the denormal range.
juce::AudioBuffer<float> makeInput(int channels, int numSamples, double rate, bool silentTail)
{
    juce::AudioBuffer<float> b(channels, numSamples);
    juce::Random rng(1);
    const int kickEvery = (int) (rate * 0.5);
    const int loudFor = silentTail ? (int) rate : numSamples;
    for (int i = 0; i < numSamples; ++i)
    {
        float v = 0.0f;
        if (i < loudFor)
        {
            const double t = i / rate;
            const int k = i % kickEvery;
            const float kick = (float) (std::exp(-k / (rate * 0.06)) * std::sin(2.0 * juce::MathConstants<double>::pi
                                                                               * (50.0 + 120.0 * std::exp(-k / (rate * 0.01))) * (k / rate)));
            v = 0.35f * (float) std::sin(2.0 * juce::MathConstants<double>::pi * 55.0 * t)
              + 0.45f * kick + 0.03f * (rng.nextFloat() * 2.0f - 1.0f);
        }
        for (int c = 0; c < channels; ++c)
            b.setSample(c, i, v);
    }
    return b;
}

struct Runner
{
    PluginProcessor proc;
    juce::AudioBuffer<float> input, block;
    juce::MidiBuffer midi;
    const Scenario& sc;
    int position = 0;
    int blockIndex = 0;

    Runner(const Scenario& s, int totalSamples) : sc(s)
    {
        proc.seedNoiseForTesting(1);
        if (sc.channels == 1)
        {
            juce::AudioProcessor::BusesLayout mono;
            mono.inputBuses.add(juce::AudioChannelSet::mono());
            mono.outputBuses.add(juce::AudioChannelSet::mono());
            proc.setBusesLayout(mono);
        }
        proc.setRateAndBufferSizeDetails(sc.rate, sc.block);
        proc.requestOversamplingRebuild(sc.osStages);
        proc.prepareToPlay(sc.rate, sc.block);
        if (sc.setup)
            sc.setup(proc.parameters);
        // Prepare again with the settings in place, as a host restores a session before
        // playing (ramps start at their values); this also finishes the oversampling switch.
        proc.prepareToPlay(sc.rate, sc.block);

        input = makeInput(sc.channels, totalSamples, sc.rate, sc.event == Event::Denormal);
        block.setSize(sc.channels, sc.block);
    }

    // What happens between blocks: a host's automation, a drawn EQ, a switch.
    void applyEvent()
    {
        auto& p = proc.parameters;
        const double seconds = (double) position / sc.rate;
        switch (sc.event)
        {
            case Event::Automate:
                setParam(p, "distortionAmount", 50.0f + 40.0f * (float) std::sin(seconds * 2.0));
                setParam(p, "tone", 11000.0f + 8000.0f * (float) std::sin(seconds * 3.0));
                break;
            case Event::EqDraw:
                if (blockIndex % 4 == 0)   // a dot dragged: a new drawing every few blocks
                    setParam(p, PluginProcessor::eqBandParamId(12), -12.0f + 10.0f * (float) std::sin(seconds * 4.0));
                break;
            case Event::SubGuardToggle:
                setParam(p, "subGuardFreq", ((int) (seconds * 2.0) % 2 == 0) ? 100.0f : 0.0f);
                break;
            case Event::None:
            case Event::Denormal:
                break;
        }
    }

    void processOne()
    {
        if (position + sc.block > input.getNumSamples())
            position = 0;
        for (int c = 0; c < sc.channels; ++c)
            block.copyFrom(c, 0, input, c, position, sc.block);
        applyEvent();
        proc.processBlock(block, midi);
        position += sc.block;
        ++blockIndex;
    }
};
} // namespace

extern "C" void sledge_bench_measured_region(void* runner, int blocks);

// The measured region. Not inlined and C-named, so callgrind's --toggle-collect can count
// exactly this and nothing of startup, prepare or the input generator.
extern "C"
#if defined(_MSC_VER)
__declspec(noinline)
#else
__attribute__((noinline))
#endif
void sledge_bench_measured_region(void* runner, int blocks)
{
    auto* r = static_cast<Runner*>(runner);
    for (int i = 0; i < blocks; ++i)
        r->processOne();
}

namespace
{
juce::String compilerId()
{
   #if defined(_MSC_FULL_VER)
    return "MSVC " + juce::String(_MSC_FULL_VER);
   #elif defined(__clang__)
    return "clang " __clang_version__;
   #elif defined(__GNUC__)
    return "gcc " __VERSION__;
   #else
    return "unknown";
   #endif
}

juce::String buildType()
{
   #if defined(NDEBUG) || ! JUCE_DEBUG
    return "Release";
   #else
    return "Debug";
   #endif
}

juce::String archId()
{
   #if defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
   #elif defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
   #else
    return "other";
   #endif
}

struct BenchResult
{
    juce::String name;
    double rate; int block; int channels; int osStages;
    double minUs, p50Us, p99Us, maxUs, meanUs, deadlineUs, realtimePct;
};

double percentile(std::vector<double> v, double q)
{
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    const auto i = (size_t) std::min<double>((double) v.size() - 1, std::ceil(q * (double) v.size()) - 1);
    return v[i];
}

BenchResult timeScenario(const Scenario& sc, double seconds)
{
    const int totalBlocks = std::max(1, (int) (seconds * sc.rate / sc.block));
    const int warmBlocks = std::max(1, (int) (1.0 * sc.rate / sc.block));
    // The input covers the whole run, so the denormal case stays silent once it goes quiet.
    Runner r(sc, (totalBlocks + warmBlocks + 1) * sc.block);

    sledge_bench_measured_region(&r, warmBlocks);

    std::vector<double> us;
    us.reserve((size_t) totalBlocks);
    for (int i = 0; i < totalBlocks; ++i)
    {
        const auto t0 = std::chrono::steady_clock::now();
        sledge_bench_measured_region(&r, 1);
        const auto t1 = std::chrono::steady_clock::now();
        us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
    }

    BenchResult res {};
    res.name = sc.name; res.rate = sc.rate; res.block = sc.block;
    res.channels = sc.channels; res.osStages = sc.osStages;
    res.minUs = *std::min_element(us.begin(), us.end());
    res.p50Us = percentile(us, 0.50);
    res.p99Us = percentile(us, 0.99);
    res.maxUs = *std::max_element(us.begin(), us.end());
    res.meanUs = std::accumulate(us.begin(), us.end(), 0.0) / (double) us.size();
    res.deadlineUs = 1.0e6 * sc.block / sc.rate;
    res.realtimePct = 100.0 * res.meanUs / res.deadlineUs;
    return res;
}

juce::var toJson(const std::vector<BenchResult>& results)
{
    auto* root = new juce::DynamicObject();
    root->setProperty("tool", "DistortionBench");
    root->setProperty("version", GIT_VERSION_STRING);
    root->setProperty("os", juce::SystemStats::getOperatingSystemName());
    root->setProperty("cpu", juce::SystemStats::getCpuModel());
    root->setProperty("arch", archId());
    root->setProperty("compiler", compilerId());
    root->setProperty("build", buildType());
    juce::Array<juce::var> list;
    for (const auto& r : results)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("name", r.name);
        o->setProperty("rate", r.rate);
        o->setProperty("block", r.block);
        o->setProperty("channels", r.channels);
        o->setProperty("oversampling", r.osStages == 0 ? "off" : (r.osStages == 1 ? "2x" : "4x"));
        o->setProperty("min_us", r.minUs);
        o->setProperty("p50_us", r.p50Us);
        o->setProperty("p99_us", r.p99Us);
        o->setProperty("max_us", r.maxUs);
        o->setProperty("mean_us", r.meanUs);
        o->setProperty("deadline_us", r.deadlineUs);
        o->setProperty("realtime_pct", r.realtimePct);
        o->setProperty("p99_deadline_pct", 100.0 * r.p99Us / r.deadlineUs);
        o->setProperty("max_deadline_pct", 100.0 * r.maxUs / r.deadlineUs);
        list.add(juce::var(o));
    }
    root->setProperty("scenarios", list);
    return juce::var(root);
}

struct Args
{
    juce::StringPairArray values;
    juce::StringArray flags;
    bool has(const juce::String& k) const { return flags.contains(k) || values.containsKey(k); }
    juce::String str(const juce::String& k, const juce::String& d) const { return values.containsKey(k) ? values[k] : d; }
};

Args parse(int argc, char* argv[])
{
    Args a;
    for (int i = 1; i < argc; ++i)
    {
        juce::String t(argv[i]);
        if (! t.startsWith("--")) continue;
        t = t.substring(2);
        if (i + 1 < argc && ! juce::String(argv[i + 1]).startsWith("--"))
            a.values.set(t, argv[++i]);
        else
            a.flags.add(t);
    }
    return a;
}

bool selected(const Scenario& sc, const Args& args)
{
    if (args.has("scenario"))
    {
        for (const auto& part : juce::StringArray::fromTokens(args.str("scenario", ""), ",", ""))
            if (part.isNotEmpty() && sc.name.contains(part.trim()))
                return true;
        return false;
    }
    if (args.has("quick")) return sc.quick;
    if (args.has("gate")) return sc.gate;
    return true;
}
} // namespace

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto args = parse(argc, argv);
    const auto scenarios = allScenarios();

    if (args.has("help"))
    {
        std::cout << "DistortionBench: per-block CPU timing (build in Release)\n\n"
                     "  --quick | --gate | --scenario a,b   which scenarios (default: all)\n"
                     "  --seconds <n>                       audio per scenario after a 1 s warm-up (default 10)\n"
                     "  --json <file>                       write results as JSON\n"
                     "  --instructions                      no timing; one scenario (exact name) inside\n"
                     "                                      sledge_bench_measured_region, for callgrind\n"
                     "  --list | --info                     scenario names | build identity\n";
        return 0;
    }
    if (args.has("info"))
    {
        std::cout << "compiler=" << compilerId() << "\nbuild=" << buildType() << "\narch=" << archId()
                  << "\nos=" << juce::SystemStats::getOperatingSystemName()
                  << "\ncpu=" << juce::SystemStats::getCpuModel() << "\n";
        return 0;
    }
    if (args.has("list"))
    {
        for (const auto& sc : scenarios)
            std::cout << sc.name << (sc.quick ? "  [quick]" : "") << (sc.gate ? "  [gate]" : "") << "\n";
        return 0;
    }

    const double seconds = args.str("seconds", "10").getDoubleValue();

    if (args.has("instructions"))
    {
        const auto name = args.str("scenario", "");
        for (const auto& sc : scenarios)
        {
            if (sc.name != name) continue;
            const int blocks = std::max(1, (int) (seconds * sc.rate / sc.block));
            const int warm = std::max(1, (int) (0.25 * sc.rate / sc.block));
            Runner r(sc, (blocks + warm + 1) * sc.block);
            for (int i = 0; i < warm; ++i)   // outside the region: not counted
                r.processOne();
            sledge_bench_measured_region(&r, blocks);
            std::cout << "ran " << blocks << " blocks of " << sc.name << "\n";
            return 0;
        }
        std::cerr << "--instructions needs --scenario <exact name>; see --list\n";
        return 1;
    }

    if (buildType() != "Release")
        std::cerr << "WARNING: Debug build; timings are not meaningful.\n";

    std::vector<BenchResult> results;
    std::printf("%-26s %7s %5s %3s %4s  %8s %8s %8s  %8s  %7s %7s\n", "scenario", "rate", "block", "ch", "os",
                "p50 us", "p99 us", "max us", "deadline", "core %", "p99/dl");
    for (const auto& sc : scenarios)
    {
        if (! selected(sc, args)) continue;
        const auto r = timeScenario(sc, seconds);
        results.push_back(r);
        std::printf("%-26s %7.0f %5d %3d %4s  %8.1f %8.1f %8.1f  %8.1f  %6.2f%% %6.1f%%\n", r.name.toRawUTF8(), r.rate,
                    r.block, r.channels, r.osStages == 0 ? "off" : (r.osStages == 1 ? "2x" : "4x"), r.p50Us, r.p99Us,
                    r.maxUs, r.deadlineUs, r.realtimePct, 100.0 * r.p99Us / r.deadlineUs);
        std::fflush(stdout);
    }

    if (args.has("json"))
    {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(args.str("json", "bench.json"));
        if (! file.replaceWithText(juce::JSON::toString(toJson(results))))
        {
            std::cerr << "could not write " << file.getFullPathName() << "\n";
            return 1;
        }
    }
    return 0;
}
