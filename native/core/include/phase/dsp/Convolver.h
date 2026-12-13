// Zero-latency, block-size-independent convolution for long impulse responses (ConvolverNode stand-in).
// Non-uniformly partitioned, three tiers:
//   head  taps [0, 128)          direct FIR per sample
//   mid   taps [128, 8192)       uniformly partitioned overlap-save FFT, block 128; a block's result is
//                                computed when the block fills and is due exactly then (no latency)
//   tail  taps [8192, end)       uniformly partitioned overlap-save FFT, block 4096; the result is due two
//                                blocks after its input, so the partition MACs are spread evenly over the
//                                32 sub-blocks of the following block (no 4096-block CPU spike except the
//                                two 8192-point FFTs)
// Every tier runs on the convolver's own sample counter, so the output does not depend on how the caller
// slices its render calls. ConvolverIR is built on the message thread (allocates); process() is real-time
// safe. A tier whose input has been silent for longer than its span skips its FFT work (exact: all zero).
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>
#include <memory>
#include <numbers>
#include <vector>

namespace phase::dsp
{
/** In-place iterative radix-2 complex FFT of fixed power-of-two size (tables built in the constructor). */
class FFT
{
public:
    explicit FFT(int size) : n(size), rev((size_t) size), tw((size_t) size / 2)
    {
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b) r |= ((i >> b) & 1) << (bits - 1 - b);
            rev[(size_t) i] = r;
        }
        for (int k = 0; k < n / 2; ++k)
            tw[(size_t) k] = std::polar(1.0f, (float) (-2 * std::numbers::pi * k / n));
    }
    int size() const noexcept { return n; }

    /** Forward (e^-i) transform, or the unscaled inverse when `inverse`. */
    void transform(std::complex<float>* x, bool inverse) const noexcept
    {
        for (int i = 0; i < n; ++i)
            if (i < rev[(size_t) i]) std::swap(x[i], x[rev[(size_t) i]]);
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len / 2, step = n / len;
            for (int s = 0; s < n; s += len)
                for (int k = 0; k < half; ++k)
                {
                    std::complex<float> w = tw[(size_t) (k * step)];
                    if (inverse) w = std::conj(w);
                    const std::complex<float> a = x[s + k], b = x[s + k + half] * w;
                    x[s + k] = a + b;
                    x[s + k + half] = a - b;
                }
        }
    }

private:
    int n;
    std::vector<int> rev;
    std::vector<std::complex<float>> tw;
};

/** Spectra of one uniformly partitioned IR segment (taps [offset, offset + parts*B)). */
struct ConvSegmentIR
{
    int B = 0, bins = 0, stride = 0, parts = 0;
    std::vector<float> re, im; // parts * stride
    std::unique_ptr<FFT> fft;

    void build(const std::vector<float>& h, int block, size_t offset, size_t end)
    {
        B = block;
        bins = B + 1;
        stride = (bins + 7) / 8 * 8;
        fft = std::make_unique<FFT>(2 * B);
        end = std::min(end, h.size());
        parts = end > offset ? (int) ((end - offset + (size_t) B - 1) / (size_t) B) : 0;
        re.assign((size_t) parts * (size_t) stride, 0.0f);
        im.assign((size_t) parts * (size_t) stride, 0.0f);
        std::vector<std::complex<float>> buf((size_t) (2 * B));
        for (int j = 0; j < parts; ++j)
        {
            std::fill(buf.begin(), buf.end(), std::complex<float> {});
            for (int i = 0; i < B; ++i)
            {
                const size_t idx = offset + (size_t) j * (size_t) B + (size_t) i;
                if (idx < end) buf[(size_t) i] = h[idx];
            }
            fft->transform(buf.data(), false);
            for (int k = 0; k < bins; ++k)
            {
                re[(size_t) j * (size_t) stride + (size_t) k] = buf[(size_t) k].real();
                im[(size_t) j * (size_t) stride + (size_t) k] = buf[(size_t) k].imag();
            }
        }
    }
};

/** Immutable, shareable IR. */
struct ConvolverIR
{
    static constexpr int kHead = 128;      // direct FIR taps == engine sub-block
    static constexpr int kTailB = 4096;    // tail partition size
    static constexpr int kTailOffset = 2 * kTailB;
    std::vector<float> headRev; // h[kHead-1 .. 0] (reversed for the FIR)
    ConvSegmentIR mid, tail;

    static std::shared_ptr<const ConvolverIR> make(const std::vector<float>& h)
    {
        auto ir = std::make_shared<ConvolverIR>();
        ir->headRev.assign(kHead, 0.0f);
        for (int i = 0; i < kHead && i < (int) h.size(); ++i) ir->headRev[(size_t) (kHead - 1 - i)] = h[(size_t) i];
        ir->mid.build(h, kHead, kHead, kTailOffset);
        ir->tail.build(h, kTailB, kTailOffset, h.size());
        return ir;
    }
};

/**
 * Overlap-save stage for one segment. Sync stages (offset == B) produce a block's output the moment it
 * fills; spread stages (offset == 2B) accumulate over the next block and publish at its end.
 */
