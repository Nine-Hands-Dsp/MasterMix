#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cstring>
#include <utility>
#include <atomic>
#include <vector>
#include "EqMath.h"

//==============================================================================
//  Moteur Linear Phase de QMix
//
//  RIF symétrique de N points (fenêtre de Hann), appliqué par convolution partitionnée uniforme (pas H).
//  Tous les H échantillons le filtre peut changer : réglage bougé, ou gain d'une bande dynamique. Les sorties
//  de l'ancien et du nouveau filtre se croisent alors en fondu linéaire sur un pas : aucun clic, phase toujours linéaire.
//  Latence : N / 2 + 2 H. H = 512 à 44,1 / 48 kHz, doublé à 88,2 / 96 kHz, quadruplé au-delà.
//
//  Les filtres fixes sont calculés par un fil d'arrière-plan (publish) ; les bandes dynamiques sont ajoutées
//  dans le fil audio, à partir des modules fixes déjà prêts. Aucune allocation ni verrou dans le fil audio.
//==============================================================================
namespace qmix
{
    enum LinearQuality { lpLow = 0, lpMedium, lpHigh, lpVeryHigh, lpMaximum, numLinearQualities };
    inline const char* linearQualityName (int q) { static const char* n[numLinearQualities] = { "Low", "Medium", "High", "Very High", "Maximum" }; return n[std::clamp (q, 0, numLinearQualities - 1)]; }
    inline int linearRateFactor (double fs) { return fs > 100000.0 ? 4 : fs > 50000.0 ? 2 : 1; }
    inline int linearLength (int q, double fs) { static const int n[numLinearQualities] = { 4096, 8192, 16384, 32768, 131072 }; return n[std::clamp (q, 0, numLinearQualities - 1)] * linearRateFactor (fs); }
    inline int linearHop (double fs) { return 512 * linearRateFactor (fs); }
    inline int linearLatency (int q, double fs) { return linearLength (q, fs) / 2 + 2 * linearHop (fs); }
    inline bool linearDynamics (int q) { return q <= lpHigh; }              // Very High et Maximum : bandes dynamiques fixes

    // multiplie m[0..n-1] par le module analogique d'une conception aux fréquences k * df
    template <typename T>
    inline void multiplyAnalogMag (const Design& d, double df, T* m, int n)
    {
        for (int s = 0; s < d.n; ++s)
        {
            const auto& c = d.s[s];
            const T w1 = (T) ((df / c.fn) * (df / c.fn));
            if (c.firstOrder)
            {
                const T a = (T) ((c.m0 + c.m2) * (c.m0 + c.m2)), b = (T) (c.m0 * c.m0);
                for (int k = 0; k < n; ++k) { const T w = w1 * (T) k * (T) k; m[k] *= std::sqrt ((a + b * w) / ((T) 1 + w)); }
            }
            else
            {
                const T A = (T) (c.m0 + c.m2), m0 = (T) c.m0, B = (T) ((c.m0 * c.k + c.m1) * (c.m0 * c.k + c.m1)), k2 = (T) (c.k * c.k);
                for (int k = 0; k < n; ++k)
                {
                    const T w = w1 * (T) k * (T) k, x = A - m0 * w, y = (T) 1 - w;
                    m[k] *= std::sqrt ((x * x + B * w) / (y * y + k2 * w));
                }
            }
        }
    }

    // spectres partitionnés des filtres : LL, LR (droite -> gauche), RL (gauche -> droite), RR
    struct LinearKernels
    {
        std::vector<float> re[4], im[4];
        std::vector<float> mag[4];                    // modules fixes : gauche, droite, Mid, Side (filtres fixes seulement)
        bool ms = false, lr = false;                  // bandes Mid / Side ; canaux gauche et droit différents
        juce::uint32 dynMask = 0;                     // bandes laissées au fil audio (dynamiques)
        double signature = 0.0;
    };

    class LinearEngine
    {
    public:
        const int quality, N, H, K, channels;
        const double fs;

        LinearEngine (int q, double rate, int numChannels)
            : quality (q), N (linearLength (q, rate)), H (linearHop (rate)), K (N / H), channels (numChannels), fs (rate),
              fftB ((int) std::round (std::log2 (2.0 * H)))
        {
            const size_t bins = (size_t) H + 1;
            for (int c = 0; c < channels; ++c)
            {
                in[c].assign ((size_t) H * 2, 0.0f);
                out[c].assign ((size_t) H * 2, 0.0f);
                xr[c].assign (bins * (size_t) K, 0.0f);
                xi[c].assign (bins * (size_t) K, 0.0f);
            }
            work.assign ((size_t) H * 4, 0.0f); accR.assign (bins, 0.0f); accI.assign (bins, 0.0f);
            for (auto& b : blk) b.assign ((size_t) H, 0.0f);
            for (auto& s : fixedSets) { allocate (s, true); }
            for (int i = 0; i < kSets; ++i) freeSets[i] = &fixedSets[i];
            if (linearDynamics (q)) { audioBuilder = std::make_unique<Builder> (*this); for (auto& s : dynSets) allocate (s, false); }
            histLen = K / 2 + 2;
            for (auto& h : hist) h.assign ((size_t) histLen, 0.0f);
            nodes.reserve (kNumBands); lastNodes.reserve (kNumBands);
        }

