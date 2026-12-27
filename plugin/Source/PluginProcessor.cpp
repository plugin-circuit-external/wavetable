#include "PluginProcessor.h"
#include "WavetableVoice.h"
#include "tables.h"

#if ! GIN_HEADLESS
 #include "PluginEditor.h"
#endif

static const char* const defaultTables[] = { "Pulse Width", "Sine to Saw" };

// Builds a conversion function for a choice parameter: the value is an index into
// names, and typed text maps back to the index of the matching name
static gin::Parameter::ConversionFunction choicesConversion (juce::StringArray names)
{
    return [names] (const gin::Parameter&, const std::variant<float, juce::String>& in) -> std::variant<float, juce::String>
    {
        if (auto v = std::get_if<float> (&in))
        {
            auto idx = int (*v);
            if (juce::isPositiveAndBelow (idx, names.size()))
                return names[idx];

            jassertfalse;
            return juce::String();
        }

        auto t = std::get<juce::String> (in).trim();
        for (int i = 0; i < names.size(); i++)
            if (t.equalsIgnoreCase (names[i]))
                return float (i);
        return t.getFloatValue();
    };
}

static gin::Parameter::ConversionFunction subTextFunction()
{
    return choicesConversion ({ "Sine", "Triangle", "Saw", "Pulse 50%", "Pulse 25%", "Pulse 12%" });
}

static gin::Parameter::ConversionFunction noiseTextFunction()
{
    return choicesConversion ({ "White", "Pink" });
}

static gin::Parameter::ConversionFunction lfoTextFunction()
{
    // Indexed by gin::LFO::WaveShape
    return choicesConversion ({ "None", "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Square+",
                                "S&H", "Noise", "Step Up 3", "Step Up 4", "Step Up 8",
                                "Step Down 3", "Step Down 4", "Step Down 8",
                                "Pyramid 3", "Pyramid 5", "Pyramid 9" });
}

static std::variant<float, juce::String> enableTextFunction (const gin::Parameter&, const std::variant<float, juce::String>& in)
{
    if (auto v = std::get_if<float> (&in))
        return juce::String (*v > 0.0f ? "On" : "Off");

    auto t = std::get<juce::String> (in).trim();
    if (t.equalsIgnoreCase ("On"))  return 1.0f;
    if (t.equalsIgnoreCase ("Off")) return 0.0f;
    return t.getFloatValue();
}

static std::variant<float, juce::String> durationTextFunction (const gin::Parameter&, const std::variant<float, juce::String>& in)
{
    auto& durations = gin::NoteDuration::getNoteDurations();

    if (auto v = std::get_if<float> (&in))
        return durations[size_t (*v)].getName();

    auto t = std::get<juce::String> (in).trim();
    for (size_t i = 0; i < durations.size(); i++)
        if (t.equalsIgnoreCase (durations[i].getName()))
            return float (i);
    return t.getFloatValue();
}

static std::variant<float, juce::String> distortionAmountTextFunction (const gin::Parameter&, const std::variant<float, juce::String>& in)
{
    if (auto v = std::get_if<float> (&in))
        return juce::String (*v * 5.0f - 1.0f, 1);

    return (std::get<juce::String> (in).getFloatValue() + 1.0f) / 5.0f;
}

static gin::Parameter::ConversionFunction filterTextFunction()
{
    return choicesConversion ({ "LP 12", "LP 24", "HP 12", "HP 24", "BP 12", "BP 24", "NT 12", "NT 24" });
}

static std::variant<float, juce::String> freqTextFunction (const gin::Parameter&, const std::variant<float, juce::String>& in)
{
    if (auto v = std::get_if<float> (&in))
        return juce::String (int (gin::getMidiNoteInHertz (*v)));

    return gin::getMidiNoteFromHertz (std::get<juce::String> (in).getFloatValue());
}

static gin::Parameter::ConversionFunction glideModeTextFunction()
{
    return choicesConversion ({ "Off", "Glissando", "Portamento" });
}

//==============================================================================
void WavetableAudioProcessor::OSCParams::setup (WavetableAudioProcessor& p, int idx)
{
    juce::String id = "osc" + juce::String (idx + 1);
    juce::String nm = "OSC" + juce::String (idx + 1) + " ";

    enable     = p.addIntParam (id + "enable",     nm + "Enable",      "Enable",    "", { 0.0, 1.0, 1.0, 1.0 }, idx == 0 ? 1.0f : 0.0f, 0.0f);
    retrig     = p.addIntParam (id + "retrig",     nm + "Retrig",      "Retrig",    "", { 0.0, 1.0, 1.0, 1.0 }, 0.0, 0.0f, enableTextFunction);
    voices     = p.addIntParam (id + "unison",     nm + "Unison",      "Unison",    "", { 1.0, 8.0, 1.0, 1.0 }, 1.0, 0.0f);
    tune       = p.addExtParam (id + "tune",       nm + "Tune",        "Tune",      "st", { -36.0, 36.0, 1.0, 1.0 }, 0.0, 0.0f);
    finetune   = p.addExtParam (id + "finetune",   nm + "Fine Tune",   "Fine",      "ct", { -100.0, 100.0, 0.0, 1.0 }, 0.0, 0.0f);
    level      = p.addExtParam (id + "level",      nm + "Level",       "Level",     "db", { -100.0, 0.0, 1.0, 4.0 }, 0.0, 0.0f);
    pos        = p.addExtParam (id + "pos",        nm + "Pos",         "Pos",       "%", { 0.0, 100.0, 0.0, 1.0 }, 00.0, 0.0f);
    detune     = p.addExtParam (id + "detune",     nm + "Detune",      "Detune",    "", { 0.0, 0.5, 0.0, 1.0 }, 0.0, 0.0f);
    spread     = p.addExtParam (id + "spread",     nm + "Spread",      "Spread",    "%", { -100.0, 100.0, 0.0, 1.0 }, 0.0, 0.0f);
    pan        = p.addExtParam (id + "pan",        nm + "Pan",         "Pan",       "", { -1.0, 1.0, 0.0, 1.0 }, 0.0, 0.0f);
    formant    = p.addExtParam (id + "formant",    nm + "Formant",     "Formant",   "", { -1.0, 1.0, 0.0, 1.0 }, 0.0, 0.0f);
    bend       = p.addExtParam (id + "bend",       nm + "Bend",        "Bend",      "", { -1.0, 1.0, 0.0, 1.0 }, 0.0, 0.0f);

    level->conversionFunction = [] (float in)   { return juce::Decibels::decibelsToGain (in); };
}

//==============================================================================
void WavetableAudioProcessor::SubParams::setup (WavetableAudioProcessor& p)
{
    juce::String id = "sub";
    juce::String nm = "SUB ";

    enable     = p.addIntParam (id + "enable",     nm + "Enable",      "Enable",    "", { 0.0, 1.0, 1.0, 1.0 }, 0.0f, 0.0f, enableTextFunction);
    retrig     = p.addIntParam (id + "retrig",     nm + "Retrig",      "Retrig",    "", { 0.0, 1.0, 1.0, 1.0 }, 0.0, 0.0f, enableTextFunction);
    wave       = p.addIntParam (id + "wave",       nm + "Wave",        "Wave",      "", { 0.0, 5.0, 1.0, 1.0 }, 1.0, 0.0f, subTextFunction());
    tune       = p.addExtParam (id + "tune",       nm + "Tune",        "Tune",      "st", { -36.0, 36.0, 1.0, 1.0 }, 0.0, 0.0f);
    level      = p.addExtParam (id + "level",      nm + "Level",       "Level",     "db", { -100.0, 0.0, 1.0, 4.0 }, 0.0, 0.0f);
    pan        = p.addExtParam (id + "pan",        nm + "Pan",         "Pan",       "", { -1.0, 1.0, 0.0, 1.0 }, 0.0, 0.0f);

    level->conversionFunction = [] (float in)   { return juce::Decibels::decibelsToGain (in); };
}

