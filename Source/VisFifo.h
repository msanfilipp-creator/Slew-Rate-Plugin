#pragma once

#include <juce_core/juce_core.h>
#include <array>

// One column of the scrolling waveform behind the curve display.
struct VisColumn
{
    float inMin = 0.0f, inMax = 0.0f, outMin = 0.0f, outMax = 0.0f;
};

// Lock-free single-producer (audio thread) / single-consumer (UI timer) queue.
class VisFifo
{
public:
    void push (const VisColumn& c) noexcept
    {
        auto w = fifo.write (1);
        if (w.blockSize1 > 0)       data[(size_t) w.startIndex1] = c;
        else if (w.blockSize2 > 0)  data[(size_t) w.startIndex2] = c;
    }

    template <typename Fn>
    void pull (Fn&& fn)
    {
        auto r = fifo.read (fifo.getNumReady());
        r.forEach ([&] (int i) { fn (data[(size_t) i]); });
    }

private:
    static constexpr int size = 4096;
    juce::AbstractFifo fifo { size };
    std::array<VisColumn, size> data {};
};
