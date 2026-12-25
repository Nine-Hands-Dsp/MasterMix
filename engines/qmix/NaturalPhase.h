#pragma once
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>
#include "EqMath.h"
#include "ChannelGroups.h"

//==============================================================================
//  Natural Phase : les filtres du mode Zero Latency, suivis d'un court RIF (512 points) qui leur rend la phase et
//  le module exacts des filtres analogiques jusqu'en haut du spectre. Latence : 320 échantillons.
//==============================================================================
namespace qmix
{
    constexpr int kNaturalTaps = 512, kNaturalBins = kNaturalTaps / 2 + 1, kNaturalDelay = 64, kNaturalLatency = kNaturalDelay + kNaturalTaps / 2;

    // réponse complexe d'une section analogique à f (Hz), et de la même section telle qu'elle tourne à fs
    inline std::complex<double> sectionAt (double m0, double m1, double m2, double k, bool first, double x) noexcept
    {
        const std::complex<double> s (0.0, x);
        if (first) return (m0 * s + (m0 + m2)) / (s + 1.0);
        return (m0 * s * s + (m0 * k + m1) * s + (m0 + m2)) / (s * s + k * s + 1.0);
    }

    // écart entre la bande analogique et la bande numérique, sur les 257 raies du RIF
    struct NaturalBand
    {
        std::complex<double> c[kNaturalBins];
        double key[9] = {};
        bool used = false;

        // f : filtre de la bande ; full, mix : bande dynamique, second filtre et passage de l'un à l'autre. Vrai si quelque chose a changé
        template <typename Filter>
        bool set (int type, const Filter& f, const Filter& full, double mix, double fs)
        {
            const double k[9] = { (double) type, f.dFreq, f.dGain, f.dQ, f.dSlope, fs, mix > 0.0 ? full.dGain : 0.0, mix, (double) f.n };
            if (used && k[0] == key[0] && k[1] == key[1] && std::abs (k[2] - key[2]) < 0.003 && k[3] == key[3] && k[4] == key[4] && k[5] == key[5]
                && std::abs (k[6] - key[6]) < 0.003 && std::abs (k[7] - key[7]) < 0.0005 && k[8] == key[8]) return false;
            std::copy (k, k + 9, key); used = true;
            const auto des = designAnalog (type, f.dFreq, f.dGain, f.dQ, f.dSlope), desFull = mix > 0.0 ? designAnalog (type, f.dFreq, full.dGain, f.dQ, f.dSlope) : Design();
            const double tiny = isBrickwall (f.dSlope) ? (type == lowCut ? 0.03 : 0.001) : 1.0e-9;
            for (int i = 0; i < kNaturalBins; ++i)
            {
                std::complex<double> a = analog (des, i, fs), b = digital (f, i);
                if (mix > 0.0) { a += mix * (analog (desFull, i, fs) - a); b += mix * (digital (full, i) - b); }
                c[i] = std::abs (a) < tiny || std::abs (b) < tiny ? std::complex<double> (1.0) : a / b;
            }
            return true;
        }
        bool clear() { const bool was = used; used = false; return was; }

    private:
        static std::complex<double> analog (const Design& d, int i, double fs)
        {
            const double f = i * fs / kNaturalTaps; std::complex<double> a = 1.0;
            for (int j = 0; j < d.n; ++j) { const auto& s = d.s[j]; a *= sectionAt (s.m0, s.m1, s.m2, s.k, s.firstOrder, f / s.fn); }
            return a;
        }
        template <typename Filter> static std::complex<double> digital (const Filter& f, int i)
        {
            std::complex<double> b = 1.0;
            const double w = i == kNaturalBins - 1 ? 0.0 : std::tan (kPi * i / (double) kNaturalTaps);
            for (int j = 0; j < f.n; ++j) { const auto& s = f.c[j]; b *= i == kNaturalBins - 1 ? std::complex<double> (s.m0) : sectionAt (s.m0, s.m1, s.m2, s.k, s.firstOrder, w / s.g); }
            return b;
        }
    };

    // convolution courte d'un groupe de canaux, avec fondu entre deux jeux de filtres
    class NaturalCorrector
    {
    public:
        void prepare()
        {
            fft = std::make_unique<juce::dsp::FFT> (9);
            for (auto& h : x) h.assign ((size_t) kLine * 2, 0.0);
            for (auto& s : sets) for (auto& t : s.taps) t.assign ((size_t) kNaturalTaps, 0.0);
            work.assign ((size_t) kNaturalTaps * 2, 0.0f);
            reset();
        }
        void reset() { for (auto& h : x) std::fill (h.begin(), h.end(), 0.0); pos = 0; now = 0; fresh = true; fading = false; }

