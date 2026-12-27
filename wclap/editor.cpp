/*
    Wavetable's editor as ui.wasm.

    The original editor runs on the original's processor, which never processes audio here. The kit's bridge carries the
    parameters and states, sync.h the rest: wavetables, the modulation matrix, values that are no parameters, what the voices do, and the user's presets.

    The exports at the end are called from webclap-ui.js.
*/

#include <emscripten.h>

#include <wclap_juce/editor.h>
#include <wclap_juce/editor_bridge.h>

#include "WebFonts.h"
#include "sync.h"

EM_JS (void, wclap_js_send, (const void* data, int size), {
    const host = Module["webclapHost"];
    if (host && host.send) host.send (HEAPU8.slice (data, data + size));
});

namespace
{
void sendToHost (const void* data, size_t size) { wclap_js_send (data, (int) size); }

struct App
{
    App() : matrixWatcher (processor.modMatrix)
    {
        processor.modMatrix.isRemote = true;
        processor.setRateAndBufferSizeDetails (44100.0, 512); // for the picture of the tables, nothing plays here
        processor.prepareToPlay (44100.0, 512);

        files.setShipped();
        bridge.onPluginFrame = [this] (juce::uint8 type, const juce::uint8* payload, size_t size) { receiveFrame (type, payload, size); };
        bridge.onRemoteState = [this]
        {
            processor.presetLoaded = false; // the module knows
            knownProgram = getProgramName();
            learnInternals ([] (int, float) {});
            knownMatrix = getMatrix();
            learnTables ([] (int) {});
        };
        bridge.onRemoteState();
        bridge.sendHello();
    }

    void createEditor()
    {
        if (auto instance = processor.state.getChildWithName ("instance"); instance.hasProperty ("editorScale"))
            if (const auto scale = (float) instance["editorScale"]; ! (scale >= 0.25f && scale <= 4.0f))
                instance.removeProperty ("editorScale", nullptr);

        editor.reset (processor.createEditorIfNeeded());
        editor->setTopLeftPosition (0, 0);
        lastWidth = editor->getWidth();
        lastHeight = editor->getHeight();
        juce::webclap::setDesktop (lastWidth, lastHeight, pixelRatio);

        editor->addToDesktop (0);
        editor->setVisible (true);
        bridge.sendResize (lastWidth, lastHeight);
    }

    void tick (double timeMs)
    {
        if (startTime < 0)
            startTime = timeMs;

        // Without an answer from the module after a second, it shows the defaults
        if (editor == nullptr && ((bridge.getSnapshotsReceived() > 0 && hasUserFiles) || timeMs - startTime > 1000.0))
            createEditor();

        // From the menu or the corner
        if (editor != nullptr && (editor->getWidth() != lastWidth || editor->getHeight() != lastHeight))
        {
            lastWidth = editor->getWidth();
            lastHeight = editor->getHeight();
            bridge.sendResize (lastWidth, lastHeight);

            const auto scale = (float) lastWidth / 943.0f;
            gin_sync::setEditorScale (processor, scale);
            bridge.sendPluginFrame (gin_sync::kScale, reinterpret_cast<const juce::uint8*> (&scale), sizeof (scale));
        }

        // The name of the chosen preset is in the state, but not a parameter
        if (const auto name = getProgramName(); name != knownProgram)
        {
            knownProgram = name;
            processor.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
        }

        bridge.flush();
        sendEdits();

        if (hasUserFiles && timeMs - lastFiles > 100.0)
        {
            lastFiles = timeMs;
            files.sendChanges ([this] (const std::vector<uint8_t>& payload) { bridge.sendPluginFrame (gin_sync::kFile, payload.data(), payload.size()); }, 4 << 20);
        }
    }

    juce::ScopedJuceInitialiser_GUI juce;
    WavetableAudioProcessor processor;
    juce::webclap::ProcessorBridge bridge { processor, sendToHost };
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    double pixelRatio = 1.0;

private:
    struct MatrixWatcher final : gin::ModMatrix::Listener
    {
        explicit MatrixWatcher (gin::ModMatrix& m) : matrix (m) { matrix.addListener (this); }
        ~MatrixWatcher() override { matrix.removeListener (this); }
        void modMatrixChanged() override { changed = true; }

        gin::ModMatrix& matrix;
        bool changed = false;
    };

