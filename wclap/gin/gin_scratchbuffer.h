// In place of Gin's gin_scratchbuffer.h, whose buffers come from a pool with a lock.
#pragma once

/** A buffer for the time of a function. Up to 2 channels of 64 samples it takes no memory from the heap. */
class ScratchBuffer : public juce::AudioSampleBuffer
{
public:
    ScratchBuffer (int numChannels, int numSamples)
    {
        if (numChannels <= 2 && numSamples <= 64)
        {
            float* channels[] = { data[0], data[1] };
            setDataToReferTo (channels, numChannels, numSamples);
        }
        else
        {
            setSize (numChannels, numSamples);
        }
        clear();
    }

    ScratchBuffer (const juce::AudioSampleBuffer& other) : ScratchBuffer (other.getNumChannels(), other.getNumSamples())
    {
        for (int i = 0; i < getNumChannels(); i++)
            copyFrom (i, 0, other, i, 0, getNumSamples());
    }

    ScratchBuffer (const ScratchBuffer& other) : ScratchBuffer (static_cast<const juce::AudioSampleBuffer&> (other)) {}
    ScratchBuffer& operator= (const ScratchBuffer&) = delete;

private:
    float data[2][64];
};