//==============================================================================
void WavetableAudioProcessor::NoiseParams::setup (WavetableAudioProcessor& p)
{
    juce::String id = "noise";
    juce::String nm = "Noise ";

    enable     = p.addIntParam (id + "enable",     nm + "Enable",      "Enable",    "", { 0.0, 1.0, 1.0, 1.0 }, 0.0f, 0.0f);
    type       = p.addIntParam (id + "type",       nm + "Type",        "Type",      "", { 0.0, 1.0, 1.0, 1.0 }, 0.0, 0.0f, noiseTextFunction());
    level      = p.addExtParam (id + "level",      nm + "Level",       "Level",     "db", { -100.0, 0.0, 1.0, 4.0 }, 0.0, 0.0f);
    pan        = p.addExtParam (id + "pan",        nm + "Pan",         "Pan",       "", { -1.0, 1.0, 0.0, 1.0 }, 0.0, 0.0f);

    level->conversionFunction = [] (float in)   { return juce::Decibels::decibelsToGain (in); };
}

//==============================================================================
void WavetableAudioProcessor::FilterParams::setup (WavetableAudioProcessor& p)
{
    juce::String id = "flt";
    juce::String nm = "FLT ";

    float maxFreq = float (gin::getMidiNoteFromHertz (20000.0));

    enable           = p.addIntParam (id + "enable",  nm + "Enable",  "",           "", { 0.0, 1.0, 1.0, 1.0 }, 1.0f, 0.0f);
    retrig           = p.addIntParam (id + "retrig",  nm + "Retrig",   "Retrig",    "", { 0.0, 1.0, 1.0, 1.0 }, 1.0, 0.0f, enableTextFunction);
    type             = p.addIntParam (id + "type",    nm + "Type",    "Type",       "", { 0.0, 7.0, 1.0, 1.0 }, 0.0, 0.0f, filterTextFunction());
    keyTracking      = p.addExtParam (id + "key",     nm + "Key",     "Key",        "%", { 0.0, 100.0, 0.0, 1.0 }, 0.0, 0.0f);
    velocityTracking = p.addExtParam (id + "vel",     nm + "Vel",     "Vel",        "%", { 0.0, 100.0, 0.0, 1.0 }, 0.0, 0.0f);
    frequency        = p.addExtParam (id + "freq",    nm + "Freq",    "Freq",       "Hz", { 0.0, maxFreq, 0.0, 1.0 }, 64.0, 0.0f, freqTextFunction);
    resonance        = p.addExtParam (id + "res",     nm + "Res",     "Res",        "", { 0.0, 100.0, 0.0, 1.0 }, 0.0, 0.0f);
    amount           = p.addExtParam (id + "amount",  nm + "Amount",  "Amnt",       "", { -1.0, 1.0, 0.0, 1.0 }, 0.0, 0.0f);
    attack           = p.addExtParam (id + "attack",  nm + "Attack",  "A",          "s", { 0.0, 60.0, 0.0, 0.2f }, 0.1f, 0.0f);
    decay            = p.addExtParam (id + "decay",   nm + "Decay",   "D",          "s", { 0.0, 60.0, 0.0, 0.2f }, 0.1f, 0.0f);
    sustain          = p.addExtParam (id + "sustain", nm + "Sustain", "S",          "%", { 0.0, 100.0, 0.0, 1.0 }, 80.0f, 0.0f);
    release          = p.addExtParam (id + "release", nm + "Release", "R",          "s", { 0.0, 60.0, 0.0, 0.2f }, 0.1f, 0.0f);
    wt1              = p.addIntParam (id + "wt1",     nm + "WT1",     "",           "", { 0.0, 1.0, 1.0, 1.0f }, 1.0f, 0.0f);
    wt2              = p.addIntParam (id + "wt2",     nm + "WT2",     "",           "", { 0.0, 1.0, 1.0, 1.0f }, 1.0f, 0.0f);
    sub              = p.addIntParam (id + "sub",     nm + "sub",     "",           "", { 0.0, 1.0, 1.0, 1.0f }, 1.0f, 0.0f);
    noise            = p.addIntParam (id + "noise",   nm + "noise",   "",           "", { 0.0, 1.0, 1.0, 1.0f }, 1.0f, 0.0f);

    sustain->conversionFunction          = [] (float in) { return in / 100.0f; };
    velocityTracking->conversionFunction = [] (float in) { return in / 100.0f; };
    keyTracking->conversionFunction      = [] (float in) { return in / 100.0f; };
}

//==============================================================================
void WavetableAudioProcessor::EnvParams::setup (WavetableAudioProcessor& p, int idx)
{
    juce::String id = "env" + juce::String (idx + 1);
    juce::String nm = "ENV" + juce::String (idx + 1) + " ";

    enable           = p.addIntParam (id + "enable",  nm + "Enable",  "Enable", "", { 0.0, 1.0, 1.0, 1.0 }, 0.0, 0.0f, enableTextFunction);
    retrig           = p.addIntParam (id + "retrig",  nm + "Retrig",  "Retrig", "", { 0.0, 1.0, 1.0, 1.0 }, 1.0, 0.0f, enableTextFunction);
    attack           = p.addExtParam (id + "attack",  nm + "Attack",  "A",     "s", { 0.0, 60.0, 0.0, 0.2f }, 0.1f, 0.0f);
    decay            = p.addExtParam (id + "decay",   nm + "Decay",   "D",     "s", { 0.0, 60.0, 0.0, 0.2f }, 0.1f, 0.0f);
    sustain          = p.addExtParam (id + "sustain", nm + "Sustain", "S",     "%", { 0.0, 100.0, 0.0, 1.0 }, 80.0f, 0.0f);
    release          = p.addExtParam (id + "release", nm + "Release", "R",     "s", { 0.0, 60.0, 0.0, 0.2f }, 0.1f, 0.0f);

    sustain->conversionFunction = [] (float in) { return in / 100.0f; };
}

//==============================================================================
void WavetableAudioProcessor::LFOParams::setup (WavetableAudioProcessor& p, int idx)
{
    juce::String id = "lfo" + juce::String (idx + 1);
    juce::String nm = "LFO" + juce::String (idx + 1) + " ";

    auto notes = gin::NoteDuration::getNoteDurations();

    enable           = p.addIntParam (id + "enable",  nm + "Enable",  "Enable", "", { 0.0, 1.0, 1.0, 1.0 }, 0.0f, 0.0f, enableTextFunction);
    sync             = p.addIntParam (id + "sync",    nm + "Sync",    "Sync",   "", { 0.0, 1.0, 1.0, 1.0 }, 0.0, 0.0f, enableTextFunction);
    retrig           = p.addIntParam (id + "retrig",  nm + "Retrig",  "Retrig", "", { 0.0, 1.0, 1.0, 1.0 }, 1.0, 0.0f, enableTextFunction);
    wave             = p.addIntParam (id + "wave",    nm + "Wave",    "Wave",   "", { 1.0, 17.0, 1.0, 1.0 }, 1.0, 0.0f, lfoTextFunction());
    rate             = p.addExtParam (id + "rate",    nm + "Rate",    "Rate",   "Hz", { 0.0, 50.0, 0.0, 0.3f }, 10.0, 0.0f);
    beat             = p.addIntParam (id + "beat",    nm + "Beat",    "Beat",   "", { 0.0, float (notes.size() - 1), 1.0, 1.0 }, 13.0, 0.0f, durationTextFunction);
    depth            = p.addExtParam (id + "depth",   nm + "Depth",   "Depth",  "", { -1.0, 1.0, 0.0, 1.0 }, 1.0, 0.0f);
    phase            = p.addExtParam (id + "phase",   nm + "Phase",   "Phase",  "", { -1.0, 1.0, 0.0, 1.0 }, 0.0, 0.0f);
    offset           = p.addExtParam (id + "offset",  nm + "Offset",  "Offset", "", { -1.0, 1.0, 0.0, 1.0 }, 0.0, 0.0f);
    fade             = p.addExtParam (id + "fade",    nm + "Fade",    "Fade",   "s", { -60.0, 60.0, 0.0, 0.2f, true }, 0.0f, 0.0f);
    delay            = p.addExtParam (id + "delay",   nm + "Delay",   "Delay",  "s", { 0.0, 60.0, 0.0, 0.2f }, 0.0f, 0.0f);
    xgrid            = p.addIntParam (id + "xgrid",   nm + "XGrid",   "XGrid",   "", { 2.0, 32.0, 1.0, 1.0 }, 8.0, 0.0f);
    ygrid            = p.addIntParam (id + "ygrid",   nm + "YGrid",   "YGrid",   "", { 2.0, 32.0, 1.0, 1.0 }, 2.0, 0.0f);
}

