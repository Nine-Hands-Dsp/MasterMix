#pragma once
#include <memory>
#include <vector>
#include "LinearEngine.h"
#include "SpectralDynamics.h"

namespace qmix
{
    // retard de plusieurs canaux ; run() pour chaque canal, puis advance() une fois par bloc
    struct DelayLines
    {
        std::vector<std::vector<float>> line;
        int pos = 0, length = 0;
        void prepare (int channels, int longest, int maxBlock) { length = longest + maxBlock + 8; line.assign ((size_t) channels, std::vector<float> ((size_t) length, 0.0f)); pos = 0; }
        void clear() { for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f); }
        template <typename T> void run (T* x, int c, int n, int delay) noexcept
        {
            if (c >= (int) line.size() || delay >= length) return;
            float* d = line[(size_t) c].data();
            int w = pos, r = pos - delay; if (r < 0) r += length;
            for (int i = 0; i < n; ++i)
            {
                d[w] = (float) x[i]; x[i] = (T) d[r];
                if (++w == length) w = 0;
                if (++r == length) r = 0;
            }
        }
        void advance (int n) noexcept { pos = (pos + n) % juce::jmax (1, length); }
    };

    // Phase linéaire : un moteur par groupe de canaux (paire gauche / droite ou canal seul), une bande spectrale par bande,
    // et le chemin sec (canaux de la piste, puis side chain) retardé d'autant
    struct LinearBank
    {
        std::vector<std::unique_ptr<LinearEngine>> e;
        std::vector<std::unique_ptr<SpectralBand>> spectral;
        juce::uint32 serial[kNumBands] = {};
        DelayLines dry;
        LinearEngine& operator[] (int i) { return *e[(size_t) i]; }
        const LinearEngine& operator[] (int i) const { return *e[(size_t) i]; }
        int size() const { return (int) e.size(); }
        int latency() const { return e.front()->latency(); }
        juce::uint32 dynMask() const { juce::uint32 m = 0; for (auto& x : e) m |= x->dynMask(); return m; }
        void prepareSpectral (int channels)
        {
            const auto& f = *e.front();
            if (! linearDynamics (f.quality)) return;
            for (int b = 0; b < kNumBands; ++b) { spectral.push_back (std::make_unique<SpectralBand>()); spectral.back()->prepare (f.fs, f.N, channels); }
        }
        void clearAudio() { for (auto& x : e) x->clearAudio(); for (auto& s : spectral) if (s->active()) s->reset(); }
    };
}