        int latency() const { return N / 2 + 2 * H; }

        //------------------------------------------------------------------ conception (un exemplaire par fil)
        struct Builder
        {
            explicit Builder (const LinearEngine& e) : N (e.N), H (e.H), K (e.K), fftN ((int) std::round (std::log2 ((double) e.N))), fftP ((int) std::round (std::log2 (2.0 * e.H))),
                                                       buf ((size_t) e.N * 2), part ((size_t) e.H * 4), win ((size_t) e.N)
            {
                for (int n = 0; n < N; ++n) win[(size_t) n] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * n / N));
            }
            const int N, H, K;
            juce::dsp::FFT fftN, fftP;
            std::vector<float> buf, part, win;

            // module (N / 2 + 1 points) -> spectres des K partitions
            template <typename Fn>
            void make (Fn&& mag, float* re, float* im)
            {
                for (int k = 0; k <= N / 2; ++k) { buf[(size_t) (2 * k)] = (k & 1) ? -(float) mag (k) : (float) mag (k); buf[(size_t) (2 * k + 1)] = 0.0f; }     // centré sur N / 2
                std::fill (buf.begin() + N + 2, buf.end(), 0.0f);
                fftN.performRealOnlyInverseTransform (buf.data());
                juce::FloatVectorOperations::multiply (buf.data(), win.data(), N);
                for (int p = 0; p < K; ++p)
                {
                    std::copy_n (buf.data() + p * H, H, part.data());
                    std::fill (part.begin() + H, part.end(), 0.0f);
                    fftP.performRealOnlyForwardTransform (part.data(), true);
                    float* r = re + (size_t) p * (size_t) (H + 1); float* i = im + (size_t) p * (size_t) (H + 1);
                    for (int k = 0; k <= H; ++k) { r[k] = part[(size_t) (2 * k)]; i[k] = part[(size_t) (2 * k + 1)]; }
                }
            }
            // matrice : LL = ½(Hm+Hs)Hl, LR = ½(Hm−Hs)Hr, RL = ½(Hm−Hs)Hl, RR = ½(Hm+Hs)Hr
            void makeSet (const float* const* m, LinearKernels& s, bool stereo)
            {
                const float *hl = m[0], *hr = m[1], *hm = m[2], *hs = m[3];
                if (! s.ms)
                {
                    make ([=] (int k) { return hl[k]; }, s.re[0].data(), s.im[0].data());
                    if (stereo && s.lr) make ([=] (int k) { return hr[k]; }, s.re[3].data(), s.im[3].data());
                    return;
                }
                make ([=] (int k) { return 0.5f * (hm[k] + hs[k]) * hl[k]; }, s.re[0].data(), s.im[0].data());
                make ([=] (int k) { return 0.5f * (hm[k] - hs[k]) * hr[k]; }, s.re[1].data(), s.im[1].data());
                if (s.lr)
                {
                    make ([=] (int k) { return 0.5f * (hm[k] - hs[k]) * hl[k]; }, s.re[2].data(), s.im[2].data());
                    make ([=] (int k) { return 0.5f * (hm[k] + hs[k]) * hr[k]; }, s.re[3].data(), s.im[3].data());
                }
            }
        };

        //------------------------------------------------------------------ fil d'arrière-plan
        LinearKernels* takeFree() { for (auto& f : freeSets) if (auto* s = f.exchange (nullptr)) return s; return nullptr; }
        void publish (LinearKernels* s) { if (auto* old = incoming.exchange (s)) giveBack (old); }

        //------------------------------------------------------------------ fil audio
        // réglages d'une bande dynamique, relus à chaque pas
        // curve : gain par raie d'une bande spectrale (nul : aucune action), serial : change avec elle
        struct Node
        {
            int band, type, place; double freq, gain, q, slope; const float* curve = nullptr; juce::uint32 serial = 0;
            bool operator== (const Node& o) const { return band == o.band && type == o.type && place == o.place && freq == o.freq && std::abs (gain - o.gain) < 5.0e-4 && q == o.q && slope == o.slope && serial == o.serial; }
        };

        int spaceInHop() const { return H - fill; }
        juce::uint32 dynMask() const { return fixed != nullptr ? fixed->dynMask : 0; }

        // au plus spaceInHop() échantillons ; vrai quand un pas est complet (appeler alors endHop)
        bool push (double* L, double* R, int n)
        {
            double* io[2] = { L, R };
            empty = false;
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < n && io[c] != nullptr; ++i)
                {
                    in[c][(size_t) (H + fill + i)] = (float) io[c][i];
                    io[c][i] = (double) out[c][(size_t) (fill + i)];
                }
            fill += n;
            return fill >= H;
        }

        // gains : action de chaque bande dynamique au premier échantillon du pas (dB, signée) ; makeNode (bande, action) -> réglages de la bande
        template <typename MakeNode>
        void endHop (const float* gains, float* shown, MakeNode&& makeNode)
        {
            fill = 0;
            LinearKernels* release = nullptr;
            if (auto* s = incoming.exchange (nullptr)) { release = fixed; fixed = s; currentFixed = nullptr; }
            for (int b = 0; b < kNumBands; ++b) hist[b][(size_t) histPos] = gains[b];
            const int at = (histPos + histLen + 1 - K / 2) % histLen;                // instant où le nouveau filtre est atteint : N / 2 plus tôt
            // filtre de la fin du pas
            LinearKernels* next = fixed;
            if (fixed != nullptr && fixed->dynMask != 0 && linearDynamics (quality))
            {
                nodes.clear();
                for (int b = 0; b < kNumBands; ++b)
                    if (fixed->dynMask & (1u << b)) { shown[b] = hist[b][(size_t) at]; nodes.push_back (makeNode (b, (double) shown[b])); }
                if (current != nullptr && currentIsDyn && currentFixed == fixed && nodes == lastNodes) next = current;
                else
                {
                    auto& d = dynSets[current == &dynSets[0] ? 1 : 0];
                    buildDynamic (d);
                    next = &d; lastNodes = nodes; currentFixed = fixed;
                }
                nextIsDyn = true;
            }
            else nextIsDyn = false;
            histPos = (histPos + 1) % histLen;

            // entrée de ce pas -> spectre
            head = (head + 1) % K;
            for (int c = 0; c < channels; ++c)
            {
                std::copy_n (in[c].data(), 2 * H, work.data());
                std::fill (work.begin() + 2 * H, work.end(), 0.0f);
                fftB.performRealOnlyForwardTransform (work.data(), true);
                float* r = xr[c].data() + (size_t) head * (size_t) (H + 1); float* i = xi[c].data() + (size_t) head * (size_t) (H + 1);
                for (int k = 0; k <= H; ++k) { r[k] = work[(size_t) (2 * k)]; i[k] = work[(size_t) (2 * k + 1)]; }
                std::copy_n (in[c].data() + H, H, in[c].data());
            }
            // sortie : le pas calculé la fois précédente passe devant
            for (int c = 0; c < channels; ++c) std::copy_n (out[c].data() + H, H, out[c].data());
            render (next, 0);
            if (current != nullptr && current != next)
            {
                render (current, 2);
                const float inv = 1.0f / (float) H;
                for (int c = 0; c < channels; ++c)
                {
                    const float* a = blk[2 + c].data(); const float* b = blk[c].data(); float* o = out[c].data() + H;
                    for (int i = 0; i < H; ++i) { const float w = (float) i * inv; o[i] = a[i] + w * (b[i] - a[i]); }
                }
            }
            else for (int c = 0; c < channels; ++c) std::copy_n (blk[c].data(), H, out[c].data() + H);
            current = next; currentIsDyn = nextIsDyn;
            if (release != nullptr) giveBack (release);
        }

        // premier filtre, avant que le moteur soit confié au fil audio
        void setInitial (LinearKernels* s) { fixed = s; if (s->dynMask == 0) { current = s; currentIsDyn = false; } }

        void clearAudio()
        {
            if (empty) return;                                  // déjà vidé (contournement prolongé)
            empty = true;
            for (int c = 0; c < channels; ++c) for (auto* v : { &in[c], &out[c], &xr[c], &xi[c] }) std::fill (v->begin(), v->end(), 0.0f);
            for (auto& h : hist) std::fill (h.begin(), h.end(), 0.0f);
            fill = 0;
        }

    private:
        static constexpr int kSets = 3;
        juce::dsp::FFT fftB;
        std::unique_ptr<Builder> audioBuilder;
        LinearKernels fixedSets[kSets], dynSets[2];
        std::atomic<LinearKernels*> freeSets[kSets], incoming { nullptr };
        LinearKernels *fixed = nullptr, *current = nullptr, *currentFixed = nullptr;
        bool currentIsDyn = false, nextIsDyn = false, empty = true;
        std::vector<float> in[2], out[2], xr[2], xi[2], work, accR, accI, blk[4];
        std::vector<float> dynMag[4];
        std::vector<float> hist[kNumBands];
        std::vector<Node> nodes, lastNodes;
        int fill = 0, head = 0, histLen = 2, histPos = 0;

        void allocate (LinearKernels& s, bool withMag)
        {
            const int count = channels > 1 ? 4 : 1;
            for (int j = 0; j < count; ++j) { s.re[j].assign ((size_t) (H + 1) * (size_t) K, 0.0f); s.im[j] = s.re[j]; }
            if (withMag) for (auto& m : s.mag) m.assign ((size_t) N / 2 + 1, 1.0f);
            else         for (auto& m : dynMag) m.assign ((size_t) N / 2 + 1, 1.0f);
        }
        void giveBack (LinearKernels* s) { for (auto& f : freeSets) { LinearKernels* none = nullptr; if (f.compare_exchange_strong (none, s)) return; } }

        void buildDynamic (LinearKernels& d)
        {
            const int n = N / 2 + 1;
            d.ms = fixed->ms; d.lr = fixed->lr;
            if (channels > 1) for (const auto& x : nodes) { if (x.place == mid || x.place == side) d.ms = true; else if (x.place == left || x.place == right) d.lr = true; }
            for (int j = 0; j < 4; ++j) std::copy_n (fixed->mag[j].data(), n, dynMag[j].data());
            for (const auto& x : nodes)
            {
                const auto des = designAnalog (x.type, x.freq, x.gain, x.q, x.slope);
                const int place = channels > 1 ? x.place : (int) stereo;
                if (place == stereo || place == left)  multiplyAnalogMag (des, fs / N, dynMag[0].data(), n);
                if (channels > 1 && (place == right || (place == stereo && (d.lr || d.ms)))) multiplyAnalogMag (des, fs / N, dynMag[1].data(), n);
                if (place == mid)  multiplyAnalogMag (des, fs / N, dynMag[2].data(), n);
                if (place == side) multiplyAnalogMag (des, fs / N, dynMag[3].data(), n);
                if (x.curve == nullptr) continue;
                if (place == stereo || place == left) juce::FloatVectorOperations::multiply (dynMag[0].data(), x.curve, n);
                if (channels > 1 && (place == right || (place == stereo && (d.lr || d.ms)))) juce::FloatVectorOperations::multiply (dynMag[1].data(), x.curve, n);
                if (place == mid)  juce::FloatVectorOperations::multiply (dynMag[2].data(), x.curve, n);
                if (place == side) juce::FloatVectorOperations::multiply (dynMag[3].data(), x.curve, n);
            }
            const float* m[4] = { dynMag[0].data(), dynMag[1].data(), dynMag[2].data(), dynMag[3].data() };
            audioBuilder->makeSet (m, d, channels > 1);
        }

        void accumulate (int src, const float* kr, const float* ki)
        {
            const int bins = H + 1;
            float* __restrict ar = accR.data(); float* __restrict ai = accI.data();
            for (int p = 0; p < K; ++p)
            {
                const size_t at = (size_t) ((head - p + K) % K) * (size_t) bins, kt = (size_t) p * (size_t) bins;
                const float* __restrict a = xr[src].data() + at; const float* __restrict b = xi[src].data() + at;
                const float* __restrict c = kr + kt; const float* __restrict d = ki + kt;
                for (int k = 0; k < bins; ++k) { ar[k] += a[k] * c[k] - b[k] * d[k]; ai[k] += a[k] * d[k] + b[k] * c[k]; }
            }
        }
        void finish (float* dst)
        {
            for (int k = 0; k <= H; ++k) { work[(size_t) (2 * k)] = accR[(size_t) k]; work[(size_t) (2 * k + 1)] = accI[(size_t) k]; }
            std::fill (work.begin() + 2 * H + 2, work.end(), 0.0f);
            fftB.performRealOnlyInverseTransform (work.data());
            std::copy_n (work.data() + H, H, dst);
        }
        void render (const LinearKernels* s, int slot)
        {
            for (int c = 0; c < channels; ++c)
            {
                auto& dst = blk[slot + c];
                if (s == nullptr) { std::fill (dst.begin(), dst.end(), 0.0f); continue; }
                std::fill (accR.begin(), accR.end(), 0.0f); std::fill (accI.begin(), accI.end(), 0.0f);
                const int own = c == 0 || ! s->lr ? 0 : 3;
                accumulate (c, s->re[own].data(), s->im[own].data());
                if (s->ms && channels > 1) { const int x = c == 0 || ! s->lr ? 1 : 2; accumulate (1 - c, s->re[x].data(), s->im[x].data()); }
                finish (dst.data());
            }
        }
    };
}
