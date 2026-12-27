/*
    What the editor (ui.wasm) and the engine (module.wasm) exchange beside parameters and whole states. Both sides hold a complete
    processor. The editor's never plays: it is what the editor edits and reads.

        scope     module -> UI   samples of the output for the oscilloscope: all of the left, then all of the right channel, floats
        live      module -> UI   what the playing voices do, floats, see WavetableAudioProcessor::writeLive
        file      both           a file of the user's folder (presets and settings), see wclap_juce/file_sync.h
        filesDone module -> UI   all of the user's files were sent
        internal  UI -> module   a value that isn't a parameter of the host: u32 index, f32 value
        matrix    UI -> module   the modulation matrix as a ValueTree
        table     UI -> module   another wavetable: u32 oscillator, i32 size of a wave, u32 length of the name, the name in UTF-8, the wav
                                 file (empty for one of ours)
        panic     UI -> module   ends all sound
        scale     UI -> module   the size of the editor, f32, 1 for 100 %, part of the state
*/

#pragma once

#include "PluginProcessor.h"

#include <wclap_juce/file_sync.h>
#include <wclap_juce/protocol.h>

namespace gin_sync
{
enum Frame : uint8_t
{
    kScope = juce::webclap::protocol::firstPluginType,
    kLive,
    kFile,
    kFilesDone,
    kInternal,
    kMatrix,
    kTable,
    kPanic,
    kScale
};

/** Of one frame and channel. The rest waits for the next one. */
constexpr int maxScopeSamples = 8192;

/** The oscillator, a wave's size and the length of the name. */
constexpr size_t tableHead = 12;

/** The editor's size is in the state. The editor would take any number from there. */
inline void setEditorScale (WavetableAudioProcessor& processor, float scale)
{
    if (std::isfinite (scale) && scale >= 0.25f && scale <= 4.0f)
        processor.state.getOrCreateChildWithName ("instance", nullptr).setProperty ("editorScale", scale, nullptr);
}
} // namespace gin_sync
