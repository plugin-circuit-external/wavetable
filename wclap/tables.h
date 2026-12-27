/*
    The factory wavetables of this port. All are computed here. The original's come from other people's collections without a licence
    and are left out.
*/

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <vector>

namespace own_tables
{
constexpr int frameSize = 2048, numFrames = 64;

struct Info
{
    const char* category;
    const char* name;
};

/** Sorted by category. */
const std::vector<Info>& getList();

/** 64 waves of 2048 samples one after the other, false if there is no such table. */
bool render (const juce::String& name, juce::AudioBuffer<float>&);
} // namespace own_tables
