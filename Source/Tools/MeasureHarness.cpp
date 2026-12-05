/*
  ==============================================================================

    DistortionMeasure — objective measurements of the real PluginProcessor.

    Drives the plugin offline with coherent test tones and reports, per setting,
    what Measure.h splits the output into (see there). Three tests:

      --test aliasing   clip type x oversampling (Off / 2x / 4x) x tone frequency
                        at a fixed drive: how much of the output is harmonics folded
                        back below Nyquist (worst single alias, and all of them).
      --test drive      clip type x input level x Distortion Amount from 0 to 100,
                        finer around the 0.5% true-bypass threshold: the drive's
                        response (output level, peak, THD) and the biggest jumps
                        between neighbouring knob positions.
      --test lowend     clip type x Sub Guard (off and crossovers) x low tone x drive:
                        how much the drive distorts a sub, and whether its
                        fundamental keeps its level.

    Every point renders on a fresh processor (seeded noise, so runs repeat), warms
    up, then analyses one 65536-sample capture of the left channel. Everything not
    named on the command line stays at the plugin's defaults, except both mixes,
    which are pinned at 100%. Results go to CSV; a summary goes to stdout.

    Examples:
      DistortionMeasure --test aliasing --out measure
      DistortionMeasure --test drive --clip 1 --autogain off --out measure

  ==============================================================================
*/

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "Measure.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace
{
constexpr int kBlockSize = 512;
constexpr int kFftSize = 65536;

const char* const kClipNames[] = { "Brutal Fuzz", "Tube", "Bit Crusher", "Tape",
                                   "Transformer", "Diode", "Decimator" };
const char* const kStageNames[] = { "Off", "2x", "4x" };

struct Args
{
    std::map<juce::String, juce::String> values;
    bool has(const juce::String& k) const { return values.count(k) > 0; }
    juce::String str(const juce::String& k, const juce::String& d) const
    {
        auto it = values.find(k);
        return it == values.end() ? d : it->second;
    }
    double num(const juce::String& k, double d) const
    {
        auto it = values.find(k);
        return it == values.end() ? d : it->second.getDoubleValue();
    }
};

Args parseArgs(int argc, char* argv[])
{
    Args a;
    for (int i = 1; i < argc; ++i)
    {
        juce::String t(argv[i]);
        if (! t.startsWith("--"))
            continue;
        const auto key = t.substring(2);
        if (i + 1 < argc && ! juce::String(argv[i + 1]).startsWith("--"))
            a.values[key] = argv[++i];
        else
            a.values[key] = "true";
    }
    return a;
}

std::vector<double> parseList(const juce::String& s)
{
    std::vector<double> v;
    juce::StringArray parts;
    parts.addTokens(s, ",", "");
    for (auto& p : parts)
        if (p.trim().isNotEmpty())
            v.push_back(p.trim().getDoubleValue());
    return v;
}

std::vector<int> clipList(const Args& a)
{
    if (! a.has("clip") || a.str("clip", "") == "all")
        return { 0, 1, 2, 3, 4, 5, 6 };
    std::vector<int> v;
    for (double c : parseList(a.str("clip", "")))
        v.push_back(juce::jlimit(0, 6, static_cast<int>(c)));
    return v;
}

using ParamList = std::vector<std::pair<juce::String, float>>;

void setParam(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter(id))
        p->setValueNotifyingHost(p->convertTo0to1(value));
}

struct Point
{
    ParamList params;
    int stages = 2;          // 0 = Off, 1 = 2x, 2 = 4x
    double sampleRate = 44100.0;
    double freq = 1000.0;    // requested; the coherent bin decides the exact value
    double levelDbfs = -6.0; // input sine peak
    double warmupSeconds = 1.0;
};

struct Result
{
    measure::ToneAnalysis tone;
    double actualFreq = 0.0;
};

