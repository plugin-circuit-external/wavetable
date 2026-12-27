// In place of the MTS-ESP client, which loads a library of the system to learn tunings. There is none here: nothing is retuned.
#pragma once

struct MTSClient;

inline MTSClient* MTS_RegisterClient() { return nullptr; }
inline void MTS_DeregisterClient (MTSClient*) {}
inline void MTS_ParseMIDIDataU (MTSClient*, const unsigned char*, int) {}
inline double MTS_RetuningInSemitones (MTSClient*, char, char) { return 0.0; }