        // produits : gauche, droite, Mid, Side (257 raies chacun)
        void design (const std::complex<double> (&p)[4][kNaturalBins], bool ms, bool lr, bool pair)
        {
            if (fading) return;
            auto& s = sets[1 - now];
            s.ms = ms && pair; s.lr = lr && pair;
            if (! s.ms) { make (s.taps[0], p[0], nullptr, 1.0, 0.0); if (s.lr) make (s.taps[3], p[1], nullptr, 1.0, 0.0); }
            else
            {
                make (s.taps[0], p[0], p, 0.5, 0.5); make (s.taps[1], p[1], p, 0.5, -0.5);
                make (s.taps[2], p[0], p, 0.5, -0.5); make (s.taps[3], p[1], p, 0.5, 0.5);
            }
            if (fresh) { now = 1 - now; fresh = false; } else fading = true;
        }
        bool busy() const { return fading; }

        void process (double* l, double* r, int n) noexcept
        {
            for (int i = 0; i < n; ++i) { put (0, pos + i, l[i]); if (r != nullptr) put (1, pos + i, r[i]); }
            const double step = 1.0 / n;
            for (int i = 0; i < n; ++i)
            {
                double a[2]; run (sets[now], i, r != nullptr, a);
                if (fading) { double b[2]; run (sets[1 - now], i, r != nullptr, b); const double t = (i + 1) * step; for (int c = 0; c < (r != nullptr ? 2 : 1); ++c) a[c] += t * (b[c] - a[c]); }
                l[i] = a[0]; if (r != nullptr) r[i] = a[1];
            }
            if (fading) { now = 1 - now; fading = false; }
            pos = (pos + n) % kLine;
        }

    private:
        static constexpr int kLine = 1024;
        struct Set { std::vector<double> taps[4]; bool ms = false, lr = false; };
        Set sets[2];
        std::unique_ptr<juce::dsp::FFT> fft;
        std::vector<double> x[2];
        std::vector<float> work;
        int pos = 0, now = 0; bool fresh = true, fading = false;

        void put (int c, int at, double v) noexcept { at %= kLine; x[c][(size_t) at] = x[c][(size_t) (at + kLine)] = v; }
        double dot (const std::vector<double>& h, int c, int i) const noexcept
        {
            const int newest = (pos + i - kNaturalDelay + kLine) % kLine + kLine;         // h[0] s'applique ici, h[k] k échantillons plus tôt
            const double* __restrict d = x[c].data() + newest - (kNaturalTaps - 1);
            const double* __restrict t = h.data();
            double s = 0.0;
            for (int k = 0; k < kNaturalTaps; ++k) s += t[k] * d[k];                      // coefficients rangés à l'envers
            return s;
        }
        void run (const Set& s, int i, bool pair, double* y) const noexcept
        {
            y[0] = dot (s.taps[0], 0, i); if (pair) y[1] = dot (s.taps[s.lr || s.ms ? 3 : 0], 1, i);
            if (s.ms && pair) { y[0] += dot (s.taps[1], 1, i); y[1] += dot (s.taps[2], 0, i); }
        }
        // a·own·Mid + b·own·Side (ou own seul), phase ramenée à zéro sur les huit dernières raies
        void make (std::vector<double>& taps, const std::complex<double>* own, const std::complex<double> (*p)[kNaturalBins], double a, double b)
        {
            for (int i = 0; i < kNaturalBins; ++i)
            {
                const double u = std::max (0.0, (i - 248) / 8.0), k = 1.0 - u * u;
                auto bend = [k] (std::complex<double> v) { return std::polar (std::abs (v), std::arg (v) * k); };
                std::complex<double> v = p == nullptr ? bend (own[i]) : a * bend (own[i] * p[2][i]) + b * bend (own[i] * p[3][i]);
                if (i & 1) v = -v;                                                          // centré sur le point 256
                work[(size_t) (2 * i)] = (float) v.real(); work[(size_t) (2 * i + 1)] = i == 0 || i == kNaturalBins - 1 ? 0.0f : (float) v.imag();
            }
            std::fill (work.begin() + 2 * kNaturalBins, work.end(), 0.0f);
            fft->performRealOnlyInverseTransform (work.data());
            for (int i = 0; i < kNaturalTaps; ++i) taps[(size_t) (kNaturalTaps - 1 - i)] = work[(size_t) i] * (0.5 - 0.5 * std::cos (2.0 * kPi * i / kNaturalTaps));
        }
    };
}