// Render one point on a fresh processor and analyse the left channel.
Result run(const Point& pt)
{
    PluginProcessor proc;
    proc.seedNoiseForTesting(1);
    proc.setRateAndBufferSizeDetails(pt.sampleRate, kBlockSize);
    proc.prepareToPlay(pt.sampleRate, kBlockSize);

    setParam(proc.parameters, "globalMix", 100.0f);
    setParam(proc.parameters, "distMix", 100.0f);
    for (auto& [id, v] : pt.params)
        setParam(proc.parameters, id, v);

    // A pending oversampling change is finished by prepareToPlay without a duck, and a
    // second prepare starts every ramp at its target, as a host restoring a session does.
    proc.requestOversamplingRebuild(pt.stages);
    proc.prepareToPlay(pt.sampleRate, kBlockSize);

    const int bin = measure::coherentBin(pt.freq, pt.sampleRate, kFftSize);
    const double f = measure::binFrequency(bin, pt.sampleRate, kFftSize);
    const double amp = std::pow(10.0, pt.levelDbfs / 20.0);
    const int warm = static_cast<int>(pt.warmupSeconds * pt.sampleRate);
    const int total = warm + kFftSize;

    std::vector<float> capture(static_cast<size_t>(kFftSize));
    juce::AudioBuffer<float> block(2, kBlockSize);
    juce::MidiBuffer midi;

    for (int start = 0; start < total; start += kBlockSize)
    {
        const int len = std::min(kBlockSize, total - start);
        juce::AudioBuffer<float> view(block.getArrayOfWritePointers(), 2, 0, len);
        for (int n = 0; n < len; ++n)
        {
            // Exact phase from the absolute index: the tone repeats every kFftSize samples.
            const long long idx = start + n;
            const double ph = juce::MathConstants<double>::twoPi
                            * static_cast<double>((bin * idx) % kFftSize) / kFftSize;
            const float s = static_cast<float>(amp * std::sin(ph));
            view.setSample(0, n, s);
            view.setSample(1, n, s);
        }
        midi.clear();
        proc.processBlock(view, midi);
        for (int n = 0; n < len; ++n)
        {
            const int c = start + n - warm;
            if (c >= 0 && c < kFftSize)
                capture[static_cast<size_t>(c)] = view.getSample(0, n);
        }
    }

    Result r;
    r.actualFreq = f;
    r.tone = measure::analyseTone(capture.data(), kFftSize, bin, pt.sampleRate);
    return r;
}

// Settings every test shares, from the command line.
ParamList commonParams(const Args& a)
{
    ParamList p;
    if (a.has("autogain"))
        p.push_back({ "autoGainEnabled", a.str("autogain", "on") == "off" ? 0.0f : 1.0f });
    if (a.has("extreme"))
        p.push_back({ "extremeEnabled", a.str("extreme", "off") == "on" ? 1.0f : 0.0f });
    if (a.has("cleanboost"))
        p.push_back({ "cleanBoost", a.str("cleanboost", "off") == "on" ? 1.0f : 0.0f });
    if (a.has("shape"))
        p.push_back({ "shape", static_cast<float>(a.num("shape", 0.0)) });
    if (a.has("subguard"))
        p.push_back({ "subGuardFreq", static_cast<float>(a.num("subguard", 0.0)) });
    // Applied after run() pins both mixes at 100%.
    if (a.has("distmix"))
        p.push_back({ "distMix", static_cast<float>(a.num("distmix", 100.0)) });
    if (a.has("mix"))
        p.push_back({ "globalMix", static_cast<float>(a.num("mix", 100.0)) });
    return p;
}

std::string fmt(double v, int prec = 2)
{
    std::ostringstream s;
    s << std::fixed << std::setprecision(prec) << v;
    return s.str();
}

bool writeCsv(const juce::File& file, const juce::StringArray& lines)
{
    file.getParentDirectory().createDirectory();
    return file.replaceWithText(lines.joinIntoString("\n") + "\n");
}

