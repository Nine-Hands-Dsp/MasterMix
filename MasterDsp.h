#pragma once
#include <complex>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <vector>

//==============================================================================
//  MasterMix (NINE HANDS | DSP) : étages propres à MasterMix, sans dépendance à JUCE
//
//  Les modules CONSOLE (PreMix), EQ (QMix), COMP opto + MULTI (CompMix) et LIMIT (LMix)
//  utilisent les moteurs d'origine (engines/). Ce fichier contient les étages ajoutés :
//
//   - Entrée          : gain, inversion de polarité L / R, balance
//   - Tonalité        : plateaux Baxandall du premier ordre (phase cohérente, pente douce 6 dB/oct)
//                       « Tonalité » = inclinaison autour de ~1 kHz, « Air » = plateau aigu à 10 kHz
//   - VCA discret     : deuxième étage de compression façon section discrète du Shadow Hills
//                       Mastering Compressor (après l'opto) : ratios 1.2:1 à 20:1 à crans,
//                       attaques et retours à crans, retour « Dual » (deux constantes de temps),
//                       filtre de sidechain 90 Hz, genou doux, mélange parallèle
//   - Transformateur  : sortie Nickel / Iron / Steel (clair / coloré / plus sale) :
//                       Nickel : bas serré, haut poli, très peu d'harmoniques
//                       Iron   : léger relief vers 110 Hz, harmoniques paires (étage classe A)
//                       Steel  : léger relief vers 40 Hz, ouvert et détaillé, plus d'harmoniques
//                       saturation du noyau dépendante de la fréquence (le flux croît quand la fréquence baisse)
//   - Bande           : magnétophone de mastering 1/2" façon ATR-102 à 15 ou 30 ips :
//                       bosse de tête, haut du spectre, saturation douce avec pré / désaccentuation
//                       (les aigus se compriment avant les basses, comme sur une vraie bande)
//   - Imageur         : largeur M/S et basses en mono par filtre elliptique (passe-haut sur le Side,
//                       12 ou 24 dB/oct, principe des égaliseurs elliptiques de gravure vinyle)
//==============================================================================
namespace mm
{
    constexpr double kPi = 3.14159265358979323846;
    inline double dbToGain (double d) { return std::pow (10.0, d * 0.05); }
    inline double gainToDb (double g) { return 20.0 * std::log10 (std::max (g, 1.0e-12)); }
    inline double coefMs (double ms, double fs) { return 1.0 - std::exp (-1.0 / (std::max (0.001, ms) * 0.001 * fs)); }

