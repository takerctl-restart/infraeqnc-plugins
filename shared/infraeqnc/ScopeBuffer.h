// Output samples handed from the audio thread to a scope on the message thread.
#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <vector>

namespace ix
{
// Single writer (audio thread), single reader (message thread). Torn frames only affect what is drawn.
class ScopeBuffer
{
public:
    static constexpr int size = 4096;

    void push (float l, float r) noexcept
    {
        const int w = write.load (std::memory_order_relaxed);
        left[(size_t) w].store (l, std::memory_order_relaxed);
        right[(size_t) w].store (r, std::memory_order_relaxed);
        write.store ((w + 1) & (size - 1), std::memory_order_release);
    }

    // Copies the latest n pairs, oldest first.
    void read (std::vector<float>& l, std::vector<float>& r, int n) const
    {
        n = juce::jlimit (0, size, n);
        l.resize ((size_t) n);
        r.resize ((size_t) n);
        const int end = write.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i)
        {
            const auto k = (size_t) ((end - n + i + size) & (size - 1));
            l[(size_t) i] = left[k].load (std::memory_order_relaxed);
            r[(size_t) i] = right[k].load (std::memory_order_relaxed);
        }
    }

private:
    std::array<std::atomic<float>, size> left {}, right {};
    std::atomic<int> write { 0 };
};
} // namespace ix