//==============================================================================
int testAliasing(const Args& a, const juce::File& outDir)
{
    const double sr = a.num("rate", 44100.0);
    const double drive = a.num("drive", 80.0);
    const double level = a.num("level", -6.0);
    auto freqs = parseList(a.str("freqs", "1000,2500,5000,7500,10000,15000"));
    std::vector<int> stages;
    for (double s : parseList(a.str("os", "0,1,2")))
        stages.push_back(juce::jlimit(0, 2, static_cast<int>(s)));
    const auto clips = clipList(a);
    const auto common = commonParams(a);

    juce::StringArray csv;
    csv.add("clip,oversampling,freq_hz,sample_rate,drive,level_dbfs,out_rms_dbfs,thd_db,"
            "alias_dbc,worst_alias_dbc,worst_alias_hz,audible_alias_dbc,worst_audible_alias_dbc,"
            "worst_audible_alias_hz,noise_dbc,inharmonic_dbc");

    // Highest over the tones, per clip and oversampling: all aliases / audible ones.
    std::map<int, std::map<int, double>> worst, audible;
    for (int clip : clips)
        for (int st : stages)
            for (double f : freqs)
            {
                Point pt;
                pt.params = common;
                pt.params.push_back({ "clipType", static_cast<float>(clip) });
                pt.params.push_back({ "distortionAmount", static_cast<float>(drive) });
                pt.stages = st;
                pt.sampleRate = sr;
                pt.freq = f;
                pt.levelDbfs = level;
                const auto r = run(pt);
                const auto& t = r.tone;
                csv.add(juce::String(kClipNames[clip]) + "," + kStageNames[st] + ","
                        + fmt(r.actualFreq, 1) + "," + fmt(sr, 0) + "," + fmt(drive, 1) + ","
                        + fmt(level, 1) + "," + fmt(t.rmsDbfs) + "," + fmt(t.thdDb) + ","
                        + fmt(t.aliasDbc) + "," + fmt(t.worstAliasDbc) + "," + fmt(t.worstAliasHz, 1)
                        + "," + fmt(t.audibleAliasDbc) + "," + fmt(t.worstAudibleAliasDbc) + ","
                        + fmt(t.worstAudibleAliasHz, 1) + "," + fmt(t.noiseDbc) + "," + fmt(t.inharmonicDbc));
                const bool firstTone = worst[clip].count(st) == 0;
                worst[clip][st] = firstTone ? t.aliasDbc : std::max(worst[clip][st], t.aliasDbc);
                audible[clip][st] = firstTone ? t.audibleAliasDbc
                                              : std::max(audible[clip][st], t.audibleAliasDbc);
                std::cerr << "." << std::flush;
            }
    std::cerr << "\n";

    const auto file = outDir.getChildFile("aliasing.csv");
    if (! writeCsv(file, csv))
        return 1;

    std::cout << "Aliasing at drive " << drive << ", input " << level << " dBFS, "
              << sr << " Hz, tones " << a.str("freqs", "1000..15000") << "\n"
              << "Aliases, all / landing below 15 kHz (dBc re the fundamental, the worst tone;\n"
              << "lower is cleaner)\n\n";
    std::cout << std::left << std::setw(14) << "Clip";
    for (int st : stages)
        std::cout << std::setw(20) << kStageNames[st];
    std::cout << "\n";
    for (int clip : clips)
    {
        std::cout << std::setw(14) << kClipNames[clip];
        for (int st : stages)
            std::cout << std::setw(20) << (fmt(worst[clip][st], 1) + " / " + fmt(audible[clip][st], 1));
        std::cout << "\n";
    }
    std::cout << "\nCSV: " << file.getFullPathName() << "\n";
    return 0;
}

//==============================================================================
std::vector<double> defaultDrives()
{
    return { 0.0, 0.25, 0.4, 0.5, 0.6, 0.75, 1.0, 1.5, 2.0, 3.0, 5.0, 7.5, 10.0,
             15.0, 20.0, 30.0, 40.0, 50.0, 60.0, 70.0, 80.0, 90.0, 100.0 };
}