    //------------------------------------------------------------------ biquad (double précision, forme transposée II)
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void reset() { z1 = z2 = 0; }
        inline double tick (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void set (double B0, double B1, double B2, double A0, double A1, double A2)
        {
            b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
        }
        void identity() { b0 = 1; b1 = b2 = a1 = a2 = 0; }
        static double wOf (double f, double fs) { return 2.0 * kPi * std::min (f, fs * 0.49) / fs; }
        void peak (double f, double q, double db, double fs)
        {
            const double A = std::pow (10.0, db / 40.0), w = wOf (f, fs), al = std::sin (w) / (2.0 * q), c = std::cos (w);
            set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
        }
        void lowShelf (double f, double q, double db, double fs)
        {
            const double A = std::pow (10.0, db / 40.0), w = wOf (f, fs), c = std::cos (w), al = std::sin (w) / (2.0 * q), r = 2 * std::sqrt (A) * al;
            set (A * ((A + 1) - (A - 1) * c + r), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - r),
                 (A + 1) + (A - 1) * c + r, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - r);
        }
        void highShelf (double f, double q, double db, double fs)
        {
            const double A = std::pow (10.0, db / 40.0), w = wOf (f, fs), c = std::cos (w), al = std::sin (w) / (2.0 * q), r = 2 * std::sqrt (A) * al;
            set (A * ((A + 1) + (A - 1) * c + r), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - r),
                 (A + 1) - (A - 1) * c + r, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - r);
        }
        void highPass (double f, double q, double fs)
        {
            const double w = wOf (f, fs), c = std::cos (w), al = std::sin (w) / (2.0 * q);
            set ((1 + c) * 0.5, -(1 + c), (1 + c) * 0.5, 1 + al, -2 * c, 1 - al);
        }
        void bandPass (double f, double q, double fs)          // gain 0 dB au centre
        {
            const double w = wOf (f, fs), c = std::cos (w), al = std::sin (w) / (2.0 * q);
            set (al, 0, -al, 1 + al, -2 * c, 1 - al);
        }
        void lowPass (double f, double q, double fs)
        {
            const double w = wOf (f, fs), c = std::cos (w), al = std::sin (w) / (2.0 * q);
            set ((1 - c) * 0.5, 1 - c, (1 - c) * 0.5, 1 + al, -2 * c, 1 - al);
        }
        // plateaux du premier ordre (Baxandall) : gain « db » aux extrémités, milieu géométrique à f
        void lowShelf1 (double f, double db, double fs)
        {
            const double a = std::pow (10.0, db / 40.0), K = std::tan (kPi * std::min (f, fs * 0.49) / fs);
            set (1 + a * K, a * K - 1, 0, 1 + K / a, K / a - 1, 0);
        }
        void highShelf1 (double f, double db, double fs)
        {
            const double a = std::pow (10.0, db / 40.0), K = std::tan (kPi * std::min (f, fs * 0.49) / fs);
            set (a + K, K - a, 0, 1 / a + K, K - 1 / a, 0);
        }
        // pondération K de l'UIT-R BS.1770 (deux étages), coefficients exacts à toute fréquence d'échantillonnage
        void kShelf (double fs)
        {
            const double G = 3.999843853973347, f0 = 1681.974450955533, Q = 0.7071752369554196;
            const double K = std::tan (kPi * f0 / fs), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            set (Vh + Vb * K / Q + K * K, 2.0 * (K * K - Vh), Vh - Vb * K / Q + K * K, 1.0 + K / Q + K * K, 2.0 * (K * K - 1.0), 1.0 - K / Q + K * K);
        }
        void kHighPass (double fs)
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773, K = std::tan (kPi * f0 / fs), a0 = 1.0 + K / Q + K * K;
            b0 = 1.0; b1 = -2.0; b2 = 1.0; a1 = 2.0 * (K * K - 1.0) / a0; a2 = (1.0 - K / Q + K * K) / a0;
        }
        // réponse en puissance |H|² à la fréquence f
        double mag2 (double f, double fs) const
        {
            const double w = 2.0 * kPi * f / fs;
            const std::complex<double> e1 = std::polar (1.0, -w), e2 = e1 * e1;
            return std::norm ((b0 + b1 * e1 + b2 * e2) / (1.0 + a1 * e1 + a2 * e2));
        }
    };

    //------------------------------------------------------------------ entrée
    struct InputStage
    {
        double fs = 48000, g = 1, bal = 0, aS = 0.002;
        void prepare (double sr) { fs = sr; aS = coefMs (20.0, fs); }
        void process (float* L, float* R, int n, double gainDb, bool invL, bool invR, double balance /* -1..1 */)
        {
            const double gt = dbToGain (gainDb);
            for (int i = 0; i < n; ++i)
            {
                g += (gt - g) * aS; bal += (balance - bal) * aS;
                const double gl = g * std::min (1.0, 1.0 - bal) * (invL ? -1.0 : 1.0);
                const double gr = g * std::min (1.0, 1.0 + bal) * (invR ? -1.0 : 1.0);
                L[i] = (float) (L[i] * gl); R[i] = (float) (R[i] * gr);
            }
        }
    };

    //------------------------------------------------------------------ tonalité (Baxandall)
    struct ToneStage
    {
        double fs = 48000, tilt = 0, air = 0, cTilt = 1e9, cAir = 1e9;
        Biquad lo[2], hi[2], airF[2];
        void prepare (double sr) { fs = sr; for (auto* b : { lo, hi, airF }) for (int c = 0; c < 2; ++c) b[c].reset(); cTilt = cAir = 1e9; }
        bool active() const { return std::abs (tilt) > 0.005 || std::abs (air) > 0.005; }
        void process (float* L, float* R, int n, double tiltDb, double airDb)
        {
            for (int i = 0; i < n; i += 32)
            {
                const int m = std::min (32, n - i);
                const double k = 1.0 - std::exp (-(double) m / (0.03 * fs));
                tilt += (tiltDb - tilt) * k; air += (airDb - air) * k;
                if (std::abs (tilt - cTilt) > 1e-4)
                {
                    cTilt = tilt;
                    for (int c = 0; c < 2; ++c) { lo[c].lowShelf1 (250.0, -tilt * 0.5, fs); hi[c].highShelf1 (4000.0, tilt * 0.5, fs); }
                }
                if (std::abs (air - cAir) > 1e-4) { cAir = air; for (int c = 0; c < 2; ++c) airF[c].highShelf1 (10000.0, air, fs); }
                if (! active()) continue;
                for (int j = i; j < i + m; ++j)
                {
                    L[j] = (float) airF[0].tick (hi[0].tick (lo[0].tick (L[j])));
                    R[j] = (float) airF[1].tick (hi[1].tick (lo[1].tick (R[j])));
                }
            }
        }
    };

    //------------------------------------------------------------------ VCA discret (2e étage façon Shadow Hills)
    struct VcaComp
    {
        static constexpr int kRatios = 8, kAttacks = 6, kReleases = 6;
        static double ratioAt (int i)   { static const double r[kRatios] = { 1.2, 1.5, 2.0, 3.0, 4.0, 6.0, 10.0, 20.0 }; return r[std::clamp (i, 0, kRatios - 1)]; }
        static double attackAt (int i)  { static const double a[kAttacks] = { 0.1, 0.3, 1.0, 3.0, 10.0, 30.0 }; return a[std::clamp (i, 0, kAttacks - 1)]; }
        static double releaseAt (int i) { static const double r[kReleases] = { 100.0, 250.0, 500.0, 800.0, 1200.0, -1.0 }; return r[std::clamp (i, 0, kReleases - 1)]; }  // -1 = Dual

        double fs = 48000, env = 0, slow = 0, gr = 0, mixS = 1, mkS = 1;
        Biquad hp[2];
        void prepare (double sr) { fs = sr; env = slow = gr = 0; for (auto& h : hp) { h.highPass (90.0, 0.7071, fs); h.reset(); } }
        void process (float* L, float* R, int n, double threshDb, int ratioIdx, int atkIdx, int relIdx, double makeupDb, double mix, bool scHpf)
        {
            const double ratio = ratioAt (ratioIdx), slope = 1.0 - 1.0 / ratio, knee = 6.0;
            const double aA = coefMs (attackAt (atkIdx), fs);
            const double relMs = releaseAt (relIdx);
            const bool dual = relMs < 0;
            const double aR = coefMs (dual ? 60.0 : relMs, fs);
            const double aSA = coefMs (350.0, fs), aSR = coefMs (1500.0, fs);
            const double mkT = dbToGain (makeupDb), aS = coefMs (20.0, fs);
            for (int i = 0; i < n; ++i)
            {
                double l = L[i], r = R[i];
                double dl = l, dr = r;
                if (scHpf) { dl = hp[0].tick (l); dr = hp[1].tick (r); }
                const double x = gainToDb (std::max (std::abs (dl), std::abs (dr)) + 1e-12);
                const double over = x - threshDb;
                double want = 0;
                if (over > knee * 0.5) want = over * slope;
                else if (over > -knee * 0.5) { const double t = over + knee * 0.5; want = slope * t * t / (2.0 * knee); }
                env += (want - env) * (want > env ? aA : aR);
                if (dual) { slow += (env * 0.7 - slow) * (env * 0.7 > slow ? aSA : aSR); gr = std::max (env, slow); }
                else gr = env;
                mixS += (mix - mixS) * aS; mkS += (mkT - mkS) * aS;
                const double g = dbToGain (-gr) * mkS;
                L[i] = (float) (l * (1.0 - mixS) + l * g * mixS);
                R[i] = (float) (r * (1.0 - mixS) + r * g * mixS);
            }
        }
    };

    //------------------------------------------------------------------ Vari-Mu à lampes (façon Manley Variable Mu, version mastering)
    //  Le gain d'une lampe à pente variable baisse quand sa polarisation augmente : le taux de compression
    //  croît avec le niveau (genou très large, ~1.5:1 au seuil puis vers 6:1 au-delà de 15 dB). Étage push-pull :
    //  les harmoniques paires s'annulent, une légère 3e apparaît avec la réduction de gain.
    //  Attaque à 11 crans (25 à 70 ms), retour à 5 crans (0.2 / 0.4 / 0.6 / 4 / 8 s) avec deux constantes de temps
    //  pour les retours longs (comme le circuit RC de la cellule), mode « Compress » (genou doux) ou « Limit ».
    struct VariMu
    {
        static constexpr int kAttacks = 11, kReleases = 5;
        static double attackAt (int i)  { return 25.0 + 4.5 * std::clamp (i, 0, kAttacks - 1); }
        static double releaseAt (int i) { static const double r[kReleases] = { 200.0, 400.0, 600.0, 4000.0, 8000.0 }; return r[std::clamp (i, 0, kReleases - 1)]; }
        double fs = 48000, env = 0, envSlow = 0, gr = 0, mkS = 1, mixS = 1, rms = 0;
        Biquad hp[2];
        void prepare (double sr) { fs = sr; env = envSlow = gr = rms = 0; for (auto& h : hp) { h.highPass (100.0, 0.7071, fs); h.reset(); } }
        void process (float* L, float* R, int n, double threshDb, int atkIdx, int relIdx, bool limitMode, double makeupDb, double mix, bool scHpf)
        {
            const double aA = coefMs (attackAt (atkIdx), fs), relMs = releaseAt (relIdx);
            const double aR = coefMs (std::min (relMs, 600.0), fs), aSR = coefMs (relMs, fs), aRms = coefMs (8.0, fs);
            const double mkT = dbToGain (makeupDb), aS = coefMs (20.0, fs);
            for (int i = 0; i < n; ++i)
            {
                const double l = L[i], r = R[i];
                const double dl = scHpf ? hp[0].tick (l) : l, dr = scHpf ? hp[1].tick (r) : r;
                rms += (0.5 * (dl * dl + dr * dr) - rms) * aRms;                     // détection quasi efficace (cellule à redresseur + RC)
                const double x = 10.0 * std::log10 (rms * 2.0 + 1e-24);
                const double over = std::max (0.0, x - threshDb);
                // pente variable : taux qui augmente avec le dépassement
                const double want = limitMode ? over * (1.0 - 1.0 / (4.0 + over * 0.6))
                                              : over * (1.0 - 1.0 / (1.5 + over * 0.30)) * (1.0 - std::exp (-over * 0.35));
                env += (want - env) * (want > env ? aA : aR);
                envSlow += (env - envSlow) * (env > envSlow ? aA * 0.25 : aSR);
                gr = relMs > 1000.0 ? std::max (env * 0.55, envSlow) : env;
                mkS += (mkT - mkS) * aS; mixS += (mix - mixS) * aS;
                const double g = dbToGain (-gr) * mkS;
                // non-linéarité push-pull : 3e harmonique proportionnelle à la réduction de gain
                const double k3 = 0.006 + 0.004 * std::min (gr, 12.0);
                const double yl = l * g, yr = r * g;
                const double sl = yl - k3 * yl * yl * yl, sr2 = yr - k3 * yr * yr * yr;
                L[i] = (float) (l + (sl - l) * mixS);
                R[i] = (float) (r + (sr2 - r) * mixS);
            }
        }
    };

    //------------------------------------------------------------------ transformateur de sortie Nickel / Iron / Steel
    struct Transformer
    {
        enum Type { off = 0, nickel, iron, steel, numTypes };
        double fs = 48000, dc[2] {}, dcY[2] {}, flux[2] {}, aDc = 0.001, aFlux = 0.01;
        Biquad lowA[2], lowB[2], top[2];
        int curType = -1;
        void prepare (double sr)
        {
            fs = sr; aDc = coefMs (1000.0 / (2 * kPi * 8.0), fs); curType = -1;
            for (int c = 0; c < 2; ++c) { dc[c] = dcY[c] = flux[c] = 0; lowA[c].reset(); lowB[c].reset(); top[c].reset(); }
        }
        void design (int t)
        {
            curType = t;
            for (int c = 0; c < 2; ++c)
            {
                switch (t)
                {
                    case nickel: lowA[c].lowShelf (55.0, 0.7, 0.35, fs); lowB[c].peak (180.0, 0.9, -0.15, fs); top[c].highShelf (12000.0, 0.6, 0.45, fs); aFlux = coefMs (1000.0 / (2 * kPi * 35.0), fs); break;
                    case iron:   lowA[c].peak (110.0, 0.8, 0.8, fs);     lowB[c].peak (3800.0, 0.6, 0.3, fs);   top[c].highShelf (17000.0, 0.7, -0.25, fs); aFlux = coefMs (1000.0 / (2 * kPi * 60.0), fs); break;
                    case steel:  lowA[c].peak (40.0, 0.9, 1.0, fs);      lowB[c].peak (7000.0, 0.7, 0.25, fs);  top[c].highShelf (11000.0, 0.6, 0.35, fs); aFlux = coefMs (1000.0 / (2 * kPi * 80.0), fs); break;
                    default:     lowA[c].identity(); lowB[c].identity(); top[c].identity(); break;
                }
            }
        }
        void process (float* L, float* R, int n, int type, double drive01)
        {
            if (type != curType) design (type);
            if (type == off) return;
            // dosage des non-linéarités par type : (paires, impaires, saturation du noyau)
            static const double k2[numTypes] = { 0, 0.0012, 0.0075, 0.0030 };
            static const double k3[numTypes] = { 0, 0.0015, 0.0025, 0.0100 };
            static const double kc[numTypes] = { 0, 0.05, 0.12, 0.25 };
            const double d = 0.25 + 3.0 * drive01;
            float* ch[2] = { L, R };
            for (int c = 0; c < 2; ++c)
            {
                float* x = ch[c];
                for (int i = 0; i < n; ++i)
                {
                    double v = lowB[c].tick (lowA[c].tick (x[i]));
                    // saturation du noyau : le flux (signal intégré, dominé par le grave) sature
                    flux[c] += (v - flux[c]) * aFlux;
                    const double fl = flux[c] * d * 2.0;
                    const double core = (std::tanh (fl) - fl) / (d * 2.0) * kc[type];
                    v += core;
                    // étage de sortie : paires (classe A) et impaires
                    const double vd = v * d;
                    double y = v + (k2[type] * vd * vd - k3[type] * vd * vd * vd) / d;
                    // filtre continu (retire la composante continue des harmoniques paires)
                    const double out = y - dc[c] + (1.0 - aDc) * dcY[c];
                    dc[c] = y; dcY[c] = out;
                    x[i] = (float) top[c].tick (out);
                }
            }
        }
        static const char* name (int t) { static const char* n[numTypes] = { "Off", "Nickel", "Iron", "Steel" }; return n[std::clamp (t, 0, numTypes - 1)]; }
    };

    //------------------------------------------------------------------ passe-bas de Butterworth d'ordre 8 (anti-repliement avant de réduire la fréquence d'échantillonnage)
    struct Butter8
    {
        Biquad s[4];
        void design (double fc, double fs)
        {
            static const double qs[4] = { 0.5097955791, 0.6013448869, 0.8999762231, 2.5629154477 };
            for (int k = 0; k < 4; ++k) { s[k].lowPass (fc, qs[k], fs); s[k].reset(); }
        }
        inline double tick (double v) noexcept { for (auto& b : s) v = b.tick (v); return v; }
    };

    //------------------------------------------------------------------ écoute codec (simulation)
    // Ce n'est pas un encodeur : il reproduit ce qui fait monter les crêtes à l'encodage, la coupure raide du haut
    // du spectre (passe-bas de Butterworth d'ordre 8) qui fait
    // osciller le signal autour des crêtes déjà limitées. MP3 128 kb/s : coupure vers 16 kHz ; AAC 256 kb/s : 19,5 kHz.
    struct CodecSim
    {
        Butter8 lp[2];
        int mode = -1; double fs = 48000; bool bypass = true;
        void prepare (double sr) { fs = sr; mode = -1; }
        void design (int m)
        {
            mode = m;
            const double fc = m == 1 ? 16000.0 : 19500.0;
            bypass = m == 0 || fc > fs * 0.45;
            for (auto& f : lp) f.design (fc, fs);
        }
        void process (float* L, float* R, int n, int m)
        {
            if (m != mode) design (m);
            if (bypass) return;
            for (int i = 0; i < n; ++i) { L[i] = (float) lp[0].tick (L[i]); R[i] = (float) lp[1].tick (R[i]); }
        }
    };

    //------------------------------------------------------------------ bande 1/2" façon ATR-102 (à appeler au double de la fréquence)
    struct Tape
    {
        double fs = 96000, h[2] {}, aH = 0.5, drv = 1, drvT = 1, mixS = 0, aS = 0.001, mixDesigned = -1;
        Biquad bump[2], dip[2], hf[2], lp[2], pre[2], post[2];
        int curSpeed = -1;
        void prepare (double sr)
        {
            fs = sr; curSpeed = -1; mixDesigned = -1; aS = coefMs (25.0, fs);
            for (int c = 0; c < 2; ++c) { h[c] = 0; for (auto* b : { bump, dip, hf, lp, pre, post }) b[c].reset(); }
        }
        // La réponse de la tête (bosse, creux, haut du spectre) est linéaire : elle s'applique au signal complet,
        // dosée par le mélange, au lieu d'être mélangée en parallèle avec le signal direct (ce mélange de deux
        // chemins de phases différentes creusait le grave autour de la bosse de tête).
        void design (int speed /* 0 = 15 ips, 1 = 30 ips */, double amount)
        {
            curSpeed = speed; mixDesigned = amount;
            for (int c = 0; c < 2; ++c)
            {
                if (speed == 0) { bump[c].peak (48.0, 1.2, 1.3 * amount, fs); dip[c].peak (24.0, 1.4, -1.0 * amount, fs); hf[c].highShelf (15000.0, 0.7, -0.6 * amount, fs); lp[c].lowPass (std::min (24000.0, fs * 0.45), 0.6, fs); }
                else            { bump[c].peak (95.0, 1.0, 0.8 * amount, fs); dip[c].peak (40.0, 1.2, -0.7 * amount, fs); hf[c].highShelf (12000.0, 0.7, 0.2 * amount, fs); lp[c].lowPass (std::min (30000.0, fs * 0.45), 0.6, fs); }
                pre[c].highShelf1 (3200.0, speed == 0 ? 7.0 : 5.0, fs);    // accentuation d'enregistrement
                post[c].highShelf1 (3200.0, speed == 0 ? -7.0 : -5.0, fs); // désaccentuation de lecture (inverse exact)
            }
        }
        // drive en dB (0..+12), mix 0..1
        void process (float* L, float* R, int n, int speed, double driveDb, double mix)
        {
            if (speed != curSpeed) design (speed, mixS);
            drvT = dbToGain (driveDb - 6.0);
            float* ch[2] = { L, R };
            for (int i = 0; i < n; ++i)
            {
                drv += (drvT - drv) * aS; mixS += (mix - mixS) * aS;
                if (std::abs (mixS - mixDesigned) > 0.005) design (speed, mixS);
                for (int c = 0; c < 2; ++c)
                {
                    const double x = ch[c][i];
                    double v = pre[c].tick (x) * drv;
                    // saturation douce avec une légère mémoire (hystérésis approchée)
                    const double u = v + 0.12 * h[c];
                    const double s = u / std::sqrt (1.0 + u * u);
                    h[c] = s - u * 0.9;
                    v = post[c].tick (s / drv);                         // pré / désaccentuation inverses : même phase que x
                    double y = x + (v - x) * mixS;                       // saturation en parallèle, sans décalage de phase
                    y = hf[c].tick (dip[c].tick (bump[c].tick (y)));     // réponse de la tête, dosée par le mélange
                    y += (lp[c].tick (y) - y) * mixS;                    // bande passante de la bande (au-delà de 20 kHz)
                    ch[c][i] = (float) y;
                }
            }
        }
    };

    //------------------------------------------------------------------ imageur stéréo
    struct Imager
    {
        double fs = 48000, w = 1, aS = 0.001, curF = -1, amt = 0, aOn = 0.004; int curOrder = -1;
        Biquad hp1, hp2;
        void prepare (double sr) { fs = sr; aS = coefMs (30.0, fs); aOn = 1.0 / std::max (16.0, 0.005 * fs); curF = -1; amt = 0; hp1.reset(); hp2.reset(); }
        // width 0..2, monoHz <= 20 : pas de basses en mono ; order 0 = 12 dB/oct, 1 = 24 dB/oct
        // on : interrupteur du module ; la mise en route et la coupure se font en fondu (5 ms), sans saut
        void process (float* L, float* R, int n, double width, double monoHz, int order, bool on)
        {
            if (! on && amt <= 0.0) return;
            const bool mono = monoHz > 20.5;
            if (mono && (std::abs (monoHz - curF) > 0.01 || order != curOrder))
            {
                curF = monoHz; curOrder = order;
                if (order == 0) { hp1.highPass (monoHz, 0.7071, fs); hp2.identity(); }
                else { hp1.highPass (monoHz, 0.5412, fs); hp2.highPass (monoHz, 1.3066, fs); }
            }
            for (int i = 0; i < n; ++i)
            {
                w += (width - w) * aS;
                amt = std::clamp (amt + (on ? aOn : -aOn), 0.0, 1.0);
                const double m = 0.5 * (L[i] + R[i]), s0 = 0.5 * (L[i] - R[i]);
                double s = s0;
                if (mono) s = hp2.tick (hp1.tick (s));
                s = s0 + (s * w - s0) * amt;
                L[i] = (float) (m + s); R[i] = (float) (m - s);
            }
        }
    };

    //------------------------------------------------------------------ étage coupé = retard exact
    // Un étage coupé (moteur d'un module, suréchantillonnage des étages analogiques) n'est plus calculé : il est
    // remplacé par un retard d'un nombre entier d'échantillons égal à sa latence. Le son qui le traverse est alors
    // rigoureusement intact (au bit près) et le processeur ne travaille pas pour rien.
    //   store()  : mémorise l'entrée de l'étage (toujours)
    //   begin()  : dit s'il faut calculer l'étage sur ce bloc ; « restarted » = il redémarre après un arrêt
    //   finish() : sortie = étage, retard, ou fondu entre les deux (5 ms) ; au redémarrage, la sortie de l'étage
    //              n'est prise qu'une fois ses propres retards remplis de son frais (latence + marge)
    struct StageGate
    {
        std::vector<float> ring[2];
        int mask = 0, wp = 0, hold = 0, fadeLen = 256, idle = 0, idleMax = 0;
        double mix = 1.0;
        bool run = true, restarted = false;
        void prepare (int maxDelay, int maxBlock, double fs, double idleSeconds = 0.0)
        {
            int sz = 1; while (sz < maxDelay + maxBlock + 64) sz <<= 1;
            for (auto& r : ring) r.assign ((size_t) sz, 0.0f);
            mask = sz - 1; wp = 0; hold = 0; idle = 0;
            fadeLen = std::max (16, (int) (0.005 * fs)); idleMax = (int) (idleSeconds * fs);
            run = true; mix = 1.0; restarted = false;
        }
        int capacity() const { return mask + 1; }
        void store (const float* L, const float* R, int n)
        {
            for (int i = 0; i < n; ++i) { const int k = (wp + i) & mask; ring[0][(size_t) k] = L[i]; ring[1][(size_t) k] = R[i]; }
            wp = (wp + n) & mask;
        }
        // want : l'étage est demandé ; il reste calculé « idleSeconds » après sa coupure (bascules rapides sans attente)
        bool begin (bool want, int n, int latency)
        {
            restarted = false;
            if (latency + n + 32 > capacity()) want = true;                 // retard plus long que la mémoire : étage toujours calculé
            if (want) idle = 0; else idle = std::min (idle + n, idleMax + 1);
            keep = want || idle <= idleMax;
            if (keep && ! run) { run = true; restarted = true; hold = latency + 32; mix = 0.0; }
            return run;
        }
        void finish (float* L, float* R, int n, int latency)
        {
            if (run && keep && mix >= 1.0 && hold <= 0) return;             // régime établi : la sortie de l'étage, telle quelle
            const double step = 1.0 / fadeLen;
            for (int i = 0; i < n; ++i)
            {
                const int k = (wp - n + i - latency) & mask;
                const float dl = ring[0][(size_t) k], dr = ring[1][(size_t) k];
                if (! run) { L[i] = dl; R[i] = dr; continue; }
                if (hold > 0) { --hold; L[i] = dl; R[i] = dr; continue; }
                mix = std::clamp (mix + (keep ? step : -step), 0.0, 1.0);
                L[i] = (float) (dl + (L[i] - dl) * mix); R[i] = (float) (dr + (R[i] - dr) * mix);
            }
            if (! keep && mix <= 0.0) run = false;
        }
    private:
        bool keep = true;
    };
}
