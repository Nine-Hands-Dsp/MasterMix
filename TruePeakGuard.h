#pragma once
#include <cmath>
#include <algorithm>
#include <vector>
#include "engines/lmix/LimiterDsp.h"

// Garde de crête vraie de MasterMix, placée après le limiteur et avant le dither.
// Le limiteur tient le plafond sur la mesure normalisée (4 points entre deux échantillons) ; entre ces points,
// un aigu chargé peut encore dépasser de quelques dixièmes de dB. Cette garde reconstruit 8 points entre deux
// échantillons avec un interpolateur long (64 coefficients par point) et retire ce qui dépasse, avec 1 ms d'avance.
// Inactive (true peak coupé ou limiteur coupé), c'est un retard exact : la sortie est l'entrée au bit près.
namespace mm
{
    class TruePeakGuard
    {
    public:
        static constexpr int W = 32, kPh = 8, kTaps = 2 * W;
        TruePeakGuard()
        {
            auto bessel = [] (double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 40; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; };
            const double beta = 9.0, pi = 3.14159265358979323846;
            for (int ph = 0; ph < kPh; ++ph)
            {
                const double f = (double) ph / kPh;                 // position entre p et p + 1 (0 = l'échantillon lui-même)
                double sum = 0;
                for (int j = 0; j < kTaps; ++j)
                {
                    const double t = (double) (j - W + 1) - f, u = t / (double) W;
                    const double w = std::abs (u) < 1.0 ? bessel (beta * std::sqrt (1.0 - u * u)) / bessel (beta) : 0.0;
                    const double sc = std::abs (t) < 1e-12 ? 1.0 : std::sin (pi * t) / (pi * t);
                    h[ph][j] = (float) (sc * w); sum += sc * w;
                }
                for (int j = 0; j < kTaps; ++j) h[ph][j] = (float) (h[ph][j] / sum);     // gain exact en continu
            }
        }
        void prepare (double fs_)
        {
            fs = fs_;
            S = std::max (2, (int) std::lround (0.001 * fs));
            for (auto& d : dl) d.prepare (2 * W + S + 64);
            la.prepare (S + 2, W);
            relC = 1.0 - std::exp (-1.0 / (0.015 * fs));
            reset();
        }
        void reset() { for (auto& d : dl) d.clear(); env = 1.0; la.setup (S, W, 1.0); grHold = 0.0; }
        int delay() const { return 2 * W + S - 1; }

        // active = false : retard seul
        void process (float* L, float* R, int n, double ceilingLin, bool active)
        {
            double grMax = 0.0;
            for (int i = 0; i < n; ++i)
            {
                dl[0].write (L[i]); dl[1].write (R[i]);
                double r = 1.0;
                if (active)
                {
                    double pk = 0;
                    for (int c = 0; c < 2; ++c)
                    {
                        float xs[kTaps], m = 0;
                        for (int j = 0; j < kTaps; ++j) { xs[j] = dl[c].tap (kTaps - 1 - j); m = std::max (m, std::abs (xs[j])); }   // x[p-W+1] .. x[p+W]
                        pk = std::max (pk, (double) std::abs (xs[W - 1]));
                        if (m < 0.5 * ceilingLin) continue;
                        for (int ph = 1; ph < kPh; ++ph)
                        {
                            float acc = 0; const float* hh = h[ph];
                            for (int j = 0; j < kTaps; ++j) acc += hh[j] * xs[j];
                            pk = std::max (pk, (double) std::abs (acc));
                        }
                    }
                    if (pk > ceilingLin) r = ceilingLin / pk;
                }
                env = std::min (r, env + (1.0 - env) * relC);
                if (env > 1.0 - 1e-9) env = 1.0;
                const double g = la.push (env);
                const float l = dl[0].tap (delay()), rr = dl[1].tap (delay());
                if (g < 1.0 - 1e-9)
                {
                    L[i] = (float) std::clamp (l * g, -ceilingLin, ceilingLin);
                    R[i] = (float) std::clamp (rr * g, -ceilingLin, ceilingLin);
                    grMax = std::max (grMax, -20.0 * std::log10 (g));
                }
                else { L[i] = l; R[i] = rr; }
            }
            grHold = std::max (grMax, grHold * std::exp (-(double) n / (1.5 * fs)));
        }
        double grHold = 0.0;                    // réduction récente (dB), pour l'affichage
    private:
        double fs = 48000, env = 1.0, relC = 0.001; int S = 48;
        lmix::Delay dl[2];
        lmix::LookaheadGain la;
        float h[kPh][kTaps] {};
    };
}