int testDrive(const Args& a, const juce::File& outDir)
{
    const double sr = a.num("rate", 44100.0);
    const double freq = a.num("freq", 1000.0);
    const auto levels = parseList(a.str("levels", "-24,-12,-6"));
    const auto drives = a.has("drives") ? parseList(a.str("drives", "")) : defaultDrives();
    const int st = juce::jlimit(0, 2, static_cast<int>(a.num("os", 2)));
    const auto clips = clipList(a);
    const auto common = commonParams(a);

    juce::StringArray csv;
    csv.add("clip,level_dbfs,drive,freq_hz,out_rms_dbfs,out_peak_dbfs,gain_db,thd_pct,thd_db,"
            "inharmonic_dbc,step_rms_db,step_peak_db");

    struct Jump { double size = 0.0; double from = 0.0, to = 0.0; bool peak = false; };
    std::map<int, std::map<double, Jump>> biggest;
    std::map<int, std::map<double, std::pair<double, double>>> span;   // min/max rms

    for (int clip : clips)
        for (double level : levels)
        {
            double prevRms = 0.0, prevPeak = 0.0, prevDrive = 0.0;
            bool first = true;
            for (double d : drives)
            {
                Point pt;
                pt.params = common;
                pt.params.push_back({ "clipType", static_cast<float>(clip) });
                pt.params.push_back({ "distortionAmount", static_cast<float>(d) });
                pt.stages = st;
                pt.sampleRate = sr;
                pt.freq = freq;
                pt.levelDbfs = level;
                const auto r = run(pt);
                const auto& t = r.tone;
                const double stepRms = first ? 0.0 : t.rmsDbfs - prevRms;
                const double stepPeak = first ? 0.0 : t.peakDbfs - prevPeak;
                csv.add(juce::String(kClipNames[clip]) + "," + fmt(level, 1) + "," + fmt(d, 2) + ","
                        + fmt(r.actualFreq, 1) + "," + fmt(t.rmsDbfs) + "," + fmt(t.peakDbfs) + ","
                        + fmt(t.rmsDbfs - level) + "," + fmt(t.thdPercent) + "," + fmt(t.thdDb) + ","
                        + fmt(t.inharmonicDbc) + "," + fmt(stepRms) + "," + fmt(stepPeak));
                if (! first)
                {
                    // Raw step between neighbouring knob positions; the default list samples
                    // the 0.5% threshold finely, so a jump there is not a wide step's.
                    auto& j = biggest[clip][level];
                    for (bool isPeak : { false, true })
                    {
                        const double step = std::abs(isPeak ? stepPeak : stepRms);
                        if (step > j.size)
                            j = { step, prevDrive, d, isPeak };
                    }
                }
                auto& sp = span[clip][level];
                if (first) sp = { t.rmsDbfs, t.rmsDbfs };
                sp.first = std::min(sp.first, t.rmsDbfs);
                sp.second = std::max(sp.second, t.rmsDbfs);
                prevRms = t.rmsDbfs; prevPeak = t.peakDbfs; prevDrive = d; first = false;
                std::cerr << "." << std::flush;
            }
        }
    std::cerr << "\n";

    const auto file = outDir.getChildFile("drive_curve.csv");
    if (! writeCsv(file, csv))
        return 1;

    std::cout << "Drive curve, " << fmt(freq, 0) << " Hz sine, oversampling " << kStageNames[st]
              << ", " << sr << " Hz\n"
              << "Per clip and input level: output RMS range over the knob, and the biggest\n"
              << "change between neighbouring knob positions (RMS or peak, dB)\n\n";
    std::cout << std::left << std::setw(14) << "Clip" << std::setw(8) << "Input"
              << std::setw(22) << "Out RMS min..max" << "Biggest jump\n";
    for (int clip : clips)
        for (double level : levels)
        {
            const auto& j = biggest[clip][level];
            const auto& sp = span[clip][level];
            std::cout << std::setw(14) << kClipNames[clip] << std::setw(8) << fmt(level, 0)
                      << std::setw(22) << (fmt(sp.first, 1) + " .. " + fmt(sp.second, 1))
                      << fmt(j.size, 1) << " dB " << (j.peak ? "peak" : "RMS") << " at "
                      << fmt(j.from, 2) << " -> " << fmt(j.to, 2) << "%\n";
        }
    std::cout << "\nCSV: " << file.getFullPathName() << "\n";
    return 0;
}