    struct KnownTable
    {
        juce::String name;
        juce::MemoryBlock data;
        int size = -1;
    };

    void sendEdits()
    {
        learnInternals ([this] (int index, float value)
        {
            juce::MemoryOutputStream frame;
            frame.writeInt (index);
            frame.writeFloat (value);
            bridge.sendPluginFrame (gin_sync::kInternal, frame.getData(), frame.getDataSize());
        });

        if (std::exchange (matrixWatcher.changed, false))
            if (auto matrix = getMatrix(); matrix != knownMatrix)
            {
                knownMatrix = std::move (matrix);
                bridge.sendPluginFrame (gin_sync::kMatrix, knownMatrix.getData(), knownMatrix.getSize());
            }

        learnTables ([this] (int osc)
        {
            const auto& table = knownTables[osc];
            const auto name = table.name.toStdString();
            juce::MemoryOutputStream frame;
            frame.writeInt (osc);
            frame.writeInt (table.size);
            frame.writeInt ((int) name.size());
            frame.write (name.data(), name.size());
            frame.write (table.data.getData(), table.data.getSize());
            bridge.sendPluginFrame (gin_sync::kTable, frame.getData(), frame.getDataSize());
        });

        if (processor.presetLoaded.exchange (false))
            bridge.sendPluginFrame (gin_sync::kPanic, nullptr, 0);
    }

    template <typename OnChange>
    void learnInternals (OnChange onChange)
    {
        const auto& all = processor.getPluginParameters();
        knownInternals.resize ((size_t) all.size());
        for (int i = 0; i < all.size(); ++i)
            if (auto* p = all[i]; p->isInternal() && p != processor.delayParams.delay)
                if (const auto value = p->getUserValue(); std::exchange (knownInternals[(size_t) i], value) != value)
                    onChange (i, value);
    }

    template <typename OnChange>
    void learnTables (OnChange onChange)
    {
        for (int osc = 0; osc < Cfg::numOSCs; ++osc)
        {
            const auto name = (osc == 0 ? processor.osc1Table : processor.osc2Table).toString();
            const auto& data = osc == 0 ? processor.userTable1 : processor.userTable2;
            const auto size = osc == 0 ? processor.osc1Size : processor.osc2Size;
            auto& known = knownTables[osc];
            if (known.name == name && known.size == size && known.data == data)
                continue;
            known = { name, data, size };
            onChange (osc);
        }
    }

    juce::MemoryBlock getMatrix()
    {
        juce::ValueTree tree ("state");
        processor.modMatrix.updateState (tree);
        juce::MemoryOutputStream stream;
        tree.writeToStream (stream);
        return stream.getMemoryBlock();
    }

    juce::String getProgramName() { return processor.getProgramName (processor.getCurrentProgram()); }

    void receiveFrame (juce::uint8 type, const juce::uint8* payload, size_t size)
    {
        switch (type)
        {
            case gin_sync::kScope:
                if (const auto numSamples = (int) (size / sizeof (float) / 2); processor.scopeFifo.getFreeSpace() >= numSamples)
                {
                    values.resize ((size_t) numSamples * 2);
                    std::memcpy (values.data(), payload, values.size() * sizeof (float));
                    float* channels[] = { values.data(), values.data() + numSamples };
                    processor.scopeFifo.write (juce::AudioBuffer<float> (channels, 2, numSamples));
                }
                break;

            case gin_sync::kLive:
                values.resize (size / sizeof (float));
                std::memcpy (values.data(), payload, values.size() * sizeof (float));
                processor.showLive (values.data(), (int) values.size());
                break;

            case gin_sync::kFile: files.receive (payload, size); break;

            case gin_sync::kFilesDone:
                hasUserFiles = true;
                processor.forgetSettings();
                processor.loadAllPrograms();
                if (auto* scaled = dynamic_cast<gin::ScaledPluginEditor*> (editor.get()))
                    if (auto* e = dynamic_cast<gin::ProcessorEditor*> (scaled->editor.get()))
                        e->refreshProgramsList();
                break;

            default: break;
        }
    }

