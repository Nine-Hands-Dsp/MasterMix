#pragma once
#include <cmath>
#include <algorithm>

//==============================================================================
//  PreMix (NINE HANDS | DSP) : préampli de console
//
//  Interprétation de PreMix (sans mesure de console réelle), dans l'esprit de KONSOL
//  d'Analog Obsession : trois consoles « génériques » (Tube, Transistor, Op-Amp),
//  deux consoles de légende (Neve VR Legend, SSL 4000 G) et une console numérique.
//
//  Chaîne d'un canal :
//    INPUT -> étage préampli (non-linéarité propre à la console)
//          -> transformateur d'entrée (XFMR)
//          -> réponse propre à la console (liaisons, bande passante)
//          -> HPF -> LOW / HIGH (correcteurs en plateau, courbes de la console)
//          -> mode BUS : ampli de sommation + transformateur de sortie + diaphonie
//
//  Repère des niveaux : -18 dBFS = 0 VU = +4 dBu ; une console analogique écrête vers
//  +22 à +28 dBu, soit +0 à +6 dBFS : à niveau nominal la couleur est discrète, elle
//  monte franchement quand on pousse INPUT.
//
//  Toutes les non-linéarités tournent dans le domaine suréchantillonné (4x par défaut) ;
//  les filtres sont calculés à la fréquence réelle de traitement.
//==============================================================================
namespace pm
{
    constexpr double kPi = 3.14159265358979323846;