//==============================================================================
void WavetableAudioProcessor::StepLFOParams::setup (WavetableAudioProcessor& p)
{
    juce::String id = "slfo";
    juce::String nm = "Step LFO";

    auto notes = gin::NoteDuration::getNoteDurations();

    enable           = p.addIntParam (id + "enable",  nm + "Enable",  "Enable", "", { 0.0, 1.0, 1.0, 1.0 }, 0.0f, 0.0f, enableTextFunction);
    beat             = p.addIntParam (id + "beat",    nm + "Beat",    "Beat",   "", { 0.0, float (notes.size() - 1), 1.0, 1.0 }, 13.0, 0.0f, durationTextFunction);
    length           = p.addIntParam (id + "length",  nm + "Length",  "Length", "", { 2.0, 32.0, 1.0, 1.0f }, 8.0f, 0.0f);
    retrig           = p.addIntParam (id + "retrig",  nm + "Retrig",  "Retrig", "", { 0.0, 1.0, 1.0, 1.0 }, 1.0, 0.0f, enableTextFunction);

    for (int i = 0; i < Cfg::numStepLFOSteps; i++)
    {
        auto num = juce::String (i + 1);
        level[i] = p.addIntParam (id + "step" + num,  nm + "Step " + num, "", "", { -1.0, 1.0, 0.0, 1.0f }, 0.0f, 0.0f);
    }
}

//==============================================================================
void WavetableAudioProcessor::GateParams::setup (WavetableAudioProcessor& p)
{
    juce::String id = "gate";
    juce::String nm = "Gate";

    auto notes = gin::NoteDuration::getNoteDurations();

    enable           = p.addIntParam (id + "enable",  nm + "Enable",  "Enable", "", { 0.0, 1.0, 1.0, 1.0 }, 0.0f, 0.0f, enableTextFunction);
    beat             = p.addIntParam (id + "beat",    nm + "Beat",    "Beat",   "", { 0.0, float (notes.size() - 1), 1.0, 1.0 }, 7.0, 0.0f, durationTextFunction);
    length           = p.addIntParam (id + "length",  nm + "Length",  "Length", "", { 2.0, Cfg::numGateSteps, 1.0, 1.0f }, 8.0f, 0.0f);
    attack           = p.addExtParam (id + "attack",  nm + "Attack",  "A",     "s", { 0.0, 1.0, 0.0, 0.2f }, 0.1f, 0.0f);
    release          = p.addExtParam (id + "release", nm + "Release", "R",     "s", { 0.0, 1.0, 0.0, 0.2f }, 0.1f, 0.0f);

    for (int i = 0; i < Cfg::numGateSteps; i++)
    {
        auto num = juce::String (i + 1);
        l[i]     = p.addIntParam (id + "l" + num,  nm + "L " + num, "", "", { 0.0, 1.0, 1.0, 1.0f }, (i % 2 == 0 || i % 5 == 0) ? 1.0f : 0.0f, 0.0f);
        r[i]     = p.addIntParam (id + "r" + num,  nm + "R " + num, "", "", { 0.0, 1.0, 1.0, 1.0f }, (i % 2 == 0 || i % 5 == 0) ? 1.0f : 0.0f, 0.0f);
    }
}

//==============================================================================
void WavetableAudioProcessor::ADSRParams::setup (WavetableAudioProcessor& p)
{
    retrig           = p.addIntParam ("retrig",  "Retrig",  "Retrig","", { 0.0, 1.0, 1.0, 1.0 },     1.0f, 0.0f, enableTextFunction);
    velocityTracking = p.addExtParam ("vel",     "Vel",     "Vel",   "", { 0.0, 100.0, 0.0, 1.0 }, 100.0f, 0.0f);
    attack           = p.addExtParam ("attack",  "Attack",  "A",     "s", { 0.0, 60.0, 0.0, 0.2f },  0.1f, 0.0f);
    decay            = p.addExtParam ("decay",   "Decay",   "D",     "s", { 0.0, 60.0, 0.0, 0.2f },  0.1f, 0.0f);
    sustain          = p.addExtParam ("sustain", "Sustain", "S",     "%", { 0.0, 100.0, 0.0, 1.0 }, 80.0f, 0.0f);
    release          = p.addExtParam ("release", "Release", "R",     "s", { 0.0, 60.0, 0.0, 0.2f },  0.1f, 0.0f);

    sustain->conversionFunction          = [] (float in) { return in / 100.0f; };
    velocityTracking->conversionFunction = [] (float in) { return in / 100.0f; };
}

//==============================================================================
void WavetableAudioProcessor::GlobalParams::setup (WavetableAudioProcessor& p)
{
    mono        = p.addIntParam ("mono",        "Mono",       "",         "",   { 0.0, 1.0, 0.0, 1.0 }, 0.0, 0.0f, enableTextFunction);
    glideMode   = p.addIntParam ("gMode",       "Glide Mode", "Glide",    "",   { 0.0, 2.0, 0.0, 1.0 }, 0.0f, 0.0f, glideModeTextFunction());
    glideRate   = p.addExtParam ("gRate",       "Glide Time", "Time",     "s",  { 0.001f, 20.0, 0.0, 0.2f }, 0.3f, 0.0f);
    legato      = p.addIntParam ("legato",      "Legato",     "",         "",   { 0.0, 1.0, 0.0, 1.0 }, 0.0, 0.0f, enableTextFunction);
    level       = p.addExtParam ("level",       "Level",      "",         "db", { -100.0, 0.0, 1.0, 4.0f }, 0.0, 0.0f);
    voices      = p.addIntParam ("voices",      "Voices",     "",         "",   { 2.0, 40.0, 1.0, 1.0 }, 40.0f, 0.0f);
    mpe         = p.addIntParam ("mpe",         "MPE",        "",         "",   { 0.0, 1.0, 1.0, 1.0 }, 0.0f, 0.0f, enableTextFunction);
    pitchBend   = p.addIntParam ("pitchbend",   "Pitch Bend", "PB Range", "",   { 0.0, 48.0, 1.0, 1.0 }, 2.0f, 0.0f);

    level->conversionFunction     = [] (float in) { return juce::Decibels::decibelsToGain (in); };

	if (auto props = p.getSettings())
		mpe->setUserValue (props->getBoolValue ("mpe", false) ? 1.0f : 0.0f);
}

//==============================================================================
void WavetableAudioProcessor::UIParams::setup (WavetableAudioProcessor& p)
{
    activeLFO   = p.addIntParam ("uiLFO",   "LFO", "", "",   { 0.0, 2.0, 0.0, 1.0 }, 0.0, 0.0f);
    activeENV   = p.addIntParam ("uiENV",   "ENV", "", "",   { 0.0, 2.0, 0.0, 1.0 }, 0.0f, 0.0f);
    activeMOD   = p.addIntParam ("uiMOD",   "MOD", "", "",   { 0.0, 1.0, 0.0, 1.0 }, 0.0f, 0.0f);
}

