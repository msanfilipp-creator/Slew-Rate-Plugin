#pragma once

#include <juce_core/juce_core.h>
#include <vector>

// Lock-free single-producer (audio thread) / single-consumer (UI timer)
// queue of raw input and output samples (mono mid, base sample rate), so
// the display can zoom from seconds down to individual samples.
class VisFifo
{
public:
    static constexpr int size = 1 << 17;

    VisFifo() : bufIn ((size_t) size), bufOut ((size_t) size) {}

    // Audio thread. Drops whatever does not fit if the UI is not reading.
    void push (const float* in, const float* out, int n) noexcept
    {
        auto w = fifo.write (n);
        if (w.blockSize1 > 0)
        {
            std::copy (in,  in  + w.blockSize1, bufIn.begin()  + w.startIndex1);
            std::copy (out, out + w.blockSize1, bufOut.begin() + w.startIndex1);
        }
        if (w.blockSize2 > 0)
        {
            std::copy (in  + w.blockSize1, in  + w.blockSize1 + w.blockSize2, bufIn.begin()  + w.startIndex2);
            std::copy (out + w.blockSize1, out + w.blockSize1 + w.blockSize2, bufOut.begin() + w.startIndex2);
        }
    }

    // UI thread. fn (const float* in, const float* out, int n) is called once or twice.
    template <typename Fn>
    void pull (Fn&& fn)
    {
        auto r = fifo.read (fifo.getNumReady());
        if (r.blockSize1 > 0) fn (bufIn.data() + r.startIndex1, bufOut.data() + r.startIndex1, r.blockSize1);
        if (r.blockSize2 > 0) fn (bufIn.data() + r.startIndex2, bufOut.data() + r.startIndex2, r.blockSize2);
    }

private:
    juce::AbstractFifo fifo { size };
    std::vector<float> bufIn, bufOut;
};
