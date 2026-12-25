#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include "ChannelGroups.h"
#include "DynModel.h"

//==============================================================================
//  Character : saturation douce après l'égalisation, disponible dans tous les modes
//   - Subtle : rien sous environ -6 dBFS, puis des crêtes arrondies ; un grave soutenu écarte un peu le seuil ;
//   - Warm   : courbe asymétrique (harmonique 2), le grave est poussé avant la courbe et remis en place après ;
//     plus l'égalisation monte, plus la courbe est attaquée (drive).
//  Suréchantillonnage 2x : filtres passe-tout polyphasés (3 échantillons), ou RIF symétriques en Linear Phase (26 échantillons).
//==============================================================================
namespace qmix
{
    class CharacterStage
    {
    public:
        enum Mode { clean = 0, subtle, warm };
        static int latencyFor (int mode, bool linear) { return mode == clean ? 0 : linear ? kFir : 3; }

        void prepare (double rate)
        {
            fs = rate;
            const double f2 = 2.0 * rate;
            auto k = [f2] (double hz) { return 1.0 - std::exp (-2.0 * kPi * hz / f2); };
            lpState = k (56.5); hp = 1.0 - k (5.0);
            shelf[0].set (260.0, 153.846, f2); shelf[1].set (353.5534, 176.7767, f2);
            // demi-bande symétrique, fenêtre de Kaiser
            const int c = kFir; double sum = 0.0;
            auto bessel = [] (double x) { double s = 1, t = 1; for (int i = 1; i < 40; ++i) { t *= (x / (2 * i)) * (x / (2 * i)); s += t; } return s; };
            for (int i = 0; i <= 2 * c; ++i)
            {
                const double d = i - c, w = bessel (7.0 * std::sqrt (std::max (0.0, 1.0 - d * d / ((c + 1.0) * (c + 1.0))))) / bessel (7.0);
                fir[i] = d == 0.0 ? 0.5 : std::sin (0.5 * kPi * d) / (kPi * d) * w; sum += fir[i];
            }
            for (auto& v : fir) v /= sum;
            reset();
        }
        void reset() { for (auto& c : ch) c = {}; }

        // attaque de la courbe selon la plus forte hausse de l'égaliseur (dB)
        static double driveFor (double boost) { return boost > 0.0 ? std::exp (0.00184 * boost * boost) : 1.0; }

        void process (double* x, int channel, int n, int mode, bool linear, double drive) noexcept
        {
            auto& c = ch[channel];
            const auto& g = shelf[mode == warm ? 1 : 0];
            const bool fast = fs > 70000.0;
            for (int i = 0; i < n; ++i)
            {
                double a, b;
                c.drive += (drive - c.drive) * lpState;
                if (linear) c.up.interpolate (fir, x[i], a, b);
                else        { a = c.u0.tick (x[i], fast ? kFast0 : kSlow0, fast ? 2 : 3); b = c.u1.tick (x[i], fast ? kFast1 : kSlow1, fast ? 1 : 3); }
                a = mode == warm ? shapeWarm (a, g, c, c.drive) : shapeSubtle (a, g, c);
                b = mode == warm ? shapeWarm (b, g, c, c.drive) : shapeSubtle (b, g, c);
                if (linear) x[i] = kGain * c.down.decimate (fir, a, b);
                else
                {
                    x[i] = kGain * 0.5 * (c.d0.tick (a, fast ? kFast0 : kSlow0, fast ? 2 : 3) + c.d1.tick (c.odd, fast ? kFast1 : kSlow1, fast ? 1 : 3));
                    c.odd = b;
                }
            }
            if (! std::isfinite (x[n - 1])) { c = {}; std::fill (x, x + n, 0.0); }
        }

    private:
        static constexpr int kFir = 26;
        static constexpr double kGain = 1.00131;
        static constexpr double kSlow0[3] = { 0.054276, 0.383206, 0.74871 }, kSlow1[3] = { 0.196651, 0.573114, 0.914296 };
        static constexpr double kFast0[2] = { 0.090886, 0.728906 }, kFast1[1] = { 0.340311 };

