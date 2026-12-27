// Gin's gin_riffparser.cpp with changes for this port, see NOTES.md.
/*==============================================================================

 Copyright (c) 2018 - 2026 by Roland Rabien.
 For more information visit www.rabiensoftware.com

 ==============================================================================*/

namespace RIFFAtoms
{

struct RIFF
{
    uint32_t dwRIFF;
    uint32_t dwSize;
    uint32_t dwFourCC;
};

struct CHUNK
{
    uint32_t dwFourCC;
    uint32_t dwSize;
};

struct LIST
{
    uint32_t dwList;
    uint32_t dwSize;
    uint32_t dwFourCC;
};

static bool isTag (const void* a, const void* b)
{
    return std::memcmp (a, b, 4) == 0;
}

}

RIFFParser::RIFFParser (const juce::MemoryBlock& m, std::function<void (uint32_t, const uint8_t*, uint32_t)> callback)
    : onChunk (callback)
{
    parse (m.getData(), m.getSize());
}

void RIFFParser::parse (const void* data, size_t size)
{
    if (size < sizeof (RIFFAtoms::RIFF))
        return;

    auto d = (const uint8_t*)data;


    RIFFAtoms::RIFF riff;
    std::memcpy (&riff, d, sizeof (riff));

    d += sizeof (RIFFAtoms::RIFF);

    if (! RIFFAtoms::isTag (&riff.dwRIFF, "RIFF"))
        return;

    parseChunks (d, std::min (size - sizeof (RIFFAtoms::RIFF), size_t (riff.dwSize)), 0);
}

void RIFFParser::parseChunks (const uint8_t* d, size_t size, int depth)
{
    while (size >= sizeof (RIFFAtoms::CHUNK))
    {
        RIFFAtoms::CHUNK chunk;
        std::memcpy (&chunk, d, sizeof (chunk));
        d    += sizeof (chunk);
        size -= sizeof (chunk);

        const auto length = std::min (size, size_t (chunk.dwSize)); // the file may be shorter than it says

        if (! RIFFAtoms::isTag (&chunk.dwFourCC, "LIST"))
            onChunk (chunk.dwFourCC, d, uint32_t (length));
        else if (length >= 4 && depth < 8)
            parseChunks (d + 4, length - 4, depth + 1); // after the list's own type

        const auto step = std::min (size, length + (length & 1));
        d    += step;
        size -= step;
    }
}