//==============================================================================
void WavetableAudioProcessor::ChorusParams::setup (WavetableAudioProcessor& p)
{
    enable = p.addIntParam ("chEnable",    "Enable",  "",   "",   { 0.0, 1.0, 1.0, 1.0 }, 0.0f, 0.0f, enableTextFunction);
    delay  = p.addExtParam ("chDelay",     "Delay",   "",   "ms", {0.1f, 30.0f, 0.0f, 1.0f}, 1.0f, 0.0f);
    depth  = p.addExtParam ("chDepth",     "Depth",   "",   "ms", {0.1f, 20.0f, 0.0f, 1.0f}, 1.0f, 0.0f);
    rate   = p.addExtParam ("chSpeed",     "Speed",   "",   "Hz", {0.1f, 10.0f, 0.0f, 1.0f}, 3.0f, 0.0f);
    width  = p.addExtParam ("chWidth",     "Width",   "",   "",   {0.0f, 1.0f,  0.0f, 1.0f}, 0.5f, 0.0f);
    mix    = p.addExtParam ("chMix",       "Mix",     "",   "",   {0.0f, 1.0f,  0.0f, 1.0f}, 0.5f, 0.0f);

    delay->conversionFunction = [] (float in) { return in / 1000.0f; };
    depth->conversionFunction = [] (float in) { return in / 1000.0f; };
}

//==============================================================================
void WavetableAudioProcessor::DistortionParams::setup (WavetableAudioProcessor& p)
{
    enable   = p.addIntParam ("dsEnable",   "Enable",     "",   "", { 0.0, 1.0, 1.0, 1.0 }, 0.0f, 0.0f, enableTextFunction);
    amount   = p.addExtParam ("dsAmount",   "Amount",     "",   "", { 0.0, 1.0, 0.0, 1.0 }, 0.2f, 0.0f, distortionAmountTextFunction);
}

//==============================================================================
void WavetableAudioProcessor::DelayParams::setup (WavetableAudioProcessor& p)
{
    enable = p.addIntParam ("dlEnable",    "Enable",     "",   "", { 0.0, 1.0, 1.0, 1.0 }, 0.0f, 0.0f, enableTextFunction);

    float mxd = float (gin::NoteDuration::getNoteDurations().size()) - 1.0f;

    sync  = p.addExtParam ("dlSync",  "Sync",      "", "",   {   0.0f,   1.0f, 1.0f, 1.0f},    0.0f, 0.0f, enableTextFunction);
    time  = p.addExtParam ("dlTime",  "Delay",     "", "",   {   0.0f, 120.0f, 0.0f, 0.3f},    1.0f, 0.0f);
    beat  = p.addExtParam ("dlBeat",  "Delay",     "", "",   {   0.0f,    mxd, 1.0f, 1.0f},   13.0f, 0.0f, durationTextFunction);
    fb    = p.addExtParam ("dlFb",    "FB",        "", "dB", {-100.0f,   0.0f, 0.0f, 5.0f},  -10.0f, 0.0f);
    cf    = p.addExtParam ("dlCf",    "CF",        "", "dB", {-100.0f,   0.0f, 0.0f, 5.0f}, -100.0f, 0.0f);
    mix   = p.addExtParam ("dlMix",   "Mix",       "", "%",  {   0.0f, 100.0f, 0.0f, 1.0f},    0.5f, 0.0f);

    delay = p.addIntParam ("dlDelay", "Delay",     "", "",   {   0.0f, 120.0f, 0.0f, 1.0f},    1.0f, 0.0f);

    fb->conversionFunction  = [] (float in) { return juce::Decibels::decibelsToGain (in); };
    cf->conversionFunction  = [] (float in) { return juce::Decibels::decibelsToGain (in); };
    mix->conversionFunction = [] (float in) { return in / 100.0f; };
}

//==============================================================================
void WavetableAudioProcessor::ReverbParams::setup (WavetableAudioProcessor& p)
{
    enable     = p.addIntParam ("rvEnable",   "Enable",  "",   "", { 0.0, 1.0, 1.0, 1.0 }, 0.0, 0.0f);

    size        = p.addExtParam ("rvbSize",     "Size",     "",   "", {0.0f, 1.0f,    0.0f, 2.0f}, 0.0f, 0.0f);
    decay       = p.addExtParam ("rvbDecay",    "Decay",    "",   "", {0.0f, 1.0f,    0.0f, 1.0f}, 0.0f, 0.0f);
    lowpass     = p.addExtParam ("rvbLowpass",  "Lowpass",  "",   "", {16.0f, 20000.0f, 0.0f, 0.3f}, 10000.0f, 0.0f);
    damping     = p.addExtParam ("rvbDamping",  "Damping",  "",   "", {16.0f, 20000.0f, 0.0f, 0.3f}, 10000.0f, 0.0f);
    predelay    = p.addExtParam ("rvbPredelay", "Predelay", "",   "", {0.0f, 0.1f,    0.0f, 1.0f}, 0.0f, 0.0f);
    mix         = p.addExtParam ("rvbMix",      "Mix",      "",   "", {0.0f, 1.0f,    0.0f, 1.0f}, 0.0f, 0.0f);
}

//==============================================================================
void WavetableAudioProcessor::FXParams::setup (WavetableAudioProcessor& p)
{
    fx1         = p.addIntParam ("fxOrder1",   "FX1",       "",   "", { 0.0, 4.0, 1.0, 1.0 }, fxGate,    0.0f);
    fx2         = p.addIntParam ("fxOrder2",   "FX2",       "",   "", { 0.0, 4.0, 1.0, 1.0 }, fxChorus,  0.0f);
    fx3         = p.addIntParam ("fxOrder3",   "FX3",       "",   "", { 0.0, 4.0, 1.0, 1.0 }, fxDistort, 0.0f);
    fx4         = p.addIntParam ("fxOrder4",   "FX4",       "",   "", { 0.0, 4.0, 1.0, 1.0 }, fxDelay,   0.0f);
    fx5         = p.addIntParam ("fxOrder5",   "FX5",       "",   "", { 0.0, 4.0, 1.0, 1.0 }, fxReverb,  0.0f);
    distMode    = p.addIntParam ("distMode",   "Dist Mode", "",   "", { 0.0, 3.0, 1.0, 1.0 }, 0,  0.0f);
}

//==============================================================================
void WavetableAudioProcessor::BitCrusherParams::setup (WavetableAudioProcessor& p)
{
    juce::String id = "crush";
    juce::String nm = "Crush ";

    rate = p.addExtParam (id + "rate",  nm + "Rate",  "Rate",    "", { 0.0, 1.0, 0.0, 1.0f }, 0.5f, 0.0f);
    rez  = p.addExtParam (id + "rez",   nm + "Rez",   "Rez",     "", { 0.0, 1.0, 0.0, 1.0f }, 0.5f, 0.0f);
    hard = p.addExtParam (id + "hard",  nm + "Hard",  "Hard",    "", { 0.0, 1.0, 0.0, 1.0f }, 0.8f, 0.0f);
    mix  = p.addExtParam (id + "mix",   nm + "Mix",   "Mix",     "", { 0.0, 1.0, 0.0, 1.0f }, 1.0f, 0.0f);
}

//==============================================================================
void WavetableAudioProcessor::FireAmpParams::setup (WavetableAudioProcessor& p)
{
    juce::String id = "fire";
    juce::String nm = "Fire ";

    gain   = p.addExtParam (id + "gain",   nm + "Gain",   "Gain",    "", { 0.0, 1.0, 0.0, 1.0f }, 0.5f, 0.0f);
    tone   = p.addExtParam (id + "tone",   nm + "Tone",   "Tone",    "", { 0.0, 1.0, 0.0, 1.0f }, 0.5f, 0.0f);
    output = p.addExtParam (id + "output", nm + "Output", "Output",  "", { 0.0, 1.0, 0.0, 1.0f }, 0.8f, 0.0f);
    mix    = p.addExtParam (id + "mix",    nm + "Mix",    "Mix",     "", { 0.0, 1.0, 0.0, 1.0f }, 1.0f, 0.0f);
}

//==============================================================================
void WavetableAudioProcessor::GrindAmpParams::setup (WavetableAudioProcessor& p)
{
    juce::String id = "grind";
    juce::String nm = "Grind ";

    gain   = p.addExtParam (id + "gain",   nm + "Gain",   "Gain",    "", { 0.0, 1.0, 0.0, 1.0f }, 0.5f, 0.0f);
    tone   = p.addExtParam (id + "tone",   nm + "Tone",   "Tone",    "", { 0.0, 1.0, 0.0, 1.0f }, 0.5f, 0.0f);
    output = p.addExtParam (id + "output", nm + "Output", "Output",  "", { 0.0, 1.0, 0.0, 1.0f }, 0.8f, 0.0f);
    mix    = p.addExtParam (id + "mix",    nm + "Mix",    "Mix",     "", { 0.0, 1.0, 0.0, 1.0f }, 1.0f, 0.0f);
}