//==============================================================================
// Low tones through each clip type with Sub Guard off and at several crossovers:
// how much the drive distorts a sub, and whether the fundamental keeps its level.
int testLowEnd(const Args& a, const juce::File& outDir)
{
    const double sr = a.num("rate", 44100.0);
    const auto freqs = parseList(a.str("freqs", "40,50,60,80,100,125,160,200,250"));
    const auto guards = parseList(a.str("subguards", "0,60,100,150"));
    const auto drives = parseList(a.str("drives", "20,50,80"));
    const auto levels = parseList(a.str("levels", "-12"));
    const int st = juce::jlimit(0, 2, static_cast<int>(a.num("os", 2)));
    const auto clips = clipList(a);
    auto common = commonParams(a);
    // --subguard would fight the sweep: drop it.
    common.erase(std::remove_if(common.begin(), common.end(),
                                [](const auto& p) { return p.first == "subGuardFreq"; }),
                 common.end());

    juce::StringArray csv;
    csv.add("clip,subguard_hz,level_dbfs,drive,freq_hz,fund_gain_db,rms_gain_db,out_peak_dbfs,"
            "thd_pct,thd_db,inharmonic_dbc");

    // THD % per clip, level, drive, Sub Guard and tone, for the summary.
    std::map<int, std::map<double, std::map<double, std::map<double, std::vector<double>>>>> thd;
    for (int clip : clips)
        for (double sg : guards)
            for (double level : levels)
                for (double d : drives)
                    for (double f : freqs)
                    {
                        Point pt;
                        pt.params = common;
                        pt.params.push_back({ "subGuardFreq", static_cast<float>(sg) });
                        pt.params.push_back({ "clipType", static_cast<float>(clip) });
                        pt.params.push_back({ "distortionAmount", static_cast<float>(d) });
                        pt.stages = st;
                        pt.sampleRate = sr;
                        pt.freq = f;
                        pt.levelDbfs = level;
                        const auto r = run(pt);
                        const auto& t = r.tone;
                        csv.add(juce::String(kClipNames[clip]) + "," + fmt(sg, 0) + "," + fmt(level, 1)
                                + "," + fmt(d, 1) + "," + fmt(r.actualFreq, 2) + ","
                                + fmt(t.fundamentalDb - level) + "," + fmt(t.rmsDbfs - level) + ","
                                + fmt(t.peakDbfs) + "," + fmt(t.thdPercent) + "," + fmt(t.thdDb) + ","
                                + fmt(t.inharmonicDbc));
                        thd[clip][level][d][sg].push_back(t.thdPercent);
                        std::cerr << "." << std::flush;
                    }
    std::cerr << "\n";

    const auto file = outDir.getChildFile("lowend.csv");
    if (! writeCsv(file, csv))
        return 1;

    std::cout << "Low end: THD (%) by tone, oversampling " << kStageNames[st] << ", " << sr
              << " Hz. Sub Guard 0 = off.\n";
    for (double level : levels)
        for (double d : drives)
        {
            std::cout << "\nInput " << fmt(level, 0) << " dBFS, drive " << fmt(d, 0) << "\n"
                      << std::left << std::setw(14) << "Clip" << std::setw(6) << "SG";
            for (double f : freqs)
                std::cout << std::setw(7) << fmt(f, 0);
            std::cout << "\n";
            for (int clip : clips)
                for (double sg : guards)
                {
                    std::cout << std::setw(14) << kClipNames[clip] << std::setw(6) << fmt(sg, 0);
                    for (double v : thd[clip][level][d][sg])
                        std::cout << std::setw(7) << fmt(v, 1);
                    std::cout << "\n";
                }
        }
    std::cout << "\nCSV: " << file.getFullPathName() << "\n";
    return 0;
}
} // namespace

//==============================================================================
int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const Args args = parseArgs(argc, argv);

    if (args.has("help") || ! args.has("test"))
    {
        std::cout <<
            "Objective measurements of Sledge Distortion (Monolit Beatz)\n\n"
            "  --test aliasing|drive|lowend which measurement\n"
            "  --out <dir>                  where the CSV goes (default: measure)\n"
            "  --clip all|0,1,..            clip types (0 Brutal Fuzz .. 6 Decimator; default all)\n"
            "  --rate <Hz>                  sample rate (default 44100)\n"
            "  --autogain on|off  --extreme on|off  --cleanboost on|off\n"
            "  --shape <-100..100>  --subguard <Hz>  --distmix <0-100>  --mix <0-100> (both 100)\n\n"
            "  aliasing: --drive <0-100> (80)  --level <dBFS> (-6)\n"
            "            --freqs 1000,2500,..  --os 0,1,2 (Off,2x,4x; default all)\n"
            "  drive:    --levels -24,-12,-6  --drives 0,0.5,..  --freq <Hz> (1000)\n"
            "            --os 0|1|2 (default 2 = 4x, the plugin default)\n"
            "  lowend:   --freqs 40,50,..,250  --subguards 0,60,100,150 (0 = off)\n"
            "            --drives 20,50,80  --levels -12  --os 0|1|2 (default 4x)\n";
        return args.has("help") ? 0 : 1;
    }

    const auto outDir = juce::File::getCurrentWorkingDirectory().getChildFile(args.str("out", "measure"));
    const auto test = args.str("test", "");
    if (test == "aliasing") return testAliasing(args, outDir);
    if (test == "drive")    return testDrive(args, outDir);
    if (test == "lowend")   return testLowEnd(args, outDir);
    std::cerr << "Unknown --test " << test << "\n";
    return 1;
}