    wclap_juce::FileSync files { processor.getProgramDirectory().getParentDirectory() };
    juce::String knownProgram { getProgramName() };
    std::vector<float> values, knownInternals;
    juce::MemoryBlock knownMatrix;
    KnownTable knownTables[Cfg::numOSCs];
    MatrixWatcher matrixWatcher;
    int lastWidth = 0, lastHeight = 0;
    double startTime = -1.0, lastFiles = 0.0;
    bool hasUserFiles = false;
};

App* app = nullptr;
} // namespace

extern "C"
{
EMSCRIPTEN_KEEPALIVE void wclap_ui_set_screen (int width, int height)
{
    juce::webclap::setScreenSize (width, height);
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_init (double pixelRatio)
{
    if (app != nullptr)
        return 1;

    juce::webclap::registerFont (WebFonts::DejaVuSans_ttf, (size_t) WebFonts::DejaVuSans_ttfSize, true);
    juce::webclap::setDesktop (16, 16, pixelRatio);
    app = new App();
    app->pixelRatio = pixelRatio;
    return 1;
}

/** Returns the number of dirty rectangles to copy to the canvas. */
EMSCRIPTEN_KEEPALIVE int wclap_ui_frame (double timeMs)
{
    if (app == nullptr)
        return 0;

    const auto changed = juce::webclap::tick (timeMs);
    app->tick (timeMs);

    return changed ? (int) juce::webclap::getDirtyRects().size() : 0;
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_set_desktop (int width, int height, double pixelRatio)
{
    if (app != nullptr)
        app->pixelRatio = pixelRatio;

    juce::webclap::setDesktop (width, height, pixelRatio);
}

EMSCRIPTEN_KEEPALIVE const uint8_t* wclap_ui_framebuffer() { return juce::webclap::getFramebuffer(); }
EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_width()      { return juce::webclap::getFramebufferWidth(); }
EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_height()     { return juce::webclap::getFramebufferHeight(); }

/** x, y, width, height per rectangle, physical pixels. */
EMSCRIPTEN_KEEPALIVE const int* wclap_ui_dirty_rects()
{
    return reinterpret_cast<const int*> (juce::webclap::getDirtyRects().data());
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_mouse (int type, float x, float y, int buttons, int modifiers)
{
    juce::webclap::mouse ((juce::webclap::MouseEventType) type, x, y, buttons, modifiers);
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_wheel (float x, float y, float deltaX, float deltaY, int isSmooth, int modifiers)
{
    return juce::webclap::wheel (x, y, deltaX, deltaY, isSmooth != 0, modifiers) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_key (int isDown, int keyCode, int textCharacter, int modifiers)
{
    return juce::webclap::key (isDown != 0, keyCode, (juce::juce_wchar) textCharacter, modifiers) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_focus (int hasFocus) { juce::webclap::focus (hasFocus != 0); }

EMSCRIPTEN_KEEPALIVE void wclap_ui_clipboard (const char* utf8)
{
    juce::webclap::setClipboardText (juce::String::fromUTF8 (utf8));
}

/** A protocol frame from the DSP side (relayed by the host). */
EMSCRIPTEN_KEEPALIVE void wclap_ui_receive (const uint8_t* data, int size)
{
    if (app != nullptr)
        app->bridge.receive (data, (size_t) size);
}

/** Parameter list as JSON, for test hosts that have no DSP module to ask. Not part of the protocol. */
EMSCRIPTEN_KEEPALIVE const char* wclap_ui_describe()
{
    static std::string json;

    if (app == nullptr)
        return "[]";

    juce::Array<juce::var> list;

    for (auto* parameter : app->processor.getParameters())
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("id", (juce::int64) juce::webclap::ProcessorBridge::clapIdFor (*parameter));
        object->setProperty ("name", parameter->getName (64));
        object->setProperty ("value", parameter->getValue());
        object->setProperty ("text", parameter->getCurrentValueAsText());
        list.add (juce::var (object));
    }

    json = juce::JSON::toString (juce::var (list), true).toStdString();
    return json.c_str();
}

/** Display text for a normalised value, for the same test hosts. */
EMSCRIPTEN_KEEPALIVE const char* wclap_ui_value_text (uint32_t clapId, double value)
{
    static std::string text;

    if (app == nullptr)
        return "";

    if (auto* parameter = app->bridge.findParameter (clapId))
        text = parameter->getText ((float) value, 32).toStdString();
    else
        text.clear();

    return text.c_str();
}
}