//==============================================================================
namespace
{
    juce::File userResourceRoot()
    {
       #if JUCE_MAC
        return juce::File::getSpecialLocation (juce::File::userHomeDirectory)
                  .getChildFile ("Library/Audio/Presets/SocaLabs/Wavetable");
       #elif JUCE_WINDOWS
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                  .getChildFile ("SocaLabs/Wavetable");
       #else
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                  .getChildFile ("SocaLabs/Wavetable");
       #endif
    }

    juce::File systemResourceRoot()
    {
       #if JUCE_MAC
        return juce::File ("/Library/Audio/Presets/SocaLabs/Wavetable");
       #elif JUCE_WINDOWS
        return juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory)
                  .getChildFile ("SocaLabs/Wavetable");
       #else
        return juce::File ("/usr/share/SocaLabs/Wavetable");
       #endif
    }
}

//==============================================================================
static gin::ProcessorOptions createProcessorOptions()
{
    return gin::ProcessorOptions()
        .withoutUpdateChecker()
        .withoutNewsChecker();
}

WavetableAudioProcessor::WavetableAudioProcessor()
  : gin::Processor (juce::AudioProcessor::BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true), false, createProcessorOptions()),
    bitcrusher (FXBaseCallback ([this] { return gin::Processor::getSampleRate(); })),
    fireAmp (FXBaseCallback ([this] { return gin::Processor::getSampleRate(); })),
    grindAmp (FXBaseCallback ([this] { return gin::Processor::getSampleRate(); }))
{
	mtsClient = MTS_RegisterClient();
    enableLegacyMode();
    setVoiceStealingEnabled (true);
    juce::Random::getSystemRandom(); // makes itself when it is used first, not in the first note

    osc1Table = defaultTables[0];
    osc2Table = defaultTables[1];

    reloadWavetables();

    for (int i = 0; i < juce::numElementsInArray (oscParams); i++)
        oscParams[i].setup (*this, i);

    subParams.setup (*this);
    noiseParams.setup (*this);
    filterParams.setup (*this);

    for (int i = 0; i < juce::numElementsInArray (envParams); i++)
        envParams[i].setup (*this, i);

    for (int i = 0; i < juce::numElementsInArray (lfoParams); i++)
        lfoParams[i].setup (*this, i);

    stepLfoParams.setup (*this);
    adsrParams.setup (*this);

    globalParams.setup (*this);
    uiParams.setup (*this);
    gateParams.setup (*this);
    chorusParams.setup (*this);
    distortionParams.setup (*this);
    delayParams.setup (*this);
    reverbParams.setup (*this);
    fxParams.setup (*this);

    versionHint++;
    bitcrusherParams.setup (*this);
    fireAmpParams.setup (*this);
    grindAmpParams.setup (*this);

    for (int i = 0; i < 50; i++)
    {
        auto voice = new WavetableVoice (*this);
        modMatrix.addVoice (voice);
        addVoice (voice);
    }

    setupModMatrix();
    init();

    lastMono = globalParams.mono->isOn();

	reset();
}

WavetableAudioProcessor::~WavetableAudioProcessor()
{
	MTS_DeregisterClient (mtsClient);
	mtsClient = nullptr;
}

void WavetableAudioProcessor::reloadWavetables()
{
    auto sr = gin::Processor::getSampleRate();
    if (sr == 0)
        return;

    for (int osc = 0; osc < Cfg::numOSCs; osc++)
    {
        auto name = (osc == 0 ? osc1Table : osc2Table).toString();
        auto& data = osc == 0 ? userTable1 : userTable2;
        auto size = osc == 0 ? osc1Size : osc2Size;

        auto& v = curTables[osc];
        if (v.name == name && juce::exactlyEqual (v.sampleRate, sr) && v.data == data && v.size == size)
            continue;

        gin::Wavetable t;
        if (data.isEmpty() || ! loadWaveTable (t, sr, data, size))
        {
            // The name of a table that isn't here stays, it plays the default one
            juce::AudioSampleBuffer buf;
            if (! own_tables::render (name, buf))
                own_tables::render (defaultTables[osc], buf);

            loadWavetables (t, sr, buf, 44100.0, own_tables::frameSize);
        }

        v.name = name;
        v.sampleRate = sr;
        v.data = data;
        v.size = size;

        {
            juce::SpinLock::ScopedLockType sl (newTables[osc].lock);
            std::swap (t, newTables[osc].table);
            newTables[osc].isNew = true;
            newTables[osc].isOld = false;
        }
    }

    if (modMatrix.isRemote) // the editor's copy has no audio thread
        takeNewTables();
}

void WavetableAudioProcessor::takeNewTables()
{
    gin::Wavetable* tables[] = { &osc1Tables, &osc2Tables };

    for (int osc = 0; osc < Cfg::numOSCs; osc++)
    {
        auto& n = newTables[osc];
        juce::SpinLock::ScopedTryLockType sl (n.lock);
        if (sl.isLocked() && std::exchange (n.isNew, false))
        {
            std::swap (*tables[osc], n.table);
            n.isOld = true;
        }
    }
}

void WavetableAudioProcessor::freeOldTables()
{
    for (auto& n : newTables)
    {
        gin::Wavetable old;
        juce::SpinLock::ScopedLockType sl (n.lock);
        if (! n.isNew)
            std::swap (old, n.table);
        n.isOld = false;
    }
}

void WavetableAudioProcessor::incWavetable (int osc, int delta)
{
    auto& table = osc == 0 ? osc1Table : osc2Table;

    auto tables = getWavetableNames();

    auto idx = tables.indexOf (table.toString());

    idx += delta;
    if (idx < 0) idx = tables.size() - 1;
    if (idx >= tables.size()) idx = 0;

    setFactoryWavetable (osc, tables[idx]);
}

bool WavetableAudioProcessor::loadUserWavetable (int osc, const juce::File& f, int sz)
{
    juce::MemoryBlock raw;
    f.loadFileAsData (raw);

    return setUserWavetable (osc, f.getFileNameWithoutExtension(), raw, sz);
}

bool WavetableAudioProcessor::setUserWavetable (int osc, const juce::String& name, const juce::MemoryBlock& data, int sz)
{
    if (checkWavetable (data, sz) == 0)
        return false;

    (osc == 0 ? userTable1 : userTable2) = data;
    (osc == 0 ? osc1Size   : osc2Size)   = sz;
    (osc == 0 ? osc1Table  : osc2Table)  = name;

    reloadWavetables();
    return true;
}

void WavetableAudioProcessor::setFactoryWavetable (int osc, const juce::String& name)
{
    (osc == 0 ? userTable1 : userTable2).reset();
    (osc == 0 ? osc1Size   : osc2Size)   = -1;
    (osc == 0 ? osc1Table  : osc2Table)  = name;

    reloadWavetables();
}

//==============================================================================
void WavetableAudioProcessor::stateUpdated()
{
    modMatrix.stateUpdated (state);

    osc1Table = state.getProperty ("wt1", defaultTables[0]);
    osc2Table = state.getProperty ("wt2", defaultTables[1]);

    osc1Size = state.getProperty ("wt1Size", -1);
    osc2Size = state.getProperty ("wt2Size", -1);

    userTable1.reset();
    userTable2.reset();
    
    userTable1.fromBase64Encoding (state.getProperty ("wt1Data").toString());
    userTable2.fromBase64Encoding (state.getProperty ("wt2Data").toString());

    if (checkWavetable (userTable1, osc1Size) == 0) userTable1.reset();
    if (checkWavetable (userTable2, osc2Size) == 0) userTable2.reset();

    reloadWavetables();
    presetLoaded = true;
}