class ConvSegment
{
public:
    void init(const ConvSegmentIR* s, bool spreadWork)
    {
        seg = s;
        spread = spreadWork;
        const size_t B = (size_t) s->B, st = (size_t) s->stride;
        xre.assign((size_t) s->parts * st, 0.0f);
        xim.assign((size_t) s->parts * st, 0.0f);
        accR.assign(st, 0.0f);
        accI.assign(st, 0.0f);
        ola.assign(2 * B, 0.0f);
        out.assign(B, 0.0f);
        fbuf.assign(2 * B, {});
        pos = slot = nextPart = 0;
        silent = 1 << 30;
        loud = pending = false;
    }

    /** Push one input sample; returns this segment's output for the same sample. */
    float process(float x) noexcept
    {
        if (!seg || seg->parts == 0) return 0;
        const float y = out[(size_t) pos];
        ola[(size_t) (seg->B + pos)] = x;
        loud |= x != 0.0f;
        ++pos;
        if (spread && pending && pos % 128 == 0) work((seg->parts * (pos / 128) + seg->B / 128 - 1) / (seg->B / 128));
        if (pos == seg->B)
        {
            pos = 0;
            blockDone();
        }
        return y;
    }

private:
    void work(int upto) noexcept
    {
        const int P = seg->parts, st = seg->stride;
        upto = std::min(upto, P);
        float* __restrict ar = accR.data();
        float* __restrict ai = accI.data();
        for (; nextPart < upto; ++nextPart)
        {
            const int j = nextPart;
            const int s = (slot - j + P) % P;
            const float* __restrict xr = xre.data() + (size_t) s * (size_t) st;
            const float* __restrict xi = xim.data() + (size_t) s * (size_t) st;
            const float* __restrict hr = seg->re.data() + (size_t) j * (size_t) st;
            const float* __restrict hi = seg->im.data() + (size_t) j * (size_t) st;
            for (int k = 0; k < st; ++k)
            {
                ar[k] += xr[k] * hr[k] - xi[k] * hi[k];
                ai[k] += xr[k] * hi[k] + xi[k] * hr[k];
            }
        }
    }

    void finish() noexcept
    {
        work(seg->parts);
        const int B = seg->B, N = 2 * B;
        for (int k = 0; k < seg->bins; ++k) fbuf[(size_t) k] = { accR[(size_t) k], accI[(size_t) k] };
        for (int k = seg->bins; k < N; ++k) fbuf[(size_t) k] = std::conj(fbuf[(size_t) (N - k)]);
        seg->fft->transform(fbuf.data(), true);
        const float scale = 1.0f / (float) N;
        for (int i = 0; i < B; ++i) out[(size_t) i] = fbuf[(size_t) (B + i)].real() * scale; // last half valid
        pending = false;
    }

    void blockDone() noexcept
    {
        const int B = seg->B, P = seg->parts;
        if (pending) finish(); // spread: the previous block's result is due now
        silent = loud ? 0 : std::min(silent + 1, 1 << 30);
        loud = false;
        if (silent > P + 2) // every FDL slot, the overlap half and the accumulator are exactly zero
        {
            std::fill(out.begin(), out.end(), 0.0f);
            std::memmove(ola.data(), ola.data() + B, sizeof(float) * (size_t) B);
            return;
        }
        for (int i = 0; i < 2 * B; ++i) fbuf[(size_t) i] = ola[(size_t) i];
        std::memmove(ola.data(), ola.data() + B, sizeof(float) * (size_t) B);
        seg->fft->transform(fbuf.data(), false);
        slot = slot + 1 == P ? 0 : slot + 1;
        float* sr = xre.data() + (size_t) slot * (size_t) seg->stride;
        float* si = xim.data() + (size_t) slot * (size_t) seg->stride;
        for (int k = 0; k < seg->bins; ++k)
        {
            sr[k] = fbuf[(size_t) k].real();
            si[k] = fbuf[(size_t) k].imag();
        }
        std::fill(accR.begin(), accR.end(), 0.0f);
        std::fill(accI.begin(), accI.end(), 0.0f);
        nextPart = 0;
        pending = true;
        if (!spread) finish();
    }

    const ConvSegmentIR* seg = nullptr;
    bool spread = false;
    std::vector<float> xre, xim, accR, accI, ola, out;
    std::vector<std::complex<float>> fbuf;
    int pos = 0, slot = 0, nextPart = 0, silent = 1 << 30;
    bool loud = false, pending = false;
};

class ConvolverState
{
public:
    static constexpr int kHead = ConvolverIR::kHead;

    /** Message thread (allocates): attach an IR and clear all history. */
    void setIR(std::shared_ptr<const ConvolverIR> h)
    {
        ir = std::move(h);
        std::memset(hist, 0, sizeof hist);
        pos = 0;
        if (!ir) return;
        mid.init(&ir->mid, false);
        tail.init(&ir->tail, true);
    }

    float process(float x) noexcept
    {
        if (!ir) return 0;
        // direct head: hist[pos+1 .. pos+kHead] holds the last kHead inputs, oldest first
        hist[pos] = hist[pos + kHead] = x;
        const float* win = hist + pos + 1;
        const float* hr = ir->headRev.data();
        float y = 0;
        for (int m = 0; m < kHead; ++m) y += hr[m] * win[m];
        pos = pos + 1 == kHead ? 0 : pos + 1;
        return y + mid.process(x) + tail.process(x);
    }

    int partitions() const noexcept { return ir ? ir->mid.parts + ir->tail.parts : 0; }

private:
    std::shared_ptr<const ConvolverIR> ir;
    float hist[2 * kHead] {};
    int pos = 0;
    ConvSegment mid, tail;
};
} // namespace phase::dsp
