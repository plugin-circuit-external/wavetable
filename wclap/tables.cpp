#include "tables.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace own_tables
{
namespace
{
constexpr int numHarmonics = frameSize / 2 - 1;
constexpr double pi = juce::MathConstants<double>::pi;

/** One wave, given either by its harmonics (sine and cosine parts, from 1) or by its samples. */
struct Wave
{
    std::array<double, numHarmonics + 1> sine {}, cosine {};
    std::array<double, frameSize> samples {};
    bool fromSamples = false;
};

/** t goes from 0 to 1 over the table. */
using Maker = std::function<void (Wave&, double t)>;

double mix (double a, double b, double t) { return a + (b - a) * t; }
double wrap (double x) { return x - std::floor (x); }
double sin1 (double phase) { return std::sin (2.0 * pi * phase); }

/** A level around a centre in octaves, 1 at the centre. */
double bump (double octaves, double width) { return std::exp (-0.5 * (octaves / width) * (octaves / width)); }

Maker samples (std::function<double (double phase, double t)> f)
{
    return [f] (Wave& w, double t)
    {
        w.fromSamples = true;
        for (int i = 0; i < frameSize; ++i)
            w.samples[(size_t) i] = f (double (i) / frameSize, t);
    };
}

Maker harmonics (std::function<double (int h, double t)> level)
{
    return [level] (Wave& w, double t)
    {
        for (int h = 1; h <= numHarmonics; ++h)
            w.sine[(size_t) h] = level (h, t);
    };
}

/** Levels at the given places of the table, with straight lines between them. */
template <size_t N>
double between (const std::array<double, N>& values, double t)
{
    const auto pos = t * double (N - 1);
    const auto i = std::min ((size_t) pos, N - 2);
    return mix (values[i], values[i + 1], pos - double (i));
}

double odd (int h) { return h % 2 != 0 ? 1.0 : 0.0; }

/** The strengths of a voice's formants at a base note of 110 Hz. The frequencies are the usual rounded averages of vowels. */
double vowel (int h, double t)
{
    static constexpr std::array<double, 5> f1 { 730, 530, 270, 570, 300 }, f2 { 1090, 1840, 2290, 840, 870 }, f3 { 2440, 2480, 3010, 2410, 2240 };
    const auto hz = 110.0 * h;
    const auto peak = [&] (double centre, double width) { return 1.0 / (1.0 + std::pow ((hz - centre) / width, 2.0)); };
    return (peak (between (f1, t), 70.0) + 0.5 * peak (between (f2, t), 100.0) + 0.25 * peak (between (f3, t), 140.0) + 0.004) / std::sqrt (double (h));
}

/** A number from 0 to 1 that is always the same for the same place. */
double noiseAt (juce::uint32 a, juce::uint32 b)
{
    auto x = a * 374761393u + b * 668265263u + 1274126177u;
    x = (x ^ (x >> 13)) * 1274126177u;
    return double ((x ^ (x >> 16)) & 0xffffffu) / double (0x1000000);
}

struct Table
{
    Info info;
    Maker make;
};

const std::vector<Table>& getTables()
{
    static const std::vector<Table> tables {
        { { "Basic", "Octave Saw" }, harmonics ([] (int h, double t) { return (1.0 - t) / h + (h % 2 == 0 ? t * 2.0 / h : 0.0); }) },
        { { "Basic", "Pulse Width" }, [] (Wave& w, double t)
            {
                const auto width = mix (0.5, 0.03, t);
                for (int h = 1; h <= numHarmonics; ++h)
                {
                    w.sine[(size_t) h] = (1.0 - std::cos (2.0 * pi * h * width)) / h;
                    w.cosine[(size_t) h] = std::sin (2.0 * pi * h * width) / h;
                }
            } },
        { { "Basic", "Saw to Square" }, harmonics ([] (int h, double t) { return mix (1.0, 2.0 * odd (h), t) / h; }) },
        { { "Basic", "Sine to Saw" }, harmonics ([] (int h, double t) { return std::pow (h, -1.0) * std::exp (-(h - 1) * 6.0 * std::pow (1.0 - t, 3.0)); }) },
        { { "Basic", "Triangle to Square" }, harmonics ([] (int h, double t) { return odd (h) * mix (((h / 2) % 2 != 0 ? -1.0 : 1.0) / (double (h) * h), 1.0 / h, t); }) },

        { { "Digital", "Bent Phase" }, samples ([] (double p, double t)
            {
                const auto knee = mix (0.5, 0.02, t);
                return -std::cos (2.0 * pi * (p < knee ? 0.5 * p / knee : 0.5 + 0.5 * (p - knee) / (1.0 - knee)));
            }) },
        { { "Digital", "Coarse Steps" }, samples ([] (double p, double t)
            {
                const auto steps = std::pow (2.0, mix (5.0, 0.6, t));
                return std::round (sin1 (p) * steps) / steps;
            }) },
        { { "Digital", "Folded Sine" }, samples ([] (double p, double t) { return std::sin (0.5 * pi * mix (1.0, 9.0, t) * sin1 (p)); }) },
        { { "Digital", "Pushed Saw" }, samples ([] (double p, double t) { return std::tanh ((2.0 * wrap (p + 0.5) - 1.0 + 0.6 * sin1 (3.0 * p) * t) * mix (1.0, 6.0, t)); }) },
        { { "Digital", "Synced Saw" }, samples ([] (double p, double t) { return (2.0 * wrap (p * mix (1.0, 8.0, t)) - 1.0) * (1.0 - std::pow (p, 6.0)); }) },
        { { "Digital", "Synced Sine" }, samples ([] (double p, double t) { return sin1 (p * mix (1.0, 10.0, t)) * (1.0 - p); }) },

        { { "FM", "Bell" }, samples ([] (double p, double t) { return sin1 (p + mix (0.0, 0.9, t) * sin1 (7.0 * p) / 2.0); }) },
        { { "FM", "Feedback" }, [] (Wave& w, double t)
            {
                w.fromSamples = true;
                double y = 0.0;
                for (int i = -frameSize; i < frameSize; ++i) // a round before, so that the ends meet
                {
                    y = 0.5 * (y + sin1 (double (i) / frameSize + mix (0.0, 0.22, t) * y));
                    if (i >= 0)
                        w.samples[(size_t) i] = y;
                }
            } },
        { { "FM", "One to One" }, samples ([] (double p, double t) { return sin1 (p + mix (0.0, 1.0, t) * sin1 (p)); }) },
        { { "FM", "One to Three" }, samples ([] (double p, double t) { return sin1 (p + mix (0.0, 0.8, t) * sin1 (3.0 * p)); }) },
        { { "FM", "One to Two" }, samples ([] (double p, double t) { return sin1 (p + mix (0.0, 0.9, t) * sin1 (2.0 * p)); }) },

        { { "Harmonics", "Climbing" }, harmonics ([] (int h, double t) { return bump (std::log2 (double (h)) - mix (0.0, 6.0, t), 0.35) + (h == 1 ? 0.3 : 0.0); }) },
        { { "Harmonics", "Comb" }, harmonics ([] (int h, double t) { return std::abs (std::cos (pi * h * mix (0.02, 0.48, t))) / h; }) },
        { { "Harmonics", "Drawbars" }, harmonics ([] (int h, double t)
            {
                static constexpr std::array<int, 8> bars { 1, 2, 3, 4, 6, 8, 10, 12 };
                for (size_t i = 0; i < bars.size(); ++i)
                    if (bars[i] == h)
                        return std::clamp (t * 9.0 - double (i) + 1.0, 0.0, 1.0) * (i == 0 ? 1.0 : 0.75);
                return 0.0;
            }) },
        { { "Harmonics", "Even and Odd" }, harmonics ([] (int h, double t) { return h == 1 ? 1.0 : mix (odd (h), 1.0 - odd (h), t) / std::pow (h, 0.8); }) },
        { { "Harmonics", "Octaves" }, harmonics ([] (int h, double t)
            {
                if ((h & (h - 1)) != 0)
                    return 0.0;
                const auto octave = std::log2 (double (h));
                return std::pow (mix (0.05, 0.95, t), octave);
            }) },
        { { "Harmonics", "Thinned Saw" }, harmonics ([] (int h, double t) { return h == 1 ? 1.0 : std::pow (0.5 + 0.5 * std::cos (2.0 * pi * h * h * t / 48.0), 2.0) / h; }) },

        { { "Resonance", "Peak" }, harmonics ([] (int h, double t)
            {
                const auto cutoff = mix (0.5, 8.0, t), octave = std::log2 (double (h));
                return (1.0 / (1.0 + std::pow (2.0, 4.0 * (octave - cutoff))) + 5.0 * bump (octave - cutoff, 0.18)) / h;
            }) },
        { { "Resonance", "Two Peaks" }, harmonics ([] (int h, double t)
            {
                const auto octave = std::log2 (double (h));
                return (0.15 + 4.0 * bump (octave - mix (1.0, 6.0, t), 0.2) + 4.0 * bump (octave - mix (6.0, 2.0, t), 0.2)) / h;
            }) },

        { { "Textures", "Glass" }, [] (Wave& w, double t)
            {
                for (int h = 1; h <= 96; ++h)
                {
                    const auto level = std::pow (noiseAt ((juce::uint32) h, 1), 6.0) * (0.5 + 0.5 * std::cos (2.0 * pi * (t * (1 + h % 4) + noiseAt ((juce::uint32) h, 2))));
                    w.sine[(size_t) h] = level * 2.0 / std::sqrt (double (h)) + (h == 1 ? 0.5 : 0.0);
                }
            } },
        { { "Textures", "Shifting" }, [] (Wave& w, double t)
            {
                // Eight random spectra, one fading into the next
                const auto pos = t * 7.0;
                const auto from = (juce::uint32) std::min (6.0, std::floor (pos));
                for (int h = 1; h <= 200; ++h)
                {
                    const auto level = mix (noiseAt ((juce::uint32) h, 10 + from), noiseAt ((juce::uint32) h, 11 + from), pos - from);
                    const auto turn = noiseAt ((juce::uint32) h, 40);
                    w.sine[(size_t) h] = level * level * std::cos (2.0 * pi * turn) / std::pow (h, 0.8);
                    w.cosine[(size_t) h] = level * level * std::sin (2.0 * pi * turn) / std::pow (h, 0.8);
                }
            } },

        { { "Voice", "Deep Vowels" }, harmonics ([] (int h, double t) { return vowel (h, t) * (h % 2 != 0 ? 1.0 : 0.35); }) },
        { { "Voice", "Vowels" }, harmonics (vowel) },
    };
    return tables;
}
} // namespace

const std::vector<Info>& getList()
{
    static const auto list = []
    {
        std::vector<Info> infos;
        for (const auto& table : getTables())
            infos.push_back (table.info);
        return infos;
    }();
    return list;
}

bool render (const juce::String& name, juce::AudioBuffer<float>& dest)
{
    const auto& tables = getTables();
    const auto found = std::find_if (tables.begin(), tables.end(), [&] (const auto& table) { return name == table.info.name; });
    if (found == tables.end())
        return false;

    dest.setSize (1, frameSize * numFrames);
    juce::dsp::FFT fft (11);
    std::vector<juce::dsp::Complex<float>> spectrum ((size_t) frameSize), wave ((size_t) frameSize);

    for (int frame = 0; frame < numFrames; ++frame)
    {
        auto source = std::make_unique<Wave>();
        found->make (*source, double (frame) / (numFrames - 1));

        if (! source->fromSamples)
        {
            std::fill (spectrum.begin(), spectrum.end(), juce::dsp::Complex<float>());
            for (int h = 1; h <= numHarmonics; ++h)
            {
                const juce::dsp::Complex<float> bin ((float) source->cosine[(size_t) h], (float) -source->sine[(size_t) h]);
                spectrum[(size_t) h] = bin;
                spectrum[(size_t) (frameSize - h)] = std::conj (bin);
            }
            fft.perform (spectrum.data(), wave.data(), true);
            for (int i = 0; i < frameSize; ++i)
                source->samples[(size_t) i] = wave[(size_t) i].real();
        }

        // All are equally loud, as far as their peaks allow, and have no constant part
        double mean = 0.0, power = 0.0, peak = 0.0;
        for (const auto s : source->samples)
            mean += s / frameSize;
        for (auto& s : source->samples)
        {
            s -= mean;
            power += s * s / frameSize;
            peak = std::max (peak, std::abs (s));
        }
        const auto gain = std::min (0.4 / std::sqrt (power + 1.0e-12), 0.98 / (peak + 1.0e-9));

        auto* out = dest.getWritePointer (0, frame * frameSize);
        for (int i = 0; i < frameSize; ++i)
            out[i] = (float) (std::round (source->samples[(size_t) i] * gain * 8388608.0) / 8388608.0);
    }
    return true;
}
} // namespace own_tables