void WavetableAudioProcessor::updateState()
{
    modMatrix.updateState (state);

    state.setProperty ("wt1", osc1Table, nullptr);
    state.setProperty ("wt2", osc2Table, nullptr);

    state.setProperty ("wt1Size", osc1Size, nullptr);
    state.setProperty ("wt2Size", osc2Size, nullptr);

    state.setProperty ("wt1Data", userTable1.toBase64Encoding(), nullptr);
    state.setProperty ("wt2Data", userTable2.toBase64Encoding(), nullptr);
}

//==============================================================================
juce::File WavetableAudioProcessor::getProgramDirectory()
{
    auto dir = userResourceRoot().getChildFile ("Presets");

    if (! dir.isDirectory())
        dir.createDirectory();

    return dir;
}

juce::Array<juce::File> WavetableAudioProcessor::getFactoryProgramDirectories()
{
    return { systemResourceRoot().getChildFile ("Presets") };
}

juce::StringArray WavetableAudioProcessor::getWavetableNames() const
{
    juce::StringArray tables;
    for (auto& t : own_tables::getList())
        tables.add (t.name);

    return tables;
}

//==============================================================================
void WavetableAudioProcessor::setupModMatrix()
{
    modSrcPressure  = modMatrix.addPolyModSource ("mpep", "MPE Pressure", false);
    modSrcTimbre    = modMatrix.addPolyModSource ("mpet", "MPE Timbre", false);
    modSrcPitchbend = modMatrix.addPolyModSource ("mpebp", "MPE Pitch Bend", true);

    modScrPitchBend = modMatrix.addMonoModSource ("pb", "Pitch Bend", true);

    modSrcNote      = modMatrix.addPolyModSource ("note", "MIDI Note Number", false);
    modSrcVelocity  = modMatrix.addPolyModSource ("vel", "MIDI Velocity", false);

    for (int i = 0; i < Cfg::numLFOs; i++)
        modSrcMonoLFO.add (modMatrix.addMonoModSource (juce::String::formatted ("mlfo%d", i + 1), juce::String::formatted ("LFO %d (Mono)", i + 1), true));

    for (int i = 0; i < Cfg::numLFOs; i++)
        modSrcLFO.add (modMatrix.addPolyModSource (juce::String::formatted ("lfo%d", i + 1), juce::String::formatted ("LFO %d", i + 1), true));

    modSrcMonoStep = modMatrix.addMonoModSource ("mstep", "Step LFO (Mono)", true);
    modSrcStep     = modMatrix.addPolyModSource ("step", "Step LFO", true);
    modSrcFilter   = modMatrix.addPolyModSource ("fenv", "Filter Envelope", false);

    for (int i = 0; i < Cfg::numENVs; i++)
        modSrcEnv.add (modMatrix.addPolyModSource (juce::String::formatted ("env%d", i + 1), juce::String::formatted ("Envelope %d", i + 1), false));

    for (int i = 0; i <= 119; i++)
    {
        juce::String name = juce::MidiMessage::getControllerName (i);
        if (name.isEmpty())
            modSrcCC.add (modMatrix.addMonoModSource (juce::String::formatted ("cc%d", i), juce::String::formatted ("CC %d", i), false));
        else
            modSrcCC.add (modMatrix.addMonoModSource (juce::String::formatted ("cc%d", i), juce::String::formatted ("CC %d ", i) + name, false));
    }
    
    auto firstMonoParam = globalParams.mono;
    bool polyParam = true;
    for (auto pp : getPluginParameters())
    {
        if (pp == firstMonoParam)
            polyParam = false;

        if (! pp->isInternal() || pp == delayParams.delay)
            modMatrix.addParameter (pp, polyParam, getSmoothingTime (pp));
    }

    modMatrix.build();
}

bool WavetableAudioProcessor::isParamLocked (gin::Parameter* p)
{
    if (p == uiParams.activeMOD) return true;
    if (p == uiParams.activeLFO) return true;
    if (p == uiParams.activeENV) return true;

    return false;
}

float WavetableAudioProcessor::getSmoothingTime (gin::Parameter*)
{
    return 0.02f;
}

void WavetableAudioProcessor::reset()
{
    Processor::reset();

    resetEffects();

    for (auto& l : modLFOs)
        l.reset();

    modStepLFO.reset();

    // No key, pedal or bend is left
    turnOffAllVoices (false);
    for (int ch = 1; ch <= 16; ch++)
    {
        instrument.sustainPedal (ch, false);
        instrument.sostenutoPedal (ch, false);
        instrument.pitchbend (ch, juce::MPEValue::centreValue());
    }
    modMatrix.setMonoValue (modScrPitchBend, 0.0f);
}

void WavetableAudioProcessor::resetEffects()
{
    gate.reset();
    chorus.reset();
    stereoDelay.reset();
    reverb.reset();
	bitcrusher.reset();
	fireAmp.reset();
	grindAmp.reset();
}

void WavetableAudioProcessor::limitOutput (juce::AudioSampleBuffer& buffer)
{
    // Hosts may take 100 and more for a fault and play silence
    const auto limit = std::nextafter (100.0f, 0.0f);
    auto finite = true;
    for (int ch = 0; ch < buffer.getNumChannels(); ch++)
    {
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < buffer.getNumSamples(); i++)
        {
            finite = finite && std::isfinite (d[i]);
            d[i] = juce::jlimit (-limit, limit, d[i]);
        }
    }

    if (! finite)
    {
        // The delay, the reverb or a filter would keep it for ever
        buffer.clear();
        resetEffects();
        turnOffAllVoices (false);
    }
}

void WavetableAudioProcessor::prepareToPlay (double newSampleRate, int newSamplesPerBlock)
{
    Processor::prepareToPlay (newSampleRate, newSamplesPerBlock);

    setCurrentPlaybackSampleRate (newSampleRate);

    modMatrix.setSampleRate (newSampleRate);

    gate.setSampleRate (newSampleRate);
    chorus.setSampleRate (newSampleRate);
    stereoDelay.setSampleRate (newSampleRate);
    reverb.setSampleRate (float (newSampleRate));

    for (auto& l : modLFOs)
        l.setSampleRate (newSampleRate);

    modStepLFO.setSampleRate (newSampleRate);

    reloadWavetables();
    takeNewTables();
    analogTables.setSampleRate (newSampleRate);

    reset();
}

void WavetableAudioProcessor::releaseResources()
{
}

bool WavetableAudioProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    if (layout.inputBuses.size() != 0 || layout.outputBuses.size() != 1)
        return false;
    
    return layout.outputBuses[0].size() == 2;
}

void WavetableAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    if (buffer.getNumChannels() != 2)
    {
        buffer.clear();
        return;
    }

    takeNewTables();
    modMatrix.takeChanges();

	if (mtsClient)
		for (auto itr : midi)
			if (auto m = itr.getMessage(); m.isSysEx())
				MTS_ParseMIDIDataU (mtsClient, itr.data, itr.numBytes);

    if (presetLoaded.exchange (false) || lastMono != globalParams.mono->isOn())
    {
        lastMono = globalParams.mono->isOn();
        stereoDelay.reset();
        reverb.reset();
        turnOffAllVoices (false);
    }

    startBlock();
    setMPE (globalParams.mpe->isOn());
    setPitchBendRange (globalParams.pitchBend->getUserValueInt());

    playhead = getPlayHead();

    int pos = 0;
    int todo = buffer.getNumSamples();

    buffer.clear();

    setMono (lastMono);
    setLegato (globalParams.legato->isOn());
    setGlissando (globalParams.glideMode->getProcValue() == 1.0f);
    setPortamento (globalParams.glideMode->getProcValue() == 2.0f);
    setGlideRate (globalParams.glideRate->getProcValue());
    setNumVoices (int (globalParams.voices->getProcValue()));

    while (todo > 0)
    {
        int thisBlock = std::min (todo, 32);

        updateParams (thisBlock);

        renderNextBlock (buffer, midi, pos, thisBlock);

        auto bufferSlice = gin::sliceBuffer (buffer, pos, thisBlock);
        applyEffects (bufferSlice);

        modMatrix.finishBlock (thisBlock);

        pos += thisBlock;
        todo -= thisBlock;
    }

    playhead = nullptr;
    limitOutput (buffer);

    if (buffer.getNumSamples() <= scopeFifo.getFreeSpace() && buffer.getNumChannels() == scopeFifo.getNumChannels())
        scopeFifo.write (buffer);

    endBlock (buffer.getNumSamples());
    writeLive (buffer.getNumSamples());
}

