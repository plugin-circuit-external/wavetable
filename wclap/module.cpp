// Wavetable as module.wasm: the original's processor without its editor (GIN_HEADLESS), wrapped by circuit-forge's plugin.cpp.
// SynthPage is the module's end of sync.h.

#include <wclap_juce/plugin.h>

#include <clap/plugin-features.h>

#include "sync.h"

namespace
{
WavetableAudioProcessor& synth (juce::AudioProcessor& processor) { return static_cast<WavetableAudioProcessor&> (processor); }

struct SynthPage final : wclap_juce::PageExtension
{
    void opened() override
    {
        justOpened = true;
        files.forget();
        sendingFiles = true;
    }

    void receive (juce::AudioProcessor& processor, uint8_t type, const void* payload, size_t size) override
    {
        auto& proc = synth (processor);
        const auto* bytes = static_cast<const char*> (payload);

        switch (type)
        {
            case gin_sync::kFile: files.receive (payload, size); break;
            case gin_sync::kPanic: proc.presetLoaded = true; break;

            case gin_sync::kScale:
                if (float scale; size == sizeof (scale))
                {
                    std::memcpy (&scale, payload, sizeof (scale));
                    gin_sync::setEditorScale (proc, scale);
                    pageEditedState = true;
                }
                break;

            case gin_sync::kInternal:
                if (size == 8)
                {
                    uint32_t index;
                    float value;
                    std::memcpy (&index, bytes, 4);
                    std::memcpy (&value, bytes + 4, 4);
                    const auto& all = proc.getPluginParameters();
                    if (index < (uint32_t) all.size() && all[(int) index]->isInternal() && std::isfinite (value))
                    {
                        all[(int) index]->setUserValue (value);
                        pageEditedState = true;
                    }
                }
                break;

            case gin_sync::kMatrix:
                if (const auto tree = juce::ValueTree::readFromData (payload, size); tree.isValid())
                {
                    proc.modMatrix.stateUpdated (tree);
                    pageEditedState = true;
                }
                break;

            case gin_sync::kTable:
                if (size >= gin_sync::tableHead)
                {
                    uint32_t osc, length;
                    int32_t waveSize;
                    std::memcpy (&osc, bytes, 4);
                    std::memcpy (&waveSize, bytes + 4, 4);
                    std::memcpy (&length, bytes + 8, 4);
                    if (osc >= (uint32_t) Cfg::numOSCs || length > size - gin_sync::tableHead)
                        break;

                    const auto name = juce::String::fromUTF8 (bytes + gin_sync::tableHead, (int) length);
                    const auto start = gin_sync::tableHead + length;
                    if (size == start)
                        proc.setFactoryWavetable ((int) osc, name);
                    else
                        proc.setUserWavetable ((int) osc, name, { bytes + start, size - start }, waveSize);
                    pageEditedState = true;
                }
                break;

            default: break;
        }
    }

    void update (juce::AudioProcessor& processor, const Sender& send) override
    {
        if (sendingFiles && files.sendChanges ([&] (const std::vector<uint8_t>& payload) { send (gin_sync::kFile, payload.data(), payload.size()); }, 1 << 20))
        {
            sendingFiles = false;
            send (gin_sync::kFilesDone, nullptr, 0);
        }

        auto& proc = synth (processor);
        auto& fifo = proc.scopeFifo;
        if (std::exchange (justOpened, false))
            fifo.pop (fifo.getNumReady()); // from before the page was there

        if (const auto numSamples = std::min (fifo.getNumReady(), gin_sync::maxScopeSamples); numSamples > 0)
        {
            values.resize ((size_t) numSamples * 2);
            float* channels[] = { values.data(), values.data() + numSamples };
            juce::AudioBuffer<float> buffer (channels, 2, numSamples);
            fifo.read (buffer);
            send (gin_sync::kScope, values.data(), values.size() * sizeof (float));
        }

        if (proc.readLive (values))
            send (gin_sync::kLive, values.data(), values.size() * sizeof (float));
    }

    void runMainThread (juce::AudioProcessor& processor) override { synth (processor).freeOldTables(); }
    bool needsMainThread (juce::AudioProcessor& processor) const noexcept override { return synth (processor).hasOldTables(); }

private:
    bool justOpened = false, sendingFiles = false;
    std::vector<float> values;
    wclap_juce::FileSync files { juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SocaLabs/Wavetable") };
};
} // namespace

std::unique_ptr<wclap_juce::PageExtension> wclap_juce::createPageExtension() { return std::make_unique<SynthPage>(); }

const wclap_juce::PluginInfo& wclap_juce::getPluginInfo()
{
    // Id and features as in the original's own CLAP
    static const char* const features[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, nullptr };

    static const PluginInfo info {
        "com.socalabs.wavetable",
        "Wavetable",
        "SocaLabs",
        "https://socalabs.com/",
        JucePlugin_VersionString,
        "Wavetable synthesizer with a modulation matrix",
        features,
        "/ui/index.html",
        943,
        671
    };

    return info;
}