    //------------------------------------------------------------------ biquad (TDF2)
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1[2] { 0, 0 }, z2[2] { 0, 0 };
        void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
        inline double process (double x, int ch)
        {
            const double y = b0 * x + z1[ch];
            z1[ch] = b1 * x - a1 * y + z2[ch];
            z2[ch] = b2 * x - a2 * y;
            return y;
        }
        void setIdentity() { b0 = 1; b1 = b2 = a1 = a2 = 0; }
        bool isIdentity() const { return b0 == 1 && b1 == 0 && b2 == 0 && a1 == 0 && a2 == 0; }
        void set (double B0, double B1, double B2, double A0, double A1, double A2)
        {
            b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
        }
        static double w0 (double f, double fs) { return 2 * kPi * std::min (f, fs * 0.45) / fs; }
        void highPass (double f, double q, double fs)
        {
            const double w = w0 (f, fs), c = std::cos (w), al = std::sin (w) / (2 * q);
            set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
        }
        void peak (double f, double q, double db, double fs)
        {
            const double A = std::pow (10.0, db / 40.0), w = w0 (f, fs), c = std::cos (w), al = std::sin (w) / (2 * q);
            set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
        }
        // plateaux RBJ ; q > 0,707 : léger creux / bosse de dépassement (courbes « bell-shelf » des consoles)
        void lowShelf (double f, double q, double db, double fs)
        {
            const double A = std::pow (10.0, db / 40.0), w = w0 (f, fs), c = std::cos (w), al = std::sin (w) / (2 * q);
            const double sq = 2 * std::sqrt (A) * al;
            set (A * ((A + 1) - (A - 1) * c + sq), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sq),
                 (A + 1) + (A - 1) * c + sq, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sq);
        }
        void highShelf (double f, double q, double db, double fs)
        {
            const double A = std::pow (10.0, db / 40.0), w = w0 (f, fs), c = std::cos (w), al = std::sin (w) / (2 * q);
            const double sq = 2 * std::sqrt (A) * al;
            set (A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq),
                 (A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq);
        }
    };

    // premier ordre (passe-haut / passe-bas), pour la pente à 18 dB/oct et les séparations
    struct OnePole
    {
        double a = 0, s[2] { 0, 0 };
        void set (double f, double fs) { a = 1.0 - std::exp (-2.0 * kPi * std::min (f, fs * 0.45) / fs); }
        void reset() { s[0] = s[1] = 0; }
        inline double lp (double x, int ch) { s[ch] += (x - s[ch]) * a; return s[ch]; }
        inline double hp (double x, int ch) { return x - lp (x, ch); }
    };

    //------------------------------------------------------------------ non-linéarités sans mémoire
    inline double kneeClip (double z, double t)
    {
        // linéaire jusqu'à t, puis arrondi tanh jusqu'au rail (1) : ampli op qui « touche » ses rails
        const double a = std::abs (z);
        if (a <= t) return z;
        const double k = 1.0 - t;
        return std::copysign (t + k * std::tanh ((a - t) / k), z);
    }

    struct Shaper
    {
        enum Type { linear = 0, biasedTanh, vcaKnee };
        int type = linear;
        double H = 1.0, b = 0.0, tb = 0.0, norm = 1.0, t = 0.9, a2 = 0.0;
        void setTanh (double headroom, double bias) { type = biasedTanh; H = headroom; b = bias; tb = std::tanh (b); norm = 1.0 / (1.0 - tb * tb); }
        void setKnee (double headroom, double knee, double h2) { type = vcaKnee; H = headroom; t = knee; a2 = h2; }
        void setLinear() { type = linear; }
        inline double process (double x, double drive = 1.0, double biasMul = 1.0) const
        {
            if (type == linear) return x;
            const double h = H / drive;
            double z = std::clamp (x / h, -12.0, 12.0);
            if (type == biasedTanh)
            {
                if (biasMul == 1.0) return (std::tanh (z + b) - tb) * norm * h;
                const double bb = b * biasMul, tbb = std::tanh (bb);
                return (std::tanh (z + bb) - tbb) / (1.0 - tbb * tbb) * h;
            }
            z = z + a2 * biasMul * z * z;                 // VCA : harmonique 2 (presque la seule à niveau normal)
            return kneeClip (z, t) * h;
        }
    };

    //------------------------------------------------------------------ transformateur
    // Le fer sature d'abord dans le grave (flux ∝ tension / fréquence) : on sépare le grave
    // (premier ordre ~110 Hz), on le sature symétriquement (harmonique 3 surtout), on le remet.
    // Somme parfaite à bas niveau (grave + reste = entrée). Bande passante : -3 dB vers 5 Hz,
    // très léger adoucissement au-delà de 18 kHz.
    struct Transformer
    {
        OnePole split;
        Biquad lfCut, hfSoft;
        double Hiron = 1.0, asym = 0.0;
        void prepare (double fs, double ironHeadroom, double hfDb)
        {
            split.set (110.0, fs);
            lfCut.highPass (5.0, 0.6, fs);
            if (std::abs (hfDb) > 0.01) hfSoft.highShelf (19000.0, 0.6, hfDb, fs); else hfSoft.setIdentity();
            Hiron = ironHeadroom;
            reset();
        }
        void reset() { split.reset(); lfCut.reset(); hfSoft.reset(); }
        inline double process (double x, int ch, double drive)
        {
            const double lo = split.lp (x, ch);
            const double h = Hiron / drive;
            const double loSat = std::tanh (lo / h) * h;
            double y = x - lo + loSat;
            y = lfCut.process (y, ch);
            return hfSoft.isIdentity() ? y : hfSoft.process (y, ch);
        }
    };

    //------------------------------------------------------------------ modèles de console
    enum Model { tube = 0, transistor, opamp, neve, ssl, digital, numModels };
    inline const char* modelName (int m)
    {
        static const char* n[numModels] = { "Tube", "Transistor", "Op-Amp", "Neve VR Legend", "SSL 4000 G", "Digital" };
        return n[std::clamp (m, 0, numModels - 1)];
    }

    struct ModelSpec
    {
        int shaper;              // Shaper::Type
        double H, bias, knee, h2;
        double tolDrive, tolBias;   // écart entre canaux gauche / droit (composants)
        double iron, ironHf;        // marge du fer (1 = 0 dBFS de grave) et adoucissement HF (dB à 19 kHz)
        double busDrive;            // l'ampli de sommation travaille un peu moins fort que le préampli
        // réponse de la console
        double hpF, hpQ;
        double lsF, lsQ, lsDb;      // plateau (ou bosse) grave
        double pkF, pkQ, pkDb;      // bosse de fer / présence
        double hsF, hsQ, hsDb;      // plateau aigu
        // correcteurs LOW / HIGH
        double eqLoF, eqLoQ, eqHiF, eqHiQ;
        int hpfOrder;               // 2 (12 dB/oct) ou 3 (18 dB/oct)
        double crosstalk;           // diaphonie du bus (linéaire, 0 = aucune)
    };

    inline const ModelSpec& spec (int m)
    {
        static const ModelSpec s[numModels] = {
            // TUBE : lampes très tôt dans la courbe (H2 franche), fer présent, aigus adoucis, grave plus rond
            { Shaper::biasedTanh, 1.00, 0.12, 0, 0,     1.03, 0.90,  1.30, -0.35, 0.80,
              12.0, 0.70,   60.0, 0.50, 0.50,   0, 0, 0,             14000.0, 0.50, -1.00,
              60.0, 0.50, 10000.0, 0.50,   2, 0.0040 },
            // TRANSISTOR : classe A discrète, H2 + H3 modérées, bas médium plein
            { Shaper::biasedTanh, 1.60, 0.08, 0, 0,     1.025, 0.92, 1.60, -0.25, 0.75,
              8.0, 0.70,    120.0, 0.60, 0.30,  0, 0, 0,             16000.0, 0.60, -0.40,
              100.0, 0.70, 10000.0, 0.70,  2, 0.0032 },
            // OP-AMP : propre jusqu'aux rails, puis écrêtage arrondi (harmoniques impaires)
            { Shaper::vcaKnee, 2.00, 0, 0.80, 0.0,      1.02, 1.0,   2.00, -0.15, 0.70,
              5.0, 0.70,    0, 0, 0,            0, 0, 0,             0, 0, 0,
              80.0, 0.707, 12000.0, 0.707, 2, 0.0025 },
            // NEVE VR LEGEND : entrée à transformateur, couleur dans le grave (fer), bosse vers 35 Hz,
            // aigus soyeux ; plateaux larges, le grave déborde un peu (creux / bosse)
            { Shaper::biasedTanh, 1.40, 0.06, 0, 0,     1.02, 0.92,  1.00, -0.50, 0.70,
              8.0, 0.60,    0, 0, 0,            35.0, 0.90, 0.60,    18000.0, 0.60, -0.50,
              60.0, 1.00, 12000.0, 0.60,   2, 0.0028 },
            // SSL 4000 G : amplis op 5534 + VCA (H2 dominante), grave serré, haut du spectre en avant ;
            // plateaux à dépassement (série G), HPF 18 dB/oct
            { Shaper::vcaKnee, 1.80, 0, 0.90, 0.029,    1.02, 0.95,  2.20, -0.10, 0.75,
              6.0, 0.70,    0, 0, 0,            0, 0, 0,             9000.0, 0.60, 0.35,
              100.0, 1.30, 8000.0, 1.10,   3, 0.0022 },
            // DIGITAL : console numérique en virgule flottante, transparente, sans diaphonie
            { Shaper::linear, 1.0, 0, 0, 0,             1.0, 1.0,    1.60, -0.25, 1.0,
              0, 0,         0, 0, 0,            0, 0, 0,             0, 0, 0,
              100.0, 0.707, 10000.0, 0.707, 2, 0.0 },
        };
        return s[std::clamp (m, 0, numModels - 1)];
    }

    //------------------------------------------------------------------ un canal de console (stéréo)
    struct Strip
    {
        int model = neve;
        bool bus = false, xfmr = true;
        double fs = 48000;
        Shaper pre, sum;
        Transformer xIn, xOut;
        Biquad respHp, respLs, respPk, respHs;
        Biquad hpf2, eqLo, eqHi;
        OnePole hpf1, xtalk;
        Biquad busDc;
        float lastHpf = -1, lastLo = 1000, lastHi = 1000;
        bool hpfOn = false, loOn = false, hiOn = false;

        void configure (int m, bool busMode, bool xfmrOn, double sampleRate)
        {
            model = m; bus = busMode; xfmr = xfmrOn; fs = sampleRate;
            const auto& S = spec (m);
            if (S.shaper == Shaper::biasedTanh) pre.setTanh (S.H, S.bias);
            else if (S.shaper == Shaper::vcaKnee) pre.setKnee (S.H, S.knee, S.h2);
            else pre.setLinear();
            sum = pre;
            xIn.prepare (fs, S.iron, S.ironHf);
            xOut.prepare (fs, S.iron * 1.2, S.ironHf * 0.6);
            if (S.hpF > 0) respHp.highPass (S.hpF, S.hpQ, fs); else respHp.setIdentity();
            if (S.lsF > 0) respLs.lowShelf (S.lsF, S.lsQ, S.lsDb, fs); else respLs.setIdentity();
            if (S.pkF > 0) respPk.peak (S.pkF, S.pkQ, S.pkDb, fs); else respPk.setIdentity();
            if (S.hsF > 0) respHs.highShelf (S.hsF, S.hsQ, S.hsDb, fs); else respHs.setIdentity();
            xtalk.set (2000.0, fs);
            busDc.highPass (5.0, 0.6, fs);
            lastHpf = -1; lastLo = lastHi = 1000;
            hpf2.setIdentity(); eqLo.setIdentity(); eqHi.setIdentity();
            hpfOn = loOn = hiOn = false;
            reset();
        }
        void reset()
        {
            xIn.reset(); xOut.reset();
            for (auto* b : { &respHp, &respLs, &respPk, &respHs, &hpf2, &eqLo, &eqHi, &busDc }) b->reset();
            hpf1.reset(); xtalk.reset();
        }
        // réglages (appelés une fois par bloc, valeurs déjà lissées)
        void setControls (float hpfHz, float loDb, float hiDb)
        {
            const auto& S = spec (model);
            if (std::abs (hpfHz - lastHpf) > 0.05f)
            {
                lastHpf = hpfHz;
                hpfOn = hpfHz > 20.5f;
                if (hpfOn)
                {
                    if (S.hpfOrder == 3) { hpf2.highPass (hpfHz, 1.0, fs); hpf1.set (hpfHz, fs); }   // Butterworth 3e ordre
                    else hpf2.highPass (hpfHz, 0.7071, fs);
                }
            }
            if (std::abs (loDb - lastLo) > 0.005f)
            {
                lastLo = loDb; loOn = std::abs (loDb) > 0.01f;
                if (loOn) eqLo.lowShelf (S.eqLoF, S.eqLoQ, loDb, fs);
            }
            if (std::abs (hiDb - lastHi) > 0.005f)
            {
                lastHi = hiDb; hiOn = std::abs (hiDb) > 0.01f;
                if (hiOn) eqHi.highShelf (S.eqHiF, S.eqHiQ, hiDb, fs);
            }
        }

        // une trame stéréo (l, r), dans le domaine de traitement (suréchantillonné ou non)
        inline void process (double& l, double& r)
        {
            const auto& S = spec (model);
            double v[2] = { l, r };
            for (int ch = 0; ch < 2; ++ch)
            {
                const double dr = ch == 0 ? 1.0 : S.tolDrive, bm = ch == 0 ? 1.0 : S.tolBias;
                double y = pre.process (v[ch], dr, bm);
                if (xfmr) y = xIn.process (y, ch, dr);
                if (! respHp.isIdentity()) y = respHp.process (y, ch);       // liaisons : retire aussi le continu de l'asymétrie
                if (! respLs.isIdentity()) y = respLs.process (y, ch);
                if (! respPk.isIdentity()) y = respPk.process (y, ch);
                if (! respHs.isIdentity()) y = respHs.process (y, ch);
                if (hpfOn) { y = hpf2.process (y, ch); if (S.hpfOrder == 3) y = hpf1.hp (y, ch); }
                if (loOn) y = eqLo.process (y, ch);
                if (hiOn) y = eqHi.process (y, ch);
                v[ch] = y;
            }
            if (bus)
            {
                // diaphonie capacitive du bus (monte avec la fréquence)
                if (S.crosstalk > 0.0)
                {
                    const double xl = xtalk.hp (v[0], 0) * S.crosstalk, xr = xtalk.hp (v[1], 1) * S.crosstalk;
                    v[0] += xr; v[1] += xl;
                }
                for (int ch = 0; ch < 2; ++ch)
                {
                    const double dr = (ch == 0 ? 1.0 : S.tolDrive) * S.busDrive;
                    double y = sum.process (v[ch], dr, ch == 0 ? 1.0 : S.tolBias);
                    if (xfmr) y = xOut.process (y, ch, 1.0);
                    else y = busDc.process (y, ch);                        // sans fer : liaison qui retire le continu
                    v[ch] = y;
                }
            }
            l = v[0]; r = v[1];
        }
    };
}