// voices, cpu, position, formant and bend of both tables, the mono LFOs, the mono steps,
// then for each voice: amp, filter and envelopes (phase and level), LFOs, steps, cutoff, and last what the modulation matrix writes
static constexpr int liveHead = 2 + 3 * Cfg::numOSCs + Cfg::numLFOs + 1;
static constexpr int liveVoice = 2 * (2 + Cfg::numENVs) + Cfg::numLFOs + 2;

void WavetableAudioProcessor::writeLive (int numSamples)
{
    liveSamples += numSamples;
    if (liveSamples > int (gin::Processor::getSampleRate()) / 4)
    {
        liveSamples = 0;
        liveCpu = getCpuUsage();
    }

    if (! liveWanted.load())
        return;

    const juce::SpinLock::ScopedTryLockType sl (liveLock);
    if (! sl.isLocked())
        return;

    auto* d = liveValues.data();
    int n = 0, count = 0;
    WavetableVoice* first = nullptr;

    for (auto v : voices)
        if (auto sv = static_cast<WavetableVoice*> (v); sv->isActive() && ! sv->isFastKill() && ++count == 1)
            first = sv;

    d[n++] = float (count);
    d[n++] = float (liveCpu);

    for (int i = 0; i < Cfg::numOSCs; i++)
    {
        auto p = first != nullptr ? first->getLiveWTParams (i) : gin::WTOscillator::Params();
        d[n++] = p.position;
        d[n++] = p.formant;
        d[n++] = p.bend;
    }

    for (auto& l : modLFOs)
        d[n++] = l.getCurrentPhase();
    d[n++] = modStepLFO.getCurrentPhase();

    for (auto v : voices)
    {
        auto sv = static_cast<WavetableVoice*> (v);
        if (! sv->isActive() || sv->isFastKill())
            continue;

        auto add = [&] (std::pair<int, float> phase)
        {
            d[n++] = float (phase.first);
            d[n++] = phase.second;
        };

        add (sv->adsr.getCurrentPhase());
        add (sv->filterADSR.getCurrentPhase());
        for (auto& a : sv->modADSRs)
            add (a.getCurrentPhase());
        for (auto& l : sv->modLFOs)
            d[n++] = l.getCurrentPhase();
        d[n++] = sv->modStepLFO.getCurrentPhase();
        d[n++] = sv->getFilterCutoffNormalized();
    }

    numLive = n + modMatrix.writeLiveValues (d + n, maxLive - n);
    liveWanted = false;
}

bool WavetableAudioProcessor::readLive (std::vector<float>& dest)
{
    if (liveWanted.load())
        return false;

    {
        const juce::SpinLock::ScopedLockType sl (liveLock);
        dest.assign (liveValues.begin(), liveValues.begin() + numLive);
    }
    liveWanted = true;
    return ! dest.empty();
}

void WavetableAudioProcessor::showLive (const float* d, int num)
{
    live = {};
    modMatrix.remoteValues.clear();

    if (num < liveHead || ! (d[0] >= 0 && d[0] <= 64) || num < liveHead + int (d[0]) * liveVoice)
        return;

    int n = 0;
    live.voices = int (d[n++]);
    live.cpu = int (d[n++]);

    for (auto& p : live.wt)
    {
        p.position = d[n++];
        p.formant = d[n++];
        p.bend = d[n++];
    }

    for (auto& l : live.lfo)
        l.push_back (d[n++]);
    live.step.push_back (d[n++]);

    for (int v = 0; v < live.voices; v++)
    {
        auto next = [&]
        {
            n += 2;
            return std::pair<int, float> { int (d[n - 2]), d[n - 1] };
        };

        live.adsr.push_back (next());
        live.filter.push_back (next());
        for (auto& e : live.env)
            e.push_back (next());
        for (auto& l : live.lfo)
            l.push_back (d[n++]);
        live.step.push_back (d[n++]);
        live.cutoff.add (d[n++]);
    }

    while (n + 2 <= num)
    {
        auto index = int (d[n]), count = int (d[n + 1]);
        n += 2;
        if (count < 0 || count > num - n)
            break;
        modMatrix.remoteValues[index] = juce::Array<float> (d + n, count);
        n += count;
    }
}

juce::Array<float> WavetableAudioProcessor::getLiveFilterCutoff()
{
    return live.cutoff;
}

gin::WTOscillator::Params WavetableAudioProcessor::getLiveWTParams (int osc)
{
    if (live.voices > 0)
        return live.wt[osc];

    gin::WTOscillator::Params p;
    p.position  = oscParams[osc].pos->getUserValue() / 100.0f;
    p.formant   = oscParams[osc].formant->getUserValue();
    p.bend      = oscParams[osc].bend->getUserValue();
    return p;
}

void WavetableAudioProcessor::applyEffect (juce::AudioSampleBuffer& buffer, int fxId)
{
    // Apply gate
    if (fxId == fxGate && gateParams.enable->isOn())
        gate.process (buffer, noteOnIndex, noteOffIndex);

    // Apply Chorus
    if (fxId == fxChorus && chorusParams.enable->isOn())
        chorus.process (buffer);

    // Apply Distortion
    if (fxId == fxDistort && distortionParams.enable->isOn())
    {
        auto mode = fxParams.distMode->getUserValueInt();
        if (mode == 0)
        {
            auto clip = 1.0f / (2.0f * distortionVal);
            gin::Distortion::processBlock (buffer, distortionVal, -clip, clip);
        }
        else if (mode == 1)
        {
            bitcrusher.processReplacing ((float**)buffer.getArrayOfWritePointers(), (float**)buffer.getArrayOfWritePointers(), buffer.getNumSamples());
        }
        else if (mode == 2)
        {
            fireAmp.processReplacing ((float**)buffer.getArrayOfWritePointers(), (float**)buffer.getArrayOfWritePointers(), buffer.getNumSamples());
        }
        else if (mode == 3)
        {
            grindAmp.processReplacing ((float**)buffer.getArrayOfWritePointers(), (float**)buffer.getArrayOfWritePointers(), buffer.getNumSamples());
        }
    }

    // Apply Delay
    if (fxId == fxDelay && delayParams.enable->isOn())
    {
        if (delayParams.sync->isOn())
            stereoDelay.process (buffer);
        else
            stereoDelay.processSmoothed (buffer);
    }

    // Apply Reverb
    if (fxId == fxReverb && reverbParams.enable->isOn())
        reverb.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples ());
}

void WavetableAudioProcessor::applyEffects (juce::AudioSampleBuffer& buffer)
{
    // Each effect only once: a delay that hears itself a second time grows without end
    int done = 0;
    for (auto fx : { fxParams.fx1, fxParams.fx2, fxParams.fx3, fxParams.fx4, fxParams.fx5 })
        if (auto fxId = fx->getUserValueInt(); (std::exchange (done, done | (1 << fxId)) & (1 << fxId)) == 0)
            applyEffect (buffer, fxId);

    // Output gain
    outputGain.process (buffer);
}

