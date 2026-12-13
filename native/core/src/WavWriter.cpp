#include "phase/WavWriter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace phase
{
namespace
{
void put16(std::vector<uint8_t>& b, size_t o, uint16_t v)
{
    b[o] = (uint8_t) (v & 0xff);
    b[o + 1] = (uint8_t) (v >> 8);
}
void put32(std::vector<uint8_t>& b, size_t o, uint32_t v)
{
    for (int i = 0; i < 4; ++i) b[o + (size_t) i] = (uint8_t) (v >> (8 * i));
}
void tag(std::vector<uint8_t>& b, size_t o, const char* s)
{
    for (int i = 0; i < 4; ++i) b[o + (size_t) i] = (uint8_t) s[i];
}
} // namespace

std::vector<uint8_t> encodeWav16(const std::vector<const float*>& channels, size_t frames, int sampleRate)
{
    const auto numCh = (uint32_t) channels.size();
    const uint32_t dataSize = (uint32_t) (frames * numCh * 2);
    std::vector<uint8_t> b(44 + (size_t) dataSize);
    tag(b, 0, "RIFF");
    put32(b, 4, 36 + dataSize);
    tag(b, 8, "WAVE");
    tag(b, 12, "fmt ");
    put32(b, 16, 16);
    put16(b, 20, 1);
    put16(b, 22, (uint16_t) numCh);
    put32(b, 24, (uint32_t) sampleRate);
    put32(b, 28, (uint32_t) sampleRate * numCh * 2);
    put16(b, 32, (uint16_t) (numCh * 2));
    put16(b, 34, 16);
    tag(b, 36, "data");
    put32(b, 40, dataSize);
    size_t o = 44;
    for (size_t i = 0; i < frames; ++i)
        for (uint32_t c = 0; c < numCh; ++c)
        {
            float s = channels[c][i];
            s = std::isnan(s) ? 0.0f : std::clamp(s, -1.0f, 1.0f);
            const auto v = (int16_t) (s < 0 ? (double) s * 0x8000 : (double) s * 0x7fff); // truncates like setInt16
            put16(b, o, (uint16_t) v);
            o += 2;
        }
    return b;
}

bool writeWav16(const std::string& path, const std::vector<float>& left, const std::vector<float>& right, int sampleRate)
{
    const size_t frames = std::min(left.size(), right.size());
    const auto bytes = encodeWav16({ left.data(), right.data() }, frames, sampleRate);
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    return std::fclose(f) == 0 && ok;
}
} // namespace phase
