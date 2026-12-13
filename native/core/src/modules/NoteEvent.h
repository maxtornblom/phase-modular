// A note travelling over a note cable (NoteEvent in src/core/types.ts). Delivered synchronously, at
// schedule time, to the cabled modules' onNote (Engine.ts emitNote), so it lands in the same chunk.
#pragma once

namespace phase
{
struct NoteEvent
{
    double time = 0; // engine seconds
    double midi = 0;
    double vel = 0;
    double dur = 0;
    bool slide = false;
    bool accent = false;
};
} // namespace phase