void WavetableAudioProcessor::updateParams (int newBlockSize)
{
    // Update Mono LFOs
    for (int i = 0; i < Cfg::numLFOs; i++)
    {
        if (lfoParams[i].enable->isOn())
        {
            gin::LFO::Parameters params;

            float freq = 0;
            if (lfoParams[i].sync->getProcValue() > 0.0f)
                freq = 1.0f / gin::NoteDuration::getNoteDurations()[size_t (lfoParams[i].beat->getProcValue())].toSeconds (playhead);
            else
                freq = modMatrix.getValue (lfoParams[i].rate);

            params.waveShape = (gin::LFO::WaveShape) int (lfoParams[i].wave->getProcValue());
            params.frequency = freq;
            params.phase     = modMatrix.getValue (lfoParams[i].phase);
            params.offset    = modMatrix.getValue (lfoParams[i].offset);
            params.depth     = modMatrix.getValue (lfoParams[i].depth);
            params.delay     = 0;
            params.fade      = 0;

            modLFOs[i].setParameters (params);
            modLFOs[i].process (newBlockSize);

            modMatrix.setMonoValue (modSrcMonoLFO[i], modLFOs[i].getOutput());
        }
        else
        {
            modMatrix.setMonoValue (modSrcMonoLFO[i], 0);
        }
    }

    // Update Mono Step LFO
    if (stepLfoParams.enable->isOn())
    {
        float freq = 1.0f / gin::NoteDuration::getNoteDurations()[size_t (stepLfoParams.beat->getProcValue())].toSeconds (playhead);

        modStepLFO.setFreq (freq);

        int n = int (stepLfoParams.length->getProcValue());
        modStepLFO.setNumPoints (n);
        for (int i = n; --i >= 0;)
            modStepLFO.setPoint (i, stepLfoParams.level[i]->getProcValue());

        modStepLFO.process (newBlockSize);

        modMatrix.setMonoValue (modSrcMonoStep, modStepLFO.getOutput());
    }
    else
    {
        modMatrix.setMonoValue (modSrcMonoStep, 0);
    }

    // Update Gate
    if (gateParams.enable->isOn())
    {
        float freq = 1.0f / gin::NoteDuration::getNoteDurations()[size_t (gateParams.beat->getProcValue())].toSeconds (playhead);

        int n = int (gateParams.length->getProcValue());

        gate.setLength (n);

        for (int i = 0; i < n; i++)
            gate.setStep (i, gateParams.l[i]->isOn(), gateParams.r[i]->isOn());

        gate.setFrequency (freq);
        gate.setAttack (modMatrix.getValue (gateParams.attack));
        gate.setRelease (modMatrix.getValue (gateParams.release));
    }

    // Update Chorus
    if (chorusParams.enable->isOn())
    {
        chorus.setParams (modMatrix.getValue (chorusParams.delay),
                          modMatrix.getValue (chorusParams.rate),
                          modMatrix.getValue (chorusParams.depth),
                          modMatrix.getValue (chorusParams.width),
                          modMatrix.getValue (chorusParams.mix));
    }

    // Update Distortion
    if (distortionParams.enable->isOn())
    {
        auto mode = fxParams.distMode->getUserValueInt();
        if (mode == 0)
        {
            distortionVal = modMatrix.getValue (distortionParams.amount);
        }
        else if (mode == 1)
        {
            bitcrusher.setParameter (0, modMatrix.getValue (bitcrusherParams.rez));
            bitcrusher.setParameter (1, modMatrix.getValue (bitcrusherParams.rate));
            bitcrusher.setParameter (2, modMatrix.getValue (bitcrusherParams.hard));
            bitcrusher.setParameter (3, modMatrix.getValue (bitcrusherParams.mix));
        }
        else if (mode == 2)
        {
            fireAmp.setParameter (0, modMatrix.getValue (fireAmpParams.gain));
            fireAmp.setParameter (1, modMatrix.getValue (fireAmpParams.tone));
            fireAmp.setParameter (2, modMatrix.getValue (fireAmpParams.output));
            fireAmp.setParameter (3, modMatrix.getValue (fireAmpParams.mix));
        }
        else if (mode == 3)
        {
            grindAmp.setParameter (0, modMatrix.getValue (grindAmpParams.gain));
            grindAmp.setParameter (1, modMatrix.getValue (grindAmpParams.tone));
            grindAmp.setParameter (2, modMatrix.getValue (grindAmpParams.output));
            grindAmp.setParameter (3, modMatrix.getValue (grindAmpParams.mix));
        }
    }

    // Update Delay
    if (delayParams.enable->isOn())
    {
        if (delayParams.sync->isOn())
        {
            auto& duration = gin::NoteDuration::getNoteDurations()[(size_t)modMatrix.getValue (delayParams.beat)];
            delayParams.delay->setUserValueQuietly (duration.toSeconds (getPlayHead()));
            stereoDelay.setParams (delayParams.delay->getUserValue(),
                                   modMatrix.getValue (delayParams.mix),
                                   modMatrix.getValue (delayParams.fb),
                                   modMatrix.getValue (delayParams.cf));
        }
        else
        {
            delayParams.delay->setUserValueQuietly (modMatrix.getValue (delayParams.time));
            stereoDelay.setParams (modMatrix.getValue (delayParams.delay),
                                   modMatrix.getValue (delayParams.mix),
                                   modMatrix.getValue (delayParams.fb),
                                   modMatrix.getValue (delayParams.cf));
        }
    }

    // Update Reverb
    if (reverbParams.enable->isOn())
    {
        reverb.setSize (modMatrix.getValue (reverbParams.size));
        reverb.setDecay (modMatrix.getValue (reverbParams.decay));
        reverb.setLowpass (modMatrix.getValue (reverbParams.lowpass));
        reverb.setDamping (modMatrix.getValue (reverbParams.damping));
        reverb.setPredelay (modMatrix.getValue (reverbParams.predelay));
        reverb.setMix (modMatrix.getValue (reverbParams.mix));
    }

    // Output gain
    outputGain.setGain (modMatrix.getValue (globalParams.level));
}

int WavetableAudioProcessor::checkWavetable (const juce::MemoryBlock& wav, int size)
{
    if (wav.isEmpty() || wav.getSize() > maxWavetableBytes)
        return 0;

    if (size <= 0)
        size = gin::getWavetableSize (wav);

    if (size != 256 && size != 512 && size != 1024 && size != 2048)
        return 0;

    juce::WavAudioFormat format;
    auto reader = std::unique_ptr<juce::AudioFormatReader> (format.createReaderFor (new juce::MemoryInputStream (wav, false), true));
    return reader != nullptr && reader->lengthInSamples >= size && reader->numChannels > 0 ? size : 0;
}

bool WavetableAudioProcessor::loadWaveTable (gin::Wavetable& table, double sr, const juce::MemoryBlock& wav, int size)
{
    size = checkWavetable (wav, size);
    if (size == 0)
        return false;

    juce::WavAudioFormat format;
    auto reader = std::unique_ptr<juce::AudioFormatReader> (format.createReaderFor (new juce::MemoryInputStream (wav, false), true));

    // 256 waves are what other synths have, a longer file would only fill the memory
    int frames = int (std::min<juce::int64> (256, reader->lengthInSamples / size));

    juce::AudioSampleBuffer buf (1, frames * size);
    reader->read (&buf, 0, frames * size, 0, true, false);

    for (int i = 0; i < buf.getNumSamples(); i++)
        if (auto& s = buf.getWritePointer (0)[i]; ! std::isfinite (s) || std::abs (s) > 16.0f)
            s = 0.0f;

    return loadWavetables (table, sr, buf, juce::jlimit (8000.0, 384000.0, reader->sampleRate), size);
}

void WavetableAudioProcessor::handleMidiEvent (const juce::MidiMessage& m)
{
    gin::Synthesiser::handleMidiEvent (m);

    if (m.isAllSoundOff())
        turnOffAllVoices (false);

    if (m.isPitchWheel())
        modMatrix.setMonoValue (modScrPitchBend, float (m.getPitchWheelValue()) / 0x2000 - 1.0f);
}

void WavetableAudioProcessor::handleController ([[maybe_unused]] int ch, int num, int val)
{
	if (num >= 0 && num <= 119)
		modMatrix.setMonoValue (modSrcCC[num], val / 127.0f);
}

//==============================================================================
bool WavetableAudioProcessor::hasEditor() const
{
   #if GIN_HEADLESS
    return false;
   #else
    return true;
   #endif
}

juce::AudioProcessorEditor* WavetableAudioProcessor::createEditor()
{
   #if GIN_HEADLESS
    return nullptr;
   #else
    return new gin::ScaledPluginEditor (new WavetableAudioProcessorEditor (*this), state);
   #endif
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WavetableAudioProcessor();
}
