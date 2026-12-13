// 16-bit PCM WAV encoder, byte-compatible with src/engine/wav.ts encodeWav (interleaved, clamped,
// negative * 0x8000, positive * 0x7fff, truncated). Not real-time.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace phase
{
std::vector<uint8_t> encodeWav16(const std::vector<const float*>& channels, size_t frames, int sampleRate);
bool writeWav16(const std::string& path, const std::vector<float>& left, const std::vector<float>& right, int sampleRate);
} // namespace phase