        // plateau grave du premier ordre et son inverse exact
        struct Shelf
        {
            double b0 = 1, b1 = 0, a1 = 0;
            void set (double zero, double pole, double rate)
            {
                const double z = std::tan (kPi * zero / rate), p = std::tan (kPi * pole / rate);
                b0 = (1 + z) / (1 + p); b1 = (z - 1) / (1 + p); a1 = (p - 1) / (1 + p);
            }
        };
        struct AllPass
        {
            double x1[3] = {}, y1[3] = {};
            double tick (double v, const double* a, int n) noexcept
            {
                for (int i = 0; i < n; ++i) { const double y = a[i] * (v - y1[i]) + x1[i]; x1[i] = v; y1[i] = y; v = y; }
                return v;
            }
        };
        struct Fir
        {
            double z[2 * (kFir * 2 + 2)] = {}; int pos = 0;
            static constexpr int len = kFir * 2 + 2;
            void push (double v) { pos = pos == 0 ? len - 1 : pos - 1; z[pos] = z[pos + len] = v; }
            void interpolate (const double* h, double x, double& a, double& b)
            {
                push (x);                                                       // z : entrée au rythme de base
                a = b = 0.0;
                for (int i = 0; i <= kFir; ++i) a += h[2 * i] * z[pos + i];
                for (int i = 0; i < kFir; ++i)  b += h[2 * i + 1] * z[pos + i];
                a *= 2.0; b *= 2.0;
            }
            double decimate (const double* h, double a, double b)
            {
                push (a);
                double y = 0.0; for (int i = 0; i <= 2 * kFir; ++i) y += h[i] * z[pos + i];
                push (b);
                return y;
            }
        };
        struct Channel
        {
            AllPass u0, u1, d0, d1; Fir up, down;
            double odd = 0, gx = 0, gy = 0, dx = 0, dy = 0, low = 0, hx = 0, hy = 0, drive = 1;
        };

        double boost (double x, const Shelf& g, Channel& c) const noexcept { const double y = g.b0 * x + g.b1 * c.gx - g.a1 * c.gy; c.gx = x; c.gy = y; return y; }
        double restore (double x, const Shelf& g, Channel& c) const noexcept { const double y = (x + g.a1 * c.dx - g.b1 * c.dy) / g.b0; c.dx = x; c.dy = y; return y; }

        double shapeSubtle (double x, const Shelf& g, Channel& c) const noexcept
        {
            const double u = boost (x, g, c);
            c.low += (u - c.low) * lpState;
            double v = u;
            const double at = u >= 0 ? 0.8111 : 1.6254, limit = 2.3188, n = 2.2835, m = std::abs (u);
            const double t = std::clamp (at + 0.1607 * c.low + 0.0072 * c.low * c.low, 0.7, limit - 0.05);
            if (m > t) { const double h = limit - t, r = (m - t) / h; v = (t + h * r / std::pow (1.0 + std::pow (r, n), 1.0 / n)) * (u >= 0 ? 1.0 : -1.0); }
            return restore (v, g, c);
        }
        double shapeWarm (double x, const Shelf& g, Channel& c, double drive) const noexcept
        {
            static const double qx[13] = { 1.9, 2.0, 2.25, 2.5, 2.75, 3.0, 3.5, 4.0, 4.5, 5.0, 5.5, 6.5, 7.5 };
            static const double qy[13] = { 1.898, 1.991, 2.204, 2.384, 2.539, 2.673, 2.888, 3.049, 3.172, 3.266, 3.339, 3.443, 3.515 };
            double u = drive * boost (x, g, c);
            if (u < -1.9) u = u > -7.5 ? -monoInterp (qx, qy, 13, -u) : -(3.9 - 1.0 / (2.597 + 0.409 * (-u - 7.5)));
            else u = std::min (u, 6.686);
            const double v = restore ((1.06404 * u - 0.079576 * u * u) / drive, g, c);
            c.hy = hp * (c.hy + v - c.hx); c.hx = v;
            return c.hy;
        }

        double fs = 48000.0, lpState = 0, hp = 1;
        Shelf shelf[2];
        double fir[2 * kFir + 1] = {};
        Channel ch[kMaxChannels];
    };
}
