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
        push(x, nullptr);
        return y;
    }

    /** Same input for two responses of one shape: this segment keeps the input's spectra and the position, `right` only
     *  its own accumulator and output. One forward and one inverse FFT serve both. Adds to l and r. */
    void processPair(ConvSegment& right, float x, float& l, float& r) noexcept
    {
        if (!seg || seg->parts == 0) return;
        l += out[(size_t) pos];
        r += right.out[(size_t) pos];
        push(x, &right);
    }

    bool sameShape(const ConvSegment& o) const noexcept { return seg && o.seg && seg->B == o.seg->B && seg->parts == o.seg->parts; }

private:
    void push(float x, ConvSegment* right) noexcept
    {
        ola[(size_t) (seg->B + pos)] = x;
        loud |= x != 0.0f;
        ++pos;
        if (spread && pending && pos % 128 == 0) work((seg->parts * (pos / 128) + seg->B / 128 - 1) / (seg->B / 128), right);
        if (pos == seg->B)
        {
            pos = 0;
            blockDone(right);
        }
    }

    /** One partition into this segment's accumulator: input spectrum (xr, xi) times response j. */
    void addPart(const float* __restrict xr, const float* __restrict xi, int j) noexcept
    {
        const int st = seg->stride;
        float* __restrict ar = accR.data();
        float* __restrict ai = accI.data();
        const float* __restrict hr = seg->re.data() + (size_t) j * (size_t) st;
        const float* __restrict hi = seg->im.data() + (size_t) j * (size_t) st;
        for (int k = 0; k < st; ++k)
        {
            ar[k] += xr[k] * hr[k] - xi[k] * hi[k];
            ai[k] += xr[k] * hi[k] + xi[k] * hr[k];
        }
    }

    void work(int upto, ConvSegment* right) noexcept
    {
        const int P = seg->parts, st = seg->stride;
        upto = std::min(upto, P);
        for (; nextPart < upto; ++nextPart)
        {
            const int j = nextPart;
            const int s = (slot - j + P) % P;
            const float* xr = xre.data() + (size_t) s * (size_t) st;
            const float* xi = xim.data() + (size_t) s * (size_t) st;
            addPart(xr, xi, j);
            if (right) right->addPart(xr, xi, j);
        }
    }

    void finish(ConvSegment* right) noexcept
    {
        work(seg->parts, right);
        const int B = seg->B, N = 2 * B;
        if (right) // both outputs are real: left + i * right comes out of one inverse transform
        {
            for (int k = 0; k <= B; ++k)
            {
                const float lr = accR[(size_t) k], li = accI[(size_t) k], rr = right->accR[(size_t) k], ri = right->accI[(size_t) k];
                fbuf[(size_t) k] = { lr - ri, li + rr };
                if (k > 0 && k < B) fbuf[(size_t) (N - k)] = { lr + ri, rr - li };
            }
            seg->fft->transform(fbuf.data(), true);
            const float scale = 1.0f / (float) N;
            for (int i = 0; i < B; ++i)
            {
                out[(size_t) i] = fbuf[(size_t) (B + i)].real() * scale;
                right->out[(size_t) i] = fbuf[(size_t) (B + i)].imag() * scale;
            }
            pending = false;
            return;
        }
        for (int k = 0; k < seg->bins; ++k) fbuf[(size_t) k] = { accR[(size_t) k], accI[(size_t) k] };
        for (int k = seg->bins; k < N; ++k) fbuf[(size_t) k] = std::conj(fbuf[(size_t) (N - k)]);
        seg->fft->transform(fbuf.data(), true);
        const float scale = 1.0f / (float) N;
        for (int i = 0; i < B; ++i) out[(size_t) i] = fbuf[(size_t) (B + i)].real() * scale; // last half valid
        pending = false;
    }

    void blockDone(ConvSegment* right) noexcept
    {
        const int B = seg->B, P = seg->parts;
        if (pending) finish(right); // spread: the previous block's result is due now
        silent = loud ? 0 : std::min(silent + 1, 1 << 30);
        loud = false;
        if (silent > P + 2) // every FDL slot, the overlap half and the accumulator are exactly zero
        {
            std::fill(out.begin(), out.end(), 0.0f);
            if (right) std::fill(right->out.begin(), right->out.end(), 0.0f);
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
        if (right)
        {
            std::fill(right->accR.begin(), right->accR.end(), 0.0f);
            std::fill(right->accI.begin(), right->accI.end(), 0.0f);
        }
        nextPart = 0;
        pending = true;
        if (!spread) finish(right);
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
        const float y = head(ir->headRev.data(), push(x));
        return y + mid.process(x) + tail.process(x);
    }

    /** Whether processPair may be used for these two (responses of the same length). */
    bool pairsWith(const ConvolverState& right) const noexcept { return ir && right.ir && mid.sameShape(right.mid) && tail.sameShape(right.tail); }

    /** One input through this response and `right`'s, for much less than two process() calls. The input's history is
     *  kept here only: a pair is always run as a pair (setIR on both starts it afresh). */
    void processPair(ConvolverState& right, float x, float& l, float& r) noexcept
    {
        const float* win = push(x);
        l = head(ir->headRev.data(), win);
        r = head(right.ir->headRev.data(), win);
        mid.processPair(right.mid, x, l, r);
        tail.processPair(right.tail, x, l, r);
    }

    int partitions() const noexcept { return ir ? ir->mid.parts + ir->tail.parts : 0; }

private:
    /** Direct head: returns the last kHead inputs, oldest first. */
    const float* push(float x) noexcept
    {
        hist[pos] = hist[pos + kHead] = x;
        const float* win = hist + pos + 1;
        pos = pos + 1 == kHead ? 0 : pos + 1;
        return win;
    }
    /** Eight sums side by side: the compiler may not reorder one float sum, so a single one would run a tap at a time. */
    static float head(const float* h, const float* win) noexcept
    {
        static_assert(kHead % 8 == 0);
        float s[8] {};
        for (int m = 0; m < kHead; m += 8)
            for (int j = 0; j < 8; ++j) s[j] += h[m + j] * win[m + j];
        return ((s[0] + s[4]) + (s[1] + s[5])) + ((s[2] + s[6]) + (s[3] + s[7]));
    }

    std::shared_ptr<const ConvolverIR> ir;
    float hist[2 * kHead] {};
    int pos = 0;
    ConvSegment mid, tail;
};
} // namespace phase::dsp
