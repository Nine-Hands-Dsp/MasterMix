#pragma once
#include <cmath>
#include <complex>
#include <algorithm>

//==============================================================================
//  QMix : calcul des filtres (partagé par le moteur audio et l'affichage)
//  Chaque bande est une cascade de sections décrites d'abord en analogique
//  (fréquence propre fn en Hz, fonction de transfert en s = j f / fn).
//  Trois façons de les passer en numérique :
//   - Zero Latency : transformée bilinéaire ; les cloches très
//     aiguës se resserrent près de Nyquist ;
//   - Analog : sections « appariées » (pôles analogiques transposés exactement,
//     zéros calculés pour retrouver le module analogique à 0 Hz, à fn et à
//     Nyquist) : plus de resserrement dans l'aigu, phase analogique, latence nulle ;
//   - Linear Phase : le module analogique exact sert de cible à un filtre RIF
//     symétrique (moteur dans PluginProcessor).
//  Toutes les sections numériques sont exécutées sous forme de filtres à
// variables d'état, très stables quand
//  tourne les réglages en temps réel. La courbe affichée utilise exactement la
//  même fonction de transfert que le moteur audio.
//==============================================================================
namespace qmix
{
    constexpr int kNumBands    = 24;
    constexpr int kMaxSections = 32;         // cloche à pente maximale : cloche + 2 paires de plateaux (ordres 13 et 14)
    constexpr double kPi = 3.14159265358979323846;

    enum BandType { bell = 0, lowShelf, highShelf, lowCut, highCut, notch, bandPass, tiltShelf, flatTilt, allPass, numTypes };
    inline const char* typeName (int t)
    {
        static const char* n[numTypes] = { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass", "Tilt Shelf", "Flat Tilt", "All Pass" };
        return n[std::clamp (t, 0, numTypes - 1)];
    }
    inline const char* typeShort (int t)
    {
        static const char* n[numTypes] = { "BELL", "LO SHELF", "HI SHELF", "LO CUT", "HI CUT", "NOTCH", "BAND PASS", "TILT", "FLAT TILT", "ALL PASS" };
        return n[std::clamp (t, 0, numTypes - 1)];
    }
    inline bool hasGain (int t)  { return t == bell || t == lowShelf || t == highShelf || t == tiltShelf || t == flatTilt; }
    inline bool hasSlope (int t) { return t != notch && t != flatTilt && t != allPass; }   // cloche : au-delà de 12 dB/oct, flancs raides
    inline bool hasQ (int t)     { return t != flatTilt; }
    inline bool canBeDynamic (int t) { return hasGain (t); }
    // bande dynamique en service : dynamique activée ET plage non nulle (une plage de 0 dB laisse la bande statique)
    inline bool dynActive (bool dyn, int t, double range) { return dyn && canBeDynamic (t) && std::abs (range) > 0.005; }

    // Pente continue : position 0..1 -> dB/oct (0 à 36 dB/oct sur 0..60 %, 36 à 48 sur 60..70 %, 48 à 96 sur 70..90 %,
    // puis « Brickwall »). Valeurs classiques au menu.
    constexpr double kBrickwall = 120.0;
    constexpr int kNumSlopes = 10;
    inline double slopeDbFromPos (double p)
    {
        p = std::clamp (p, 0.0, 1.0);
        if (p > 0.905) return kBrickwall;
        if (p <= 0.6) return 60.0 * p;
        if (p <= 0.7) return 36.0 + 120.0 * (p - 0.6);
        return std::min (96.0, 48.0 + 240.0 * (p - 0.7));
    }
    inline double slopePosFromDb (double db)
    {
        if (db >= kBrickwall - 1.0e-6) return 1.0;
        db = std::clamp (db, 0.0, 96.0);
        if (db <= 36.0) return db / 60.0;
        if (db <= 48.0) return 0.6 + (db - 36.0) / 120.0;
        return 0.7 + (db - 48.0) / 240.0;
    }
    inline double slopeMenuDb (int i) { static const double s[kNumSlopes] = { 6, 12, 18, 24, 30, 36, 48, 72, 96, kBrickwall }; return s[std::clamp (i, 0, kNumSlopes - 1)]; }
    inline bool isBrickwall (double db) { return db >= kBrickwall - 1.0e-6; }

    // Seuil de la dynamique : position 0..1 -> dB (−90 à −72 sur 0..10 %, −72 à −48 sur 10..20 %, −48 à 0 au-delà) ;
    // tout en haut : seuil automatique.
    inline bool threshIsAuto (double p) { return p >= 0.995; }
    inline double threshDbFromPos (double p)
    {
        p = std::clamp (p, 0.0, 1.0);
        if (p <= 0.1) return -90.0 + 180.0 * p;
        if (p <= 0.2) return -72.0 + 240.0 * (p - 0.1);
        return std::min (-0.6, -48.0 + 60.0 * (p - 0.2));
    }
    inline double threshPosFromDb (double db)
    {
        db = std::clamp (db, -90.0, -0.6);
        if (db <= -72.0) return (db + 90.0) / 180.0;
        if (db <= -48.0) return 0.1 + (db + 72.0) / 240.0;
        return 0.2 + (db + 48.0) / 60.0;
    }

    enum Placement { stereo = 0, left, right, mid, side, numPlacements };
    inline const char* placementName (int p) { static const char* n[numPlacements] = { "Stereo", "Left", "Right", "Mid", "Side" }; return n[std::clamp (p, 0, numPlacements - 1)]; }
    inline const char* placementShort (int p) { static const char* n[numPlacements] = { "ST", "L", "R", "M", "S" }; return n[std::clamp (p, 0, numPlacements - 1)]; }

    enum PhaseMode { zeroLatency = 0, analog, linearPhase, naturalPhase, numModes };
    inline const char* modeName (int m) { static const char* n[numModes] = { "Zero Latency", "Analog", "Linear Phase", "Natural Phase" }; return n[std::clamp (m, 0, numModes - 1)]; }

    //------------------------------------------------------------------ caractère du mode Analog (comportement de console)
    //  Clean   : les réglages tels quels (Q constant).
    //  Crisp   : Q proportionnel au gain sur les cloches (courbes larges aux petits gains, Q affiché atteint
    //            vers ±18 dB) ; plateaux plus raides avec léger creux / bosse au point de bascule.
    //  Vintage : cloches ET plateaux s'élargissent aux petits gains, de façon plus douce que Crisp.
    enum AnalogFlavour { flavourClean = 0, flavourCrisp, flavourVintage, numFlavours };
    inline const char* flavourName (int f) { static const char* n[numFlavours] = { "Clean", "Crisp", "Vintage" }; return n[std::clamp (f, 0, numFlavours - 1)]; }
    inline const char* flavourShort (int f) { static const char* n[numFlavours] = { "ANALOG", "CRISP", "VINTAGE" }; return n[std::clamp (f, 0, numFlavours - 1)]; }

    constexpr double kShelfQExp = 0.46975447;         // plateaux : résonance = Q affiché ^ (5 ln 2 / ln 1600), soit 2^±2,5 en bout de course
    inline double flavourQ (int flavour, int type, double q, double db)
    {
        const double x = std::min (1.0, std::abs (db) / 18.0);           // part du gain maximal des deux consoles (±18 dB)
        switch (flavour)
        {
            case flavourCrisp:
                if (type == 0 /*bell*/)                 return q * (0.4 + 0.6 * std::pow (x, 0.8));
                if (type == 1 || type == 2 /*shelves*/) return q * std::pow (1.6, 1.0 / kShelfQExp);
                return q;
            case flavourVintage:
                if (type == 0) return q * (0.55 + 0.45 * x);
                if (type == 1 || type == 2) return q * std::pow (0.55 + 0.45 * x, 1.0 / kShelfQExp);
                return q;
            default: return q;
        }
    }

    //------------------------------------------------------------------ une section
    //  2e ordre : H(s) = m0 + (m1 s + m2) / (s² + k s + 1)
    //  1er ordre : H(s) = m0 + m2 / (1 + s)
    //  s = j f / fn en analogique ; en numérique, s = j tan(pi f / fs) / g
    struct Section
    {
        bool firstOrder = false;
        double fn = 1000.0;                               // fréquence propre analogique (Hz)
        double g = 0.0, k = 1.0, m0 = 1.0, m1 = 0.0, m2 = 0.0;
    };

    struct Design
    {
        int n = 0;
        Section s[kMaxSections];
    };

    inline double prewarp (double hz, double fs) { return std::tan (kPi * std::min (hz, fs * 0.4999) / fs); }

    // Conception analogique d'une bande : fréquence (Hz), gain (dB), Q, type, pente (index)
    //  Convention de Q (comme les grands égaliseurs de mixage) : le Q affiché vaut √2 fois le Q « classique »
    //  des filtres : Q = 1 donne une coupe Butterworth sans bosse, un plateau sans dépassement et une cloche
    //  d'une octave de large. Mesuré : cloches, plateaux, coupes, notch, passe-bande et tilt suivent tous ce
    //  rapport (écart < 0,1 dB sur toute la course de Q et de gain).
    constexpr double kQScale = 0.70710678118654752;
    // Flat Tilt : bas de la droite (Hz), écart entre deux plateaux (octaves) ; la pente est limitée pour ne jamais pousser de plus
    // de 30 dB un bord du spectre (20 Hz ou dix octaves plus haut)
    constexpr double kFlatTiltEnd = 20480.0, kFlatTiltLow = 3.5355339059, kFlatTiltStep = 2.5;
    constexpr int kFlatTiltSections = 6;
    inline double flatTiltSlope (double hz, double db)                    // dB par octave
    {
        const double s = db / 5.0;
        if (s < 0.0) return hz > 20.0 ? std::max (s, -30.0 / std::log2 (hz / 20.0)) : s;
        return hz < kFlatTiltEnd ? std::min (s, 30.0 / std::log2 (kFlatTiltEnd / hz)) : s;
    }

    //------------------------------------------------------------------ prototypes de Butterworth d'ordre n quelconque
    //  Ordre non entier : l paires complètes d'angle (n − 1 − 2i) / n × 90°, plus un étage incomplet qui se referme
    //  exactement sur les ordres entiers voisins. Une seule famille sert aux coupes, plateaux, cloches et passe-bande.
    constexpr double kMinK = 1.41421356237309505 / 40.0;     // amortissement minimal d'une paire (Q classique 28,3)
    constexpr int kMaxPairs = 9;
    inline bool splitOrder (double& n, int& l, double& fr)    // n = l + fr ; vrai si l'ordre n'est pas entier
    {
        l = (int) std::floor (n + 1.0e-6); fr = n - l;
        if (fr < 1.0e-3) { fr = 0.0; n = l; return false; }
        return true;
    }
    inline double pairK (double n, int i) { return 2.0 * std::cos ((n - 1.0 - 2.0 * i) / n * kPi * 0.5); }

    // section générale (n2 s² + n1 s + n0) / (d2 s² + d1 s + d0), s relatif à hz
    inline void addGeneral (Design& d, double hz, double n2, double n1, double n0, double d2, double d1, double d0)
    {
        const double rho = std::sqrt (d0 / d2);
        auto& s = d.s[d.n++]; s.firstOrder = false; s.fn = hz * rho; s.k = d1 * rho / d0;
        s.m0 = n2 * rho * rho / d0; s.m1 = n1 * rho / d0 - s.m0 * s.k; s.m2 = n0 / d0 - s.m0;
    }
    // (n1 s + n0) / (d1 s + d0)
    inline void addGeneral1 (Design& d, double hz, double n1, double n0, double d1, double d0)
    {
        auto& s = d.s[d.n++]; s.firstOrder = true; s.fn = hz * d0 / d1; s.k = 1.0; s.m0 = n1 / d1; s.m1 = 0.0; s.m2 = n0 / d0 - s.m0;
    }

    // Où poser un étage du prototype (variable x) : grave / aigu d'une coupe ou d'un plateau, ou bande centrée sur hz
    //   along  : x = s            (coupe-bas, plateau bas)
    //   invert : x = 1 / s        (coupe-haut, plateau haut)
    //   band   : x = q (s + 1/s)  (cloche, passe-bande)
    enum Axis { along = 0, invert, band };
    struct Place { Axis axis; double hz, q; };

    // étage du 1er ordre (n1 x + n0) / (d1 x + d0)
    inline void put1 (Design& d, const Place& p, double n1, double n0, double d1, double d0)
    {
        if (p.axis == along)       addGeneral1 (d, p.hz, n1, n0, d1, d0);
        else if (p.axis == invert) addGeneral1 (d, p.hz, n0, n1, d0, d1);
        else                       addGeneral (d, p.hz, n1 * p.q, n0, n1 * p.q, d1 * p.q, d0, d1 * p.q);
    }
    // racines s d'un facteur x² + k r x + r² (paire complexe) sur l'axe « band » : module et partie réelle des deux paires
    struct Split { double re1, mag1, re2, mag2; };
    inline Split splitBand (double k, double r, double q)
    {
        const std::complex<double> pole (-r * k * 0.5, r * std::sqrt (std::max (0.0, 1.0 - k * k * 0.25)));
        const auto b = pole / q, disc = std::sqrt (b * b - 4.0);
        auto s1 = (b + disc) * 0.5; if (std::abs (s1) < 1.0) s1 = (b - disc) * 0.5;       // |s1| >= 1, l'autre vaut 1 / s1
        const auto s2 = 1.0 / s1;
        return { s1.real(), std::norm (s1), s2.real(), std::norm (s2) };
    }
    // plateau du 2e ordre (x² + k r x + r²) / (x² + (k / r) x + 1 / r²)
    inline void putShelfPair (Design& d, const Place& p, double k, double r)
    {
        const double i = 1.0 / r;
        if (p.axis == along)       { addGeneral (d, p.hz, 1.0, k * r, r * r, 1.0, k * i, i * i); return; }
        if (p.axis == invert)      { addGeneral (d, p.hz, r * r, k * r, 1.0, i * i, k * i, 1.0); return; }
        if (k * k >= 4.0)                                                                  // racines réelles : deux cloches
        {
            const double w = std::sqrt (k * k * 0.25 - 1.0), a = k * 0.5 - w, b = k * 0.5 + w;
            put1 (d, p, 1.0, a * r, 1.0, a * i); put1 (d, p, 1.0, b * r, 1.0, b * i); return;
        }
        const auto z = splitBand (k, r, p.q), o = splitBand (k, i, p.q);
        addGeneral (d, p.hz, 1.0, -2.0 * z.re1, z.mag1, 1.0, -2.0 * o.re1, o.mag1);
        addGeneral (d, p.hz, 1.0, -2.0 * z.re2, z.mag2, 1.0, -2.0 * o.re2, o.mag2);
    }

    // Plateau de gain db (côté x petit) et d'ordre n ; res : résonance de la paire la plus aiguë. scale : gain ajouté.
    inline void addShelf (Design& d, const Place& p, double db, double n, double res, double scale = 1.0)
    {
        int l; double fr; const bool part = splitOrder (n, l, fr);
        const double g = std::pow (10.0, db / 20.0), up = std::pow (g, 1.0 / (2.0 * n));
        const int first = d.n;
        for (int i = 0; i < l / 2; ++i) putShelfPair (d, p, pairK (n, i) / (i == 0 ? res : 1.0), up);
        if ((l & 1) == 0) { if (part) { const double r = std::pow (up, fr); put1 (d, p, 1.0, r, 1.0, 1.0 / r); } }
        else if (! part)  put1 (d, p, 1.0, up, 1.0, 1.0 / up);
        else
        {
            const double e = std::pow (g, (1.0 + fr) / (4.0 * n));
            double k = std::pow (e + 1.0 / e, 1.0 - fr) * std::pow (2.0 * std::cos (kPi * 0.5 / (l + 1)), fr);
            if (l == 1) k /= 1.0 - fr + fr * res;
            putShelfPair (d, p, k, e);
        }
        if (scale != 1.0) { auto& s = d.s[first]; s.m0 *= scale; s.m1 *= scale; s.m2 *= scale; }
    }

    constexpr int kGentleSteps = 6;                            // sous 6 dB/oct : un palier tous les 2,5 octaves
    constexpr double kUseLow = 4.0, kUseHigh = 150000.0;       // paliers hors de cette bande : sans effet (sinon ils amplifient l'infra-grave)
    // palier (x + z) / (x + p) d'une pente douce, normalisé à 1 loin de l'atténuation
    inline void putLift (Design& d, const Place& pl, double z, double p)
    {
        if (pl.axis == along)
        {
            const double lo = std::min (1.0, kUseLow / pl.hz); addGeneral1 (d, pl.hz, 1.0, std::max (z, lo), 1.0, std::max (p, lo)); return;
        }
        if (pl.axis == invert)                                 // (1 + z s) / (1 + p s)
        {
            const double lo = std::min (1.0, pl.hz / kUseHigh); addGeneral1 (d, pl.hz, std::max (z, lo), 1.0, std::max (p, lo), 1.0); return;
        }
        // bande : (1 + z y) / (1 + p y), y = q (s + 1 / s)
        const double kz = 1.0 / (z * pl.q), kp = 1.0 / (p * pl.q);
        if (kz <= 2.0) { put1 (d, pl, z, 1.0, p, 1.0); return; }
        const double fl = std::min (1.0, kUseLow / pl.hz), fh = std::max (1.0, kUseHigh / pl.hz);
        const double zh = 0.5 * (kz + std::sqrt (kz * kz - 4.0)), ph = 0.5 * (kp + std::sqrt (kp * kp - 4.0));
        const double zl = std::max (1.0 / zh, fl), ql = std::max (1.0 / ph, fl), zc = std::min (zh, fh), pc = std::min (ph, fh);
        const double c = z / p * (zh / ph) * (pc / zc);        // même gain au milieu de la bande
        addGeneral (d, pl.hz, c, c * (zl + zc), c * zl * zc, 1.0, ql + pc, ql * pc);
    }
    // coupe du prototype (x petit atténué) d'ordre n : x² / (x² + k x + 1)..., −3 dB à x = 1 quel que soit l'ordre
    inline void addCut (Design& d, const Place& p, double n, double qShown)
    {
        // x² + a k x au numérateur
        auto pair = [&] (double k, double a)
        {
            if (p.axis == along)  { addGeneral (d, p.hz, 1.0, a * k, 0.0, 1.0, k, 1.0); return; }
            if (p.axis == invert) { addGeneral (d, p.hz, 0.0, a * k, 1.0, 1.0, k, 1.0); return; }
        };
        if (n < 1.0 - 1.0e-6)
        {
            const double nu = n * 6.0 / 6.0205999132796239, D = std::pow (2.0, 2.5);
            put1 (d, p, 1.0, 0.0, 1.0, 1.0);
            for (int i = 0; i < kGentleSteps; ++i) putLift (d, p, std::pow (D, -(i + nu)), std::pow (D, -(i + 1.0)));
            return;
        }
        int l; double fr; const bool part = splitOrder (n, l, fr);
        double prod = 1.0;                                     // produit des k² des paires complètes, sans le Q
        for (int i = 0; i < l / 2; ++i)
        {
            const double k = pairK (n, i); prod *= k * k;
            pair (std::max (kMinK, k / (i == 0 ? qShown : 1.0)), 0.0);
        }
        if ((l & 1) == 0) { if (part) put1 (d, p, 1.0, std::sqrt (std::max (0.0, prod - 1.0)), 1.0, 1.0); }
        else if (! part)  put1 (d, p, 1.0, 0.0, 1.0, 1.0);
        else
        {
            const double k = pairK (n, l / 2), a = std::sqrt (std::max (0.0, 0.5 * prod - 1.0 / (k * k)));
            pair (std::max (kMinK, l == 1 ? k / (1.0 - fr + fr * qShown) : k), a);
        }
    }

    // Brickwall des coupes : filtre elliptique d'ordre 12 (ondulation 0,024 dB, plancher −90 dB), insensible au Q.
    // { zéro, amortissement, pulsation propre } de chaque paire, coupure à 1.
    constexpr int kWallPairs = 6;
    inline void addWall (Design& d, bool hp, double hz)
    {
        static const double T[kWallPairs][3] = {
            { 6.2580827908, 0.7724940860, 0.4379832627 }, { 2.2475026807, 0.5983870436, 0.6346081788 },
            { 1.5345188525, 0.3812559513, 0.8145273518 }, { 1.2836986545, 0.2121756198, 0.9276284388 },
            { 1.1801751937, 0.1022642684, 0.9877507701 }, { 1.1411796884, 0.0300133127, 1.0130061188 } };
        for (const auto& t : T)
        {
            const double w2 = t[2] * t[2], g = w2 / (t[0] * t[0]);
            if (hp) addGeneral (d, hz, w2, 0.0, g, w2, t[1], 1.0);
            else    addGeneral (d, hz, g, 0.0, w2, 1.0, t[1], w2);
        }
    }

    // Passe-bande : coupe-haut d'ordre n par côté, posé sur l'axe « bande » (Q classique q)
    inline double bandOrder (double slopeDb) { return isBrickwall (slopeDb) ? 8.0 : slopeDb / 12.0; }
    inline double shelfOrder (double slopeDb) { return isBrickwall (slopeDb) ? 16.0 : std::max (1.0, slopeDb / 6.0); }
    inline void addBandPass (Design& d, double hz, double q, double n)
    {
        const Place p { band, hz, q };
        if (n < 1.0 - 1.0e-6)
        {
            const double nu = n * 6.0 / 6.0205999132796239, D = std::pow (2.0, 2.5);
            put1 (d, p, 0.0, 1.0, 1.0, 1.0);
            for (int i = 0; i < kGentleSteps; ++i) putLift (d, p, std::pow (D, -(i + nu)), std::pow (D, -(i + 1.0)));
            return;
        }
        // (1 + z x) / (x² + k x + 1)
        auto pair = [&] (double k, double z)
        {
            if (k * k >= 4.0)
            {
                const double w = std::sqrt (k * k * 0.25 - 1.0), a = k * 0.5 - w, b = k * 0.5 + w;
                put1 (d, p, z, 1.0, 1.0 / a, 1.0); put1 (d, p, 0.0, 1.0, 1.0 / b, 1.0); return;
            }
            const auto o = splitBand (k, 1.0, q);
            if (z == 0.0)
            {
                // numérateur s² / q² partagé entre les deux paires : deux passe-bande
                addGeneral (d, hz, 0.0, 1.0 / q, 0.0, 1.0, -2.0 * o.re1, o.mag1);
                addGeneral (d, hz, 0.0, 1.0 / q, 0.0, 1.0, -2.0 * o.re2, o.mag2);
                return;
            }
            addGeneral (d, hz, z, 1.0 / q, z, 1.0, -2.0 * o.re1, o.mag1);
            addGeneral (d, hz, 0.0, 1.0 / q, 0.0, 1.0, -2.0 * o.re2, o.mag2);
        };
        int l; double fr; const bool part = splitOrder (n, l, fr);
        double prod = 1.0;
        for (int i = 0; i < l / 2; ++i) { const double k = pairK (n, i); prod *= k * k; pair (k, 0.0); }
        if ((l & 1) == 0) { if (part) put1 (d, p, std::sqrt (std::max (0.0, prod - 1.0)), 1.0, 1.0, 1.0); }
        else if (! part)  put1 (d, p, 0.0, 1.0, 1.0, 1.0);
        else { const double k = pairK (n, l / 2); pair (k, k * std::sqrt (std::max (0.0, 0.5 * prod - 1.0 / (k * k)))); }
    }

    // clé de structure (nombre et nature des sections) : quand elle change, la bande passe par un court fondu
    inline int slopeKey (int type, double slopeDb)
    {
        double n = 0.0;
        if (type == 0 || type == 6)                      n = type == 0 ? std::max (1.0, bandOrder (slopeDb)) : bandOrder (slopeDb);
        else if (type == 1 || type == 2 || type == 7)    n = shelfOrder (slopeDb);
        else if (type == 3 || type == 4)                 { if (isBrickwall (slopeDb)) return 90; n = slopeDb / 6.0; }
        else return 0;
        if (type == 6 ? n < 0.008 : slopeDb < 0.05) return 1;
        if (n < 1.0 - 1.0e-6) return 2;
        int l; double fr; const bool part = splitOrder (n, l, fr); return 3 + l * 2 + (part ? 1 : 0);
    }

    inline Design designAnalog (int type, double hz, double db, double qShown, double slopeDb)
    {
        Design d;
        qShown = std::clamp (qShown, 0.025, 40.0);
        const double q = qShown * kQScale;
        const double res = std::pow (qShown, kShelfQExp);          // résonance des plateaux
        auto add2 = [&] (double fn, double k, double m0, double m1, double m2)
        {
            auto& s = d.s[d.n++]; s.firstOrder = false; s.fn = fn; s.k = k; s.m0 = m0; s.m1 = m1; s.m2 = m2;
        };
        switch (type)
        {
            case bell:      addShelf (d, { band, hz, q }, db, std::max (1.0, bandOrder (slopeDb)), 1.0); break;   // plateau posé sur l'axe « bande »
            case lowShelf:  addShelf (d, { along,  hz, 1.0 }, db, shelfOrder (slopeDb), res); break;
            case highShelf: addShelf (d, { invert, hz, 1.0 }, db, shelfOrder (slopeDb), res); break;
            case notch:     add2 (hz, 1.0 / q, 1.0, -1.0 / q, 0.0); break;
            case bandPass:  if (bandOrder (slopeDb) >= 0.008) addBandPass (d, hz, q, bandOrder (slopeDb)); break;  // pente 0 : plat
            case allPass:   add2 (hz, 1.0 / q, 1.0, -2.0 / q, 0.0); break;
            case tiltShelf:                                        // -gain dans le grave, +gain dans l'aigu, pivot sur la fréquence
                addShelf (d, { invert, hz, 1.0 }, 2.0 * db, shelfOrder (slopeDb), res, std::pow (10.0, -db / 20.0));
                break;
            case flatTilt:                                         // pente de gain/5 dB par octave sur tout le spectre, 0 dB à la fréquence
            {
                const double slope = flatTiltSlope (hz, db), h = std::pow (10.0, slope * kFlatTiltStep / 20.0);
                const double c = std::pow (10.0, slope * std::log2 (kFlatTiltLow / hz) / 20.0);
                for (int i = 0; i < kFlatTiltSections; ++i)              // un plateau d'ordre 1 toutes les deux octaves et demie
                {
                    const double fc = kFlatTiltLow * std::pow (2.0, kFlatTiltStep * (i + 0.5));
                    auto& s = d.s[d.n++]; s.firstOrder = true; s.fn = fc * std::sqrt (h);
                    const double sc = i == 0 ? c : 1.0;
                    s.m0 = sc * h; s.m2 = sc * (1.0 - h);
                }
                break;
            }
            case lowCut:
            case highCut:
                if (isBrickwall (slopeDb)) addWall (d, type == lowCut, hz);
                else if (slopeDb >= 0.05)  addCut (d, { type == lowCut ? along : invert, hz, 1.0 }, slopeDb / 6.0, qShown);   // pente 0 : plat
                break;
            default: break;
        }
        return d;
    }

    // réponse analogique exacte d'une section / d'une conception (f en Hz)
    inline std::complex<double> sectionAnalog (const Section& s, double f)
    {
        const std::complex<double> sj (0.0, f / s.fn);
        if (s.firstOrder) return s.m0 + s.m2 / (1.0 + sj);
        return s.m0 + (s.m1 * sj + s.m2) / (sj * sj + s.k * sj + 1.0);
    }
    inline double analogMag2 (const Design& d, double f)
    {
        double m = 1.0;
        for (int i = 0; i < d.n; ++i) m *= std::norm (sectionAnalog (d.s[i], f));
        return m;
    }

    //------------------------------------------------------------------ passage en numérique
    // bilinéaire (Zero Latency)
    inline void toBilinear (Design& d, double fs)
    {
        for (int i = 0; i < d.n; ++i) d.s[i].g = prewarp (d.s[i].fn, fs);
    }

    // biquad numérique (a0 = 1) -> SVF équivalent exact
    inline void biquadToSvf (Section& s, double b0, double b1, double b2, double a1, double a2)
    {
        const double g = std::sqrt (std::max (1.0e-18, (1.0 + a1 + a2) / std::max (1.0e-18, 1.0 - a1 + a2)));
        const double D = 4.0 / std::max (1.0e-18, 1.0 - a1 + a2);
        const double k = (1.0 - a2) * D / (2.0 * g);
        const double X = D * (b0 + b2) * 0.5, Y = D * b1 * 0.5;
        const double N0 = (X + Y) * 0.5 / (g * g), N2 = (X - Y) * 0.5, N1 = D * (b0 - b2) * 0.5 / g;
        s.g = g; s.k = k; s.m0 = N2; s.m1 = N1 - N2 * k; s.m2 = N0 - N2;
    }

    //------------------------------------------------------------------ mode « Analog » : sections appariées au module analogique
    //  Plusieurs façons d'apparier une section ; pour chaque section on garde celle qui colle le mieux
    //  au prototype analogique (écart mesuré de 20 Hz à Nyquist). Écart typique < 0,1 dB, et < 0,8 dB pour
    //  une cloche ou un plateau extrême à 18 kHz (contre plusieurs dizaines de dB en bilinéaire).
    struct BQ { double b0, b1, b2, a1, a2; };

    inline void polesOf (double k, double w0, double& a1, double& a2)     // pôles analogiques transposés exactement
    {
        const double z = k * 0.5;
        a1 = z <= 1.0 ? -2.0 * std::exp (-z * w0) * std::cos (std::sqrt (1.0 - z * z) * w0)
                      : -2.0 * std::exp (-z * w0) * std::cosh (std::sqrt (z * z - 1.0) * w0);
        a2 = std::exp (-2.0 * z * w0);
    }
    inline double phi1 (double w) { const double v = std::sin (w * 0.5); return v * v; }

    // zéros : module apparié à 0 Hz, à fn et à Nyquist
    inline BQ match3 (const Section& s, double fs, double a1, double a2, double w0)
    {
        const double A0 = (1 + a1 + a2) * (1 + a1 + a2), A1 = (1 - a1 + a2) * (1 - a1 + a2), A2 = -4 * a2;
        const double p1 = phi1 (w0), p0 = 1 - p1, p2 = 4 * p0 * p1;
        const double H0 = std::norm (s.m0 + s.m2), HN = std::norm (sectionAnalog (s, fs * 0.5)), HW = std::norm (sectionAnalog (s, w0 * fs / (2 * kPi)));
        const double B0 = H0 * A0, B1 = HN * A1, B2 = (HW * (A0 * p0 + A1 * p1 + A2 * p2) - B0 * p0 - B1 * p1) / std::max (1e-30, p2);
        const double sB0 = std::sqrt (B0), sB1 = std::sqrt (B1), W = 0.5 * (sB0 + sB1), b1 = 0.5 * (sB0 - sB1);
        const double b0 = 0.5 * (W + std::sqrt (std::max (0.0, W * W + B2))), b2 = W - b0;
        return { b0, b1, b2, a1, a2 };
    }
    // zéros : moindres carrés sur l'écart relatif (0 Hz exact)
    inline bool fitNum (const Section& s, double fs, double a1, double a2, double w0, BQ& out)
    {
        const double A0 = (1 + a1 + a2) * (1 + a1 + a2), A1 = (1 - a1 + a2) * (1 - a1 + a2), A2 = -4 * a2;
        const double B0 = std::norm (s.m0 + s.m2) * A0;
        double S11 = 0, S12 = 0, S22 = 0, R1 = 0, R2 = 0;
        constexpr int M = 48;
        const double wlo = std::max (1e-4, w0 * 0.1);
        const double step = std::pow (kPi / wlo, 1.0 / (M - 1));
        // |H(jΩ)|² en réel (sans nombres complexes) : N = m0 s² + (m0 k + m1) s + m0 + m2
        const double n2 = s.m0, n1 = s.m0 * s.k + s.m1, n0 = s.m0 + s.m2, toOmega = fs / (2 * kPi * s.fn);
        double w = wlo;
        for (int i = 0; i < M; ++i, w *= step)
        {
            const double p1 = phi1 (w), p0 = 1 - p1, p2 = 4 * p0 * p1;
            const double om = w * toOmega, om2 = om * om;
            const double nr = n0 - n2 * om2, ni = n1 * om, dr = 1.0 - om2, di = s.k * om;
            const double T = (nr * nr + ni * ni) / (dr * dr + di * di) * (A0 * p0 + A1 * p1 + A2 * p2);
            if (T < 1e-20) continue;
            const double wt = 1.0 / (T * T), y = T - B0 * p0;
            S11 += p1 * p1 * wt; S12 += p1 * p2 * wt; S22 += p2 * p2 * wt; R1 += p1 * y * wt; R2 += p2 * y * wt;
        }
        const double det = S11 * S22 - S12 * S12;
        if (std::abs (det) < 1e-300) return false;
        const double B1 = (R1 * S22 - R2 * S12) / det, B2 = (S11 * R2 - S12 * R1) / det;
        if (B1 < 0) return false;
        const double sB0 = std::sqrt (B0), sB1 = std::sqrt (B1), W = 0.5 * (sB0 + sB1), b1 = 0.5 * (sB0 - sB1);
        if (W * W + B2 < 0) return false;
        const double b0 = 0.5 * (W + std::sqrt (W * W + B2));
        out = { b0, b1, W - b0, a1, a2 };
        return true;
    }
    // section inverse (pour une section qui creuse : on apparie l'inverse, dont les pôles sont bien placés)
    inline Section inverseAnalog (const Section& s)
    {
        const double n2 = s.m0, n1 = s.m0 * s.k + s.m1, n0 = s.m0 + s.m2;
        const double r = std::sqrt (n0 / n2);
        Section o; o.firstOrder = false; o.fn = s.fn * r; o.k = n1 / std::sqrt (n0 * n2);
        o.m0 = r * r / n0; o.m1 = s.k * r / n0 - o.m0 * o.k; o.m2 = 1.0 / n0 - o.m0;
        return o;
    }
    inline bool isCutSection (const Section& s)
    {
        const double n2 = s.m0, n0 = s.m0 + s.m2, n1 = s.m0 * s.k + s.m1;
        return ! s.firstOrder && n2 > 1e-9 && n0 > 1e-9 && n1 > 1e-12 && std::abs (sectionAnalog (s, s.fn)) < 0.999;
    }
    inline bool isHpSection (const Section& s)    { return ! s.firstOrder && s.m0 > 0.0 && std::abs (s.m2 / s.m0 + 1) < 1e-9 && std::abs (s.m1 / s.m0 + s.k) < 1e-9 * (1.0 + s.k); }
    inline bool isLpSection (const Section& s)    { return ! s.firstOrder && s.m0 == 0.0 && s.m1 == 0.0; }
    inline bool isNotchSection (const Section& s) { return ! s.firstOrder && s.m0 > 0 && s.m0 + s.m2 > 0 && std::abs (s.m0 * s.k + s.m1) < 1e-12; }

    enum MatchKind { mkBilinear = 0, mkMatch3, mkInvMatch3, mkInvFit, mkFit, mkHpNyq, mkHpW0, mkNotch, mkLpV, mkHpV, mkHpReal, mkSplit, mkSplitInv, mkNumKinds, mkSplitBilinear };

    // zéros résonants plus graves que les pôles (plateau haut à Q élevé) : l'inverse de la section s'apparie bien mieux
    inline bool hasDip (const Section& s)
    {
        const double z1 = s.m0 * s.k + s.m1, z0 = s.m0 + s.m2;
        return ! s.firstOrder && s.m0 > 0.0 && z0 > 0.0 && z0 < s.m0 && z1 > 0.0 && z1 * z1 < s.m0 * z0;
    }

    inline bool kindApplies (const Section& s, int kind)
    {
        if (s.firstOrder) return kind == mkBilinear || kind == mkMatch3 || (kind == mkInvMatch3 && s.m0 > 0.0 && s.m0 + s.m2 > 0.0);
        switch (kind)
        {
            case mkInvMatch3: case mkInvFit: return isCutSection (s) || hasDip (s);
            case mkHpNyq: case mkHpW0: case mkHpV: return isHpSection (s);
            case mkHpReal: return isHpSection (s) && s.k > 2.0;
            case mkSplit: case mkSplitInv: return s.k > 2.05;
            case mkNotch:                    return isNotchSection (s);
            case mkLpV:                      return isLpSection (s);
            default:                         return true;
        }
    }

    // une section numérique pour une façon d'apparier ; false si elle ne convient pas
    inline bool matchAs (Section& s, double fs, int kind)
    {
        if (kind == mkBilinear) { s.g = prewarp (s.fn, fs); return true; }
        if (s.firstOrder)
        {
            const bool inv = kind == mkInvMatch3;                           // l'inverse : son pôle est le zéro de la section
            const double w0 = std::min (2.0 * kPi * s.fn * (inv ? (s.m0 + s.m2) / s.m0 : 1.0) / fs, 0.97 * kPi);
            double a1 = -std::exp (-w0);
            double H0 = std::abs (s.m0 + s.m2), HN = std::abs (sectionAnalog (s, fs * 0.5));
            if (inv) { H0 = 1.0 / H0; HN = 1.0 / HN; }
            const double sB0 = H0 * (1.0 + a1), sB1 = HN * (1.0 - a1);
            double b0 = 0.5 * (sB0 + sB1), b1 = 0.5 * (sB0 - sB1);
            if (inv)
            {
                if (std::abs (b0) < 1.0e-15 || std::abs (b1) >= 0.9999 * std::abs (b0)) return false;
                const double pa = b1 / b0, nb = a1 / b0; b0 = 1.0 / b0; b1 = nb; a1 = pa;
            }
            const double g = (1.0 + a1) / (1.0 - a1);
            const double N0 = (b0 + b1) * (1.0 + g) * 0.5 / g, N1 = (b0 - b1) * (1.0 + g) * 0.5;
            s.g = g; s.m0 = N1; s.m2 = N0 - N1;
            return true;
        }
        const bool inv = kind == mkInvMatch3 || kind == mkInvFit;
        const Section t = inv ? inverseAnalog (s) : s;
        const double w0 = std::min (2.0 * kPi * t.fn / fs, 0.97 * kPi);
        double a1, a2; polesOf (t.k, w0, a1, a2);
        BQ q;
        switch (kind)
        {
            case mkFit: case mkInvFit: if (! fitNum (t, fs, a1, a2, w0, q)) return false; break;
            case mkHpNyq: { const double c = std::abs (sectionAnalog (t, fs * 0.5)) * (1 - a1 + a2) / 4.0; q = { c, -2 * c, c, a1, a2 }; break; }
            case mkHpW0:
            {
                const double p1 = phi1 (w0), p0 = 1 - p1, p2 = 4 * p0 * p1;
                const double A0 = (1 + a1 + a2) * (1 + a1 + a2), A1 = (1 - a1 + a2) * (1 - a1 + a2), A2 = -4 * a2;
                const double c = std::sqrt (std::norm (sectionAnalog (t, w0 * fs / (2 * kPi))) * (A0 * p0 + A1 * p1 + A2 * p2)) / (4 * p1);
                q = { c, -2 * c, c, a1, a2 }; break;
            }
            case mkNotch:
            {
                const double wz = std::min (2.0 * kPi * t.fn * std::sqrt ((t.m0 + t.m2) / t.m0) / fs, 0.999 * kPi);
                const double c = std::abs (t.m0 + t.m2) * (1 + a1 + a2) / std::max (1e-12, 2.0 - 2.0 * std::cos (wz));
                q = { c, -2.0 * std::cos (wz) * c, c, a1, a2 }; break;
            }
            case mkHpV:
            {
                // coupe-bas défini par son asymptote grave et son niveau à fs / 4 et fs / 2 (coupures très hautes, Q très bas)
                const double wa = 2.0 * kPi * t.fn / fs;
                const double HM = std::abs (sectionAnalog (t, fs * 0.25)), HN = std::abs (sectionAnalog (t, fs * 0.5));
                const double r0 = wa * wa / t.m0, r1 = 4.0 / HN, A2 = 4.0 / (HM * HM) - 0.5 * (r0 * r0 + r1 * r1);
                const double al = 0.25 * A2, be = r0 + r1, disc = 0.25 * be * be + 4.0 * al;
                if (disc < 0.0) return false;
                const double c = std::abs (al) < 1.0e-9 * be * be ? 2.0 / be : (-0.5 * be + std::sqrt (disc)) / (2.0 * al);
                a2 = -c * c * al; a1 = 0.5 * c * (r0 - r1);
                if (! (c > 0.0) || std::abs (a2) >= 0.9999 || std::abs (a1) >= 0.9999 * (1.0 + a2)) return false;
                q = { c, -2 * c, c, a1, a2 }; break;
            }
            case mkSplit: case mkSplitInv: case mkSplitBilinear:
            {
                // pôles réels éloignés (très amorti, bande très large) : deux étages du 1er ordre appariés séparément,
                // un grave et un aigu, puis réunis
                const double n2 = t.m0, n1 = t.m0 * t.k + t.m1, n0 = t.m0 + t.m2;
                const double rp = t.k > 2.0 ? std::sqrt (t.k * t.k * 0.25 - 1.0) : -1.0, dz = n1 * n1 - 4.0 * n2 * n0;
                if (rp < 0.0 || dz < 0.0 || n1 < 0.0 || n0 < 0.0 || n2 < 0.0) return false;
                const double ph = t.k * 0.5 + rp, pl = 1.0 / ph;
                const double qz = 0.5 * (n1 + std::sqrt (dz));                          // n2 s² + n1 s + n0 = (n2 s + qz)(s + n0 / qz)
                if (qz < 1.0e-14 && n2 < 1.0e-14) return false;
                Section lo, hi; lo.firstOrder = hi.firstOrder = true; lo.k = hi.k = 1.0;
                lo.fn = t.fn * pl; lo.m0 = 1.0; lo.m2 = (qz > 1.0e-14 ? n0 / qz : 0.0) / pl - 1.0;   // (s + zl) / (s + pl)
                hi.fn = t.fn * ph; hi.m0 = n2; hi.m2 = qz / ph - n2;                                    // (n2 s + qz) / (s + ph)
                const int base = kind == mkSplitBilinear ? mkBilinear : mkMatch3;
                if (! matchAs (lo, fs, base)) return false;
                if (! matchAs (hi, fs, kind == mkSplitInv && hi.m0 > 0.0 && hi.m0 + hi.m2 > 0.0 ? mkInvMatch3 : base)) return false;
                // retour en z : m0 + m2 / (1 + s / g), s = (1 − z⁻¹) / (1 + z⁻¹)
                auto toZ = [] (const Section& x, double& b0, double& b1, double& a)
                {
                    const double d = 1.0 / (1.0 + x.g); a = (x.g - 1.0) * d;
                    b0 = (x.m0 + (x.m0 + x.m2) * x.g) * d; b1 = ((x.m0 + x.m2) * x.g - x.m0) * d;
                };
                double l0, l1, la, h0, h1, ha; toZ (lo, l0, l1, la); toZ (hi, h0, h1, ha);
                a1 = la + ha; a2 = la * ha;
                q = { l0 * h0, l0 * h1 + l1 * h0, l1 * h1, a1, a2 }; break;
            }
            case mkHpReal:
            {
                if (t.k <= 2.0) return false;
                // coupe-bas très amorti : le pôle grave est exact, l'autre est calé sur le rapport fs / 2 contre une fréquence médiane
                const double w1 = 2.0 * kPi * t.fn / fs * (t.k * 0.5 - std::sqrt (t.k * t.k * 0.25 - 1.0));
                const double pa = std::exp (-w1), ws = std::min (0.25 * kPi, std::max (w0, 4.0 * w1)), cw = std::cos (ws);
                const double hs = std::abs (sectionAnalog (t, ws * fs / (2.0 * kPi))), hn = std::abs (sectionAnalog (t, fs * 0.5));
                const double da = std::sqrt (1.0 - 2.0 * pa * cw + pa * pa);
                const double r = hn / hs * (2.0 - 2.0 * cw) * (1.0 + pa) / (4.0 * da), r2 = r * r;
                // |1 − pb e^(−j ws)| = r (1 + pb)
                const double qa = 1.0 - r2, qb = -2.0 * (cw + r2), qc = 1.0 - r2, dd = qb * qb - 4.0 * qa * qc;
                if (dd < 0.0) return false;
                double pb = std::abs (qa) < 1.0e-12 ? 0.0 : (-qb - std::sqrt (dd)) / (2.0 * qa);
                if (std::abs (pb) >= 0.9999) pb = std::abs (qa) < 1.0e-12 ? 0.0 : (-qb + std::sqrt (dd)) / (2.0 * qa);
                if (std::abs (pb) >= 0.9999) return false;
                const double c = hn * (1.0 + pa) * (1.0 + pb) * 0.25;
                a1 = -(pa + pb); a2 = pa * pb;
                q = { c, -2 * c, c, a1, a2 }; break;
            }
            case mkLpV:
            {
                const double A0 = (1 + a1 + a2) * (1 + a1 + a2), A1 = (1 - a1 + a2) * (1 - a1 + a2), A2 = -4 * a2;
                const double p1 = phi1 (w0), p0 = 1 - p1, p2 = 4 * p0 * p1;
                const double B0 = A0 * std::norm (t.m0 + t.m2), R1 = (A0 * p0 + A1 * p1 + A2 * p2) * std::norm (sectionAnalog (t, w0 * fs / (2 * kPi)));
                const double B1 = std::max (0.0, (R1 - B0 * p0) / p1);
                const double b0 = 0.5 * (std::sqrt (B0) + std::sqrt (B1));
                q = { b0, std::sqrt (B0) - b0, 0.0, a1, a2 }; break;
            }
            default: q = match3 (t, fs, a1, a2, w0); break;
        }
        if (inv)
        {
            if (std::abs (q.b0) < 1e-15) return false;
            q = { 1.0 / q.b0, q.a1 / q.b0, q.a2 / q.b0, q.b1 / q.b0, q.b2 / q.b0 };
            if (std::abs (q.a2) >= 0.9999 || std::abs (q.a1) >= 1.0 + q.a2) return false;   // zéros hors du cercle : inverse instable
        }
        biquadToSvf (s, q.b0, q.b1, q.b2, q.a1, q.a2);
        return std::isfinite (s.g) && std::isfinite (s.k) && std::isfinite (s.m0) && std::isfinite (s.m1) && std::isfinite (s.m2) && s.k > 0;
    }

    inline double sectionError (const Section& an, const Section& dg, double fs)
    {
        double e = 0.0;
        // 32 points répartis de 20 Hz à 20 kHz, plus 7 points serrés autour de la fréquence propre
        // (une résonance étroite, Q élevé, tomberait sinon entre deux points)
        static const double around[7] = { 0.85, 0.92, 0.97, 1.0, 1.03, 1.08, 1.17 };
        const double qn = an.firstOrder ? 1.0 : std::max (1.0, 1.0 / std::max (1e-3, an.k));
        // même chose autour du creux éventuel (zéros résonants)
        const double z2 = an.m0, z1 = an.m0 * an.k + an.m1, z0 = an.m0 + an.m2;
        const bool dip = ! an.firstOrder && z2 * z0 > 0.0;
        const double fz = dip ? an.fn * std::sqrt (z0 / z2) : 0.0, qz = dip ? std::sqrt (z0 * z2) / std::max (1.0e-3 * std::sqrt (z0 * z2), std::abs (z1)) : 0.0;
        const int num = dip && qz > 0.8 ? 46 : 39;
        const double top = std::max (std::abs (an.m0), std::abs (z0)), floor = 0.01 * std::max (1.0e-9, top);
        for (int i = 0; i < num; ++i)
        {
            const double f = i < 32 ? 20.0 * std::pow (1000.0, (double) i / 31.0)
                           : i < 39 ? an.fn * std::pow (around[i - 32], 1.0 / std::sqrt (qn))
                                    : fz * std::pow (around[i - 39], 1.0 / std::sqrt (std::max (1.0, std::min (qz, 30.0))));
            if (f >= fs * 0.5) { if (i < 32) i = 31; continue; }
            const double r = std::abs (sectionAnalog (an, f)) + floor;
            const double w = prewarp (f, fs);
            const std::complex<double> sj (0.0, w / dg.g);
            const auto h = dg.firstOrder ? dg.m0 + dg.m2 / (1.0 + sj) : dg.m0 + (dg.m1 * sj + dg.m2) / (sj * sj + dg.k * sj + 1.0);
            const double x = 20.0 * std::log10 ((std::abs (h) + floor) / r);
            // au-dessus de 8 kHz, l'écart compte progressivement moitié moins : mieux vaut un médium juste
            const double weight = f <= 8000.0 ? 1.0 : std::max (0.5, 1.0 - 0.38 * std::log2 (f / 8000.0));
            e = std::max (e, std::abs (x) * weight);
            // coupes : ce qui est très atténué garde un petit poids (départage les façons équivalentes ailleurs)
            if (! dip) e = std::max (e, 0.3 * weight * std::abs (20.0 * std::log10 ((std::abs (h) + 1.0e-4 * floor) / (r - floor + 1.0e-4 * floor))));
        }
        return std::isfinite (e) ? e : 1.0e9;
    }

    // contrôle rapide d'une façon réutilisée : si un réglage a sauté loin, elle peut ne plus convenir
    inline bool stillFits (const Section& an, const Section& dg, double fs)
    {
        const double floor = 0.02 * std::max (1.0e-9, std::max (std::abs (an.m0), std::abs (an.m0 + an.m2)));
        for (const double f : { 0.004 * fs, std::clamp (an.fn, 20.0, 0.36 * fs), 0.2 * fs })
        {
            const std::complex<double> sj (0.0, prewarp (f, fs) / dg.g);
            const auto h = dg.firstOrder ? dg.m0 + dg.m2 / (1.0 + sj) : dg.m0 + (dg.m1 * sj + dg.m2) / (sj * sj + dg.k * sj + 1.0);
            const double r = (std::abs (h) + floor) / (std::abs (sectionAnalog (an, f)) + floor);
            if (! (r > 0.7 && r < 1.42)) return false;         // ± 3 dB
        }
        return true;
    }

    // choisit la meilleure façon d'apparier chaque section ; kinds (facultatif) : façon imposée (>= 0) ou retour du choix
    inline bool matchExact (Section& s, int type, double hz, double q, double fs, int cascade);
    inline void toMatched (Design& d, double fs, int* kinds = nullptr, bool reuse = false, int type = -1, double hz = 1000.0, double q = 1.0, int cascade = 0)
    {
        for (int i = 0; i < d.n; ++i)
        {
            const Section an = d.s[i];
            if (type >= 0 && matchExact (d.s[i], type, hz, q, fs, cascade)) { if (kinds != nullptr) kinds[i] = -1; continue; }
            if (reuse && kinds != nullptr && kinds[i] >= 0)
            {
                Section t = an;
                if (kindApplies (an, kinds[i]) && matchAs (t, fs, kinds[i]) && stillFits (an, t, fs)) { d.s[i] = t; continue; }
            }
            Section best = an; best.g = prewarp (an.fn, fs);
            double be = sectionError (an, best, fs); int bk = mkBilinear;
            for (int k = 1; k < mkNumKinds; ++k)
            {
                if (! kindApplies (an, k)) continue;
                Section t = an;
                if (! matchAs (t, fs, k)) continue;
                double e = sectionError (an, t, fs);
                if (k == mkNotch) e *= 0.7;                          // à écart voisin, garder un vrai creux à la bonne fréquence
                if (e < be) { be = e; best = t; bk = k; }
            }
            d.s[i] = best;
            if (kinds != nullptr) kinds[i] = bk;
        }
    }

    //------------------------------------------------------------------ mode « Analog » : sections au niveau exact en des points choisis
    //  Au carré, une section numérique d'ordre 2 est un rapport de deux polynômes en p = sin²(w / 2) :
    //      |H|² = (n0 + n1 p + n2 p²) / (1 + d1 p + d2 p²)
    //  Le niveau à 0 Hz donne n0 ; quatre conditions de niveau donnent le reste (trois pour un coupe-bas, dont n0 = n1 = 0).
    //  Le niveau imposé à fs / 2 est celui de l'analogique à la fréquence « top » : s'il n'existe pas de filtre stable avec
    //  top = fs / 2, top descend jusqu'à la limite du possible.
    struct Quads { double n0, n1, n2, d1, d2; };

    // système N x N (pivot partiel, colonnes mises à l'échelle)
    template <int N> inline bool solveLinear (double (&M)[N][N + 1], double (&x)[N])
    {
        double scale[N];
        for (int c = 0; c < N; ++c) { double m = 0; for (auto& r : M) m = std::max (m, std::abs (r[c])); if (! (m > 0) || ! std::isfinite (m)) return false; scale[c] = 1.0 / m; for (auto& r : M) r[c] *= scale[c]; }
        for (int c = 0; c < N; ++c)
        {
            int b = c; for (int i = c + 1; i < N; ++i) if (std::abs (M[i][c]) > std::abs (M[b][c])) b = i;
            if (std::abs (M[b][c]) < 1.0e-15) return false;
            if (b != c) std::swap (M[b], M[c]);
            for (int i = 0; i < N; ++i) if (i != c) { const double k = M[i][c] / M[c][c]; for (int l = c; l <= N; ++l) M[i][l] -= k * M[c][l]; }
        }
        for (int c = 0; c < N; ++c) { x[c] = scale[c] * M[c][N] / M[c][c]; if (! std::isfinite (x[c])) return false; }
        return true;
    }

    // polynômes -> SVF à phase minimale ; false si l'un des deux s'annule entre 0 et fs / 2
    inline bool quadsToSvf (Section& s, const Quads& q)
    {
        const double D1 = 1.0 + q.d1 + q.d2, N1 = q.n0 + q.n1 + q.n2;
        if (! (D1 > 1.0e-14) || ! (N1 >= 0.0) || ! (q.n0 >= 0.0)) return false;
        const double r1 = std::sqrt (D1), R0 = std::sqrt (q.n0), R1 = std::sqrt (N1);
        const double dk = 2.0 + 2.0 * r1 + q.d1, nk = 2.0 * q.n0 + q.n1 + 2.0 * R0 * R1;
        if (! (dk > 0.0) || ! (nk >= -1.0e-12 * (q.n0 + std::abs (q.n1)))) return false;
        s.firstOrder = false; s.g = 1.0 / std::sqrt (r1); s.k = s.g * std::sqrt (dk);
        s.m0 = R1 / r1; s.m2 = R0 - s.m0; s.m1 = s.g * std::sqrt (std::max (0.0, nk)) - s.m0 * s.k;
        return std::isfinite (s.g) && std::isfinite (s.k) && std::isfinite (s.m0) && std::isfinite (s.m1) && std::isfinite (s.m2) && s.k > 1.0e-7;
    }

    // Quatre conditions : niveau exact aux fréquences at[0..2], et à fs / 2 celui de l'analogique à top.
    // an (f) : |H|² analogique ; dc : |H|² à 0 Hz (0 : passe-bande)
    template <typename Analog> inline bool matchFour (Section& s, double fs, const double (&at)[3], double top, double dc, Analog&& an)
    {
        const double ny = 0.5 * fs, p0 = phi1 (2.0 * kPi * at[2] / fs);
        auto attempt = [&] (double t, Section& out)
        {
            double M[4][5], x[4];
            for (int i = 0; i < 4; ++i)
            {
                const double p = i < 3 ? phi1 (2.0 * kPi * at[i] / fs) / p0 : 1.0 / p0, v = an (i < 3 ? at[i] : t), w = 1.0 / std::max (1.0e-300, v);
                M[i][0] = w; M[i][1] = p * w; M[i][2] = -1.0; M[i][3] = -p; M[i][4] = (1.0 - dc * w) / p;
            }
            if (! solveLinear<4> (M, x)) return false;
            return quadsToSvf (out, { dc, x[0] / p0, x[1] / (p0 * p0), x[2] / p0, x[3] / (p0 * p0) });
        };
        Section o = s;
        if (attempt (top, o)) { s = o; return true; }
        double hi = top, lo = 0.0; Section ok = s;
        for (double t = top - 0.02 * ny; t > 0.5 * ny; t -= 0.02 * ny) { o = s; if (attempt (t, o)) { lo = t; ok = o; break; } hi = t; }
        if (! (lo > 0.0)) return false;
        for (int i = 0; i < 12; ++i) { const double t = 0.5 * (lo + hi); o = s; if (attempt (t, o)) { lo = t; ok = o; } else hi = t; }
        o = s; if (attempt (lo - 2.8e-4 * ny, o)) ok = o;                                        // un peu en retrait du bord
        s = ok; return true;
    }

    // 1er ordre : w² est remplacé par W(p) = (h1 p + h2 p²) / (1 + l1 p + l2 p²), quasi exact de 0 à fs / 2 ; la section passe à l'ordre 2
    inline bool matchFirst (Section& s, double fs)
    {
        constexpr double l1 = -1.26605395, l2 = 0.29371825, h1 = 4.0, h2 = -3.72696439;
        const double w = 2.0 * kPi * s.fn / fs, c = 1.0 / (w * w), A = s.m0 + s.m2, A2 = A * A, B2 = s.m0 * s.m0 * c, sign = A < 0.0 || (A == 0.0 && s.m0 < 0.0) ? -1.0 : 1.0;
        Section o = s;
        if (! quadsToSvf (o, { A2, A2 * l1 + B2 * h1, A2 * l2 + B2 * h2, l1 + c * h1, l2 + c * h2 })) return false;
        o.m0 *= sign; o.m1 *= sign; o.m2 *= sign;
        s = o; return true;
    }

    // cloche classique : (s² + k A s + 1) / (s² + k / A s + 1)
    inline bool matchBell (Section& s, double fs)
    {
        const double hz = s.fn, q = std::sqrt (2.0 / (s.k * (s.m0 * s.k + s.m1)));
        const double ny = 0.5 * fs, x1 = std::clamp (1.0 - 1.0 / q, 0.2, 0.9), base = std::min (hz, ny);
        const double kp2 = s.k * s.k, kz = s.m0 * s.k + s.m1, kz2 = kz * kz;
        auto an = [&] (double f) { const double W = (f / hz) * (f / hz), y = (1.0 - W) * (1.0 - W); return (y + kz2 * W) / (y + kp2 * W); };
        return matchFour (s, fs, { x1 * base, (x1 + 0.95 * (1.0 - x1)) * base, std::min (hz, 0.98 * ny) }, std::clamp (1.2 * hz, 0.9 * ny, ny), 1.0, an);
    }

    // coupe-haut (section d'ordre 2)
    inline bool matchLowPass (Section& s, double fs)
    {
        const double ny = 0.5 * fs, k2 = s.k * s.k, f0 = s.fn, G = s.m2 * s.m2, pk = std::max (0.5, std::sqrt (std::max (0.0, 1.0 - 0.5 * k2)));
        auto an = [&] (double f) { const double W = (f / f0) * (f / f0); return G / ((1.0 - W) * (1.0 - W) + k2 * W); };
        return matchFour (s, fs, { 0.5 * pk * f0, pk * f0, std::min (f0, 0.98 * ny) }, ny, G, an);
    }

    // coupe-bas (section d'ordre 2) : numérateur (1 - 1/z)²
    inline bool matchHighPass (Section& s, double fs)
    {
        const double ny = 0.5 * fs, k2 = s.k * s.k, f0 = s.fn, G = s.m0 * s.m0, z2 = 1.0 - 0.5 * k2;
        double at[3] = { 0.0, std::min (f0, 0.7 * ny), ny }, top = ny;
        if (z2 > 1.0e-6)                                          // section résonante, pic à f0 / z
        {
            const double z = std::sqrt (z2), r = f0 / (z * ny), peak = f0 / (1.0 - z2 + z2 * z);
            if (r < 1.0) top = std::min (1.0, std::max (r, 0.81972559 - 0.2314928 * r + 0.38581249 * r * r)) * ny;
            const double above = f0 > ny ? 1.0 - (1.0 - std::pow (ny / f0, 1.2)) * std::min (1.0, z2 / 0.3) : 1.0;
            at[1] = std::min (peak, (0.7 + 0.3 * z2) * above * ny);
        }
        // premier point : 0,2 fois le second, plus bas quand le Q descend sous 0,5
        static const double qs[4] = { 0.3, 0.4, 0.45, 0.5 }, xs[4] = { 0.02, 0.1418, 0.1760, 0.2 };
        const double qd = 1.41421356237309505 / s.k; double x1 = qd < 0.3 ? 0.02 : 0.2;
        for (int i = 0; i < 3; ++i) if (qd >= qs[i] && qd < qs[i + 1]) x1 = xs[i] + (xs[i + 1] - xs[i]) * (qd - qs[i]) / (qs[i + 1] - qs[i]);
        at[0] = x1 * at[1];
        auto inv = [&] (double f) { const double W = (f0 / f) * (f0 / f); return ((1.0 - W) * (1.0 - W) + k2 * W) / G; };      // 1 / |H|²
        const double p0 = phi1 (2.0 * kPi * at[1] / fs);
        double M[3][4], x[3];
        for (int i = 0; i < 3; ++i)
        {
            const double p = phi1 (2.0 * kPi * at[i] / fs) / p0, v = inv (i < 2 ? at[i] : top);
            M[i][0] = p * p * v; M[i][1] = -p; M[i][2] = -p * p; M[i][3] = 1.0;
        }
        return solveLinear<3> (M, x) && quadsToSvf (s, { 0.0, 0.0, x[0] / (p0 * p0), x[1] / p0, x[2] / (p0 * p0) });
    }

    // passe-bande classique
    inline bool matchBandPass (Section& s, double fs, int cascade, double centre, double bandQ)
    {
        const double ny = 0.5 * fs, hz = s.fn, k2 = s.k * s.k, G = s.m1 * s.m1 / k2;
        const double low = 1.0 - std::min (bandQ, 1.0), x2 = 0.999 - 0.5 * low * low;
        // une section au-dessus du spectre est calée sur la fréquence de la bande
        const double base = cascade == 1 && hz > ny ? centre : hz;
        const double top = cascade == 1 ? std::clamp (1.5 * base, 0.9 * ny, 0.99 * ny) : std::clamp (1.22 * hz, 0.85 * ny, ny);
        auto an = [&] (double f) { const double W = (f / hz) * (f / hz); return G * k2 * W / ((1.0 - W) * (1.0 - W) + k2 * W); };
        if (cascade == 2 && hz < 0.5 * ny && matchFour (s, fs, { 0.01 * hz, hz, std::min (0.58 * ny, 0.31 * ny + 1.06 * hz) }, 0.84 * ny, 0.0, an)) return true;      // moins de 12 dB/oct
        if (matchFour (s, fs, { 0.01 * base, std::min (x2 * base, 0.9751 * ny), std::min (base, 0.98 * ny) }, top, 0.0, an)) return true;
        if (hz > 0.98 * ny)                                      // sommet hors du spectre : pente exacte à 0 Hz, niveau exact en trois points
        {
            const double n1 = G * k2 * 4.0 / ((2.0 * kPi * hz / fs) * (2.0 * kPi * hz / fs));
            for (double top = 1.0; top > 0.6; top -= 0.04)
            {
                double M[3][4], x[3]; Section o = s;
                const double at[3] = { 0.4 * ny, 0.7 * ny, ny };
                for (int i = 0; i < 3; ++i) { const double p = phi1 (2.0 * kPi * at[i] / fs), v = an (i < 2 ? at[i] : top * ny); M[i][0] = p * p; M[i][1] = -v * p; M[i][2] = -v * p * p; M[i][3] = v - n1 * p; }
                if (solveLinear<3> (M, x) && quadsToSvf (o, { 0.0, n1, x[0], x[1], x[2] })) { s = o; return true; }
            }
        }
        return false;

    }

    // notch : creux exact à f0 ; niveau à fs / 2 et largeur près du creux d'après deux polynômes (f0 / Nyquist et Q)
    inline bool matchNotch (Section& s, double fs)
    {
        static const double F[4][3] = { { 0.7791057, 0.0098862, -0.0083207 }, { 0.3618594, -0.1914129, 0.0360469 }, { -0.2326666, 0.0333753, 0.0493118 }, { 0.0814542, 0.1484904, -0.0871365 } };
        static const double W[3][3] = { { 0.837097, -1.518603, 2.148760 }, { -2.560145, 12.451190, -13.447419 }, { 5.412751, -20.833999, 18.774007 } };
        const double ny = 0.5 * fs, f0 = s.fn, r = f0 / ny, k2 = s.k * s.k, R2 = r * r;
        if (r > 0.98) return false;
        const double t0 = 2.0 / kPi * std::atan (s.k / 1.41421356237309505);
        double F1 = 0.0, W1 = 0.0;
        for (int i = 3; i >= 0; --i) F1 = F1 * R2 + F[i][0] + t0 * (F[i][1] + t0 * F[i][2]);
        for (int i = 2; i >= 0; --i) W1 = W1 * R2 + W[i][0] + t0 * (W[i][1] + t0 * W[i][2]);
        const double h = W1 * r * t0 * t0 * R2 * R2 / (1.0 - R2);
        const double w0 = kPi * r, p0 = phi1 (w0), half = 0.5 * w0, t = half / std::tan (half);
        const double D0 = k2 * t * t * std::exp (h), O2 = (F1 / r) * (F1 / r), an = (1.0 - O2) * (1.0 - O2) / ((1.0 - O2) * (1.0 - O2) + k2 * O2);
        const double N1 = (1.0 - 1.0 / p0) * (1.0 - 1.0 / p0), D1 = N1 / an;                         // D (p0) = D0, D (1) = D1
        const double d2 = (D1 - 1.0 - (D0 - 1.0) / p0) / (1.0 - p0), d1 = D1 - 1.0 - d2, G = s.m0;
        if (! quadsToSvf (s, { 1.0, -2.0 / p0, 1.0 / (p0 * p0), d1, d2 })) return false;
        s.m1 = -s.m0 * s.k;                                                                          // creux parfait
        s.m0 *= G; s.m1 *= G; s.m2 *= G;
        return true;
    }

    // paire d'un plateau : zéros et pôles de même amortissement, de part et d'autre de f0
    inline bool isShelfSection (const Section& s)
    {
        const double n2 = s.m0, n1 = s.m0 * s.k + s.m1, n0 = s.m0 + s.m2;
        return ! s.firstOrder && n2 > 1.0e-9 && n0 > 1.0e-9 && std::abs (n1 / std::sqrt (n0 * n2) - s.k) < 1.0e-6 * s.k;
    }
    inline bool matchShelf (Section& s, double fs, bool tilt)
    {
        const double ny = 0.5 * fs, n2 = s.m0, n1 = s.m0 * s.k + s.m1, n0 = s.m0 + s.m2, k = s.k;
        const double rr = std::sqrt (std::sqrt (n0 / n2)), f0 = s.fn * rr;                  // zéros à f0 r, pôles à f0 / r (r² = rr²)
        auto an = [&] (double f) { const double W = (f / s.fn) * (f / s.fn), u = n0 - n2 * W, v = 1.0 - W; return (u * u + n1 * n1 * W) / (v * v + k * k * W); };
        const double x1 = 1.0 - 0.5 * k;
        double at[3], top = ny;
        if (2.0 - k * k > 1.0e-6)                                 // résonant : bosse à x f0, creux à f0 / x
        {
            const double r2 = rr * rr, c = (r2 + 1.0 / r2) / (2.0 - k * k), x = std::sqrt (c - std::sqrt (std::max (0.0, c * c - 1.0))), dip = f0 / x;
            const double base = std::min (x * f0, 0.97 * ny);
            if (tilt || dip >= ny)
            {
                const double y = std::clamp (dip >= ny ? x1 - 0.25 : x1, 0.2, 0.9);
                at[0] = y * base; at[1] = (y + 0.95 * (1.0 - y)) * base; at[2] = base;
            }
            else
            {
                const double r = dip / ny;
                at[0] = (1.0 - 0.025 * k) * base; at[1] = base; at[2] = std::min (dip, 0.83 * ny);
                top = std::max (0.7796, 0.77 + 0.19345 * r * r) * ny;
            }
        }
        else if (tilt) { const double base = std::min (f0, 0.6 * ny); at[0] = 0.05 * base; at[1] = 0.5 * base; at[2] = base; }
        else
        {
            const double over = std::max (0.0, f0 / ny - 0.83), y = std::clamp (x1 - 0.958 * over * std::sqrt (over), 0.2, 0.9), base = 0.5 * f0;
            at[0] = y * base; at[1] = (y + 0.95 * (1.0 - y)) * base; at[2] = base;
        }
        return matchFour (s, fs, at, top, n0 * n0, an);
    }

    // demi-cloche d'une cloche à pente raide : une bosse, parfois un creux, de part et d'autre de la fréquence hz de la bande (Q classique q)
    inline bool matchBellSide (Section& s, double hz, double q, double fs)
    {
        const double ny = 0.5 * fs, fn = s.fn;
        double n2 = s.m0, n1 = s.m0 * s.k + s.m1, n0 = s.m0 + s.m2;
        if (s.firstOrder || ! (n2 > 0.0 && n1 > 0.0 && n0 > 0.0)) return false;
        const double a = n2 * n2, b = n1 * n1 - 2.0 * n0 * n2, c = n0 * n0, e = s.k * s.k - 2.0;
        const bool upper = fn * std::sqrt (std::sqrt (n0 / n2)) > hz, inv = upper ? n0 < n2 : n0 > n2;      // inv : la cloche creuse, on apparie l'inverse
        auto an = [&] (double f) { const double X = (f / fn) * (f / fn), N = (a * X + b) * X + c, D = (X + e) * X + 1.0; return inv ? D / N : N / D; };
        // extrema de |H|²
        const double A = a * e - b, B = a - c, C = b - e * c, disc = B * B - A * C;
        double bump = 0.0, dip = 0.0;
        if (disc < 0.0) return false;
        for (const double sg : { 1.0, -1.0 })
        {
            const double h = -(B + (B >= 0.0 ? 1.0 : -1.0) * std::sqrt (disc)), X = sg > 0.0 ? h / (std::abs (A) > 1.0e-300 ? A : 1.0e-300) : (h != 0.0 ? C / h : -1.0);
            if (! (X > 1.0e-12 && X < 1.0e12)) continue;
            const double f = fn * std::sqrt (X);
            if (an (f) > std::max (an (0.0), an (1.0e7 * fn))) bump = f; else dip = f;
        }
        if (! (bump > 0.0)) return false;
        double at[3], top = ny;
        const double w = 0.17328679513998633 / q, x = hz * std::exp (-2.0 * w);                             // w : ln 2 / (4 q)
        const double lr = dip > 0.0 ? std::log (dip / bump) : 0.0;
        if (upper)
        {
            if (dip > 0.0 && dip < 0.75 * ny)                     // sommet et creux exacts
            {
                static const double T[11] = { 0.0400, 0.0627, 0.0949, 0.1089, 0.1388, 0.2120, 0.3063, 0.3966, 0.4717, 0.5456, 0.6186 };
                const double u = std::min (lr / 0.25, 9.999); const int i = (int) u;
                const double r2 = (dip / ny) * (dip / ny);
                at[0] = 0.9999 * bump; at[1] = bump; at[2] = dip; top = std::min (1.0, 0.8 + r2 * (T[i] + (T[i + 1] - T[i]) * (u - i) + 0.16 * r2)) * ny;
            }
            else if (dip > 0.0 && dip < 0.935 * ny)               // creux tout en haut du spectre
            {
                const double u = bump / ny - 0.36;
                at[0] = 0.9999 * bump; at[1] = bump; at[2] = std::min (0.98, 0.735 + 0.1 * u + 0.85 * u * u) * ny; top = std::min (0.997 * ny, 0.78 * dip + (0.297 - 0.55 * u * u) * ny);
            }
            else { at[2] = std::min (bump, 0.98 * ny); at[1] = std::min (bump * std::exp (-w), 0.9751 * ny); at[0] = bump * std::exp (-3.0 * w); }
        }
        else if (dip > 0.0 && ! (dip > 0.1 * x && dip < 0.23 * x))
        {
            static const double T[13] = { 2.7183, 2.1335, 1.6602, 1.2983, 1.0142, 0.7802, 0.5826, 0.4144, 0.2725, 0.1706, 0.1022, 0.0594, 0.0369 };
            const double u = std::clamp ((lr + 3.6) / 0.3, 0.0, 11.999); const int i = (int) u;
            at[0] = 0.9999 * dip; at[1] = dip; at[2] = bump; top = std::min (1.0, 0.8 + (T[i] + (T[i + 1] - T[i]) * (u - i)) * (bump / ny) * (bump / ny)) * ny;
        }
        else { at[0] = 0.01 * x; at[1] = 0.1 * x; at[2] = x; }
        Section o = s;
        if (! matchFour (o, fs, at, top, inv ? 1.0 / c : c, an)) return false;
        if (inv)
        {
            const double z2 = o.m0, z1 = o.m0 * o.k + o.m1, z0 = o.m0 + o.m2, r = std::sqrt (z0 / z2);
            if (! (z2 > 0.0 && z0 > 0.0 && z1 > 0.0)) return false;
            const double k = o.k; o.g *= r; o.k = z1 / std::sqrt (z0 * z2); o.m0 = 1.0 / z2; o.m1 = k * r / z0 - o.m0 * o.k; o.m2 = 1.0 / z0 - o.m0;
        }
        s = o; return true;
    }

    inline bool isBellSection (const Section& s) { return ! s.firstOrder && std::abs (s.m0 - 1.0) < 1.0e-9 && std::abs (s.m2) < 1.0e-9 && s.m0 * s.k + s.m1 > 0.0; }

    // vrai si, de 0 à 0,8 x fs / 2, la section ne s'écarte nulle part de son modèle analogique de plus de maxDb,
    // tolérance réduite dans le grave et le médium (lowDb tout en bas)
    // (tiny : niveau, au carré et par rapport au sommet, sous lequel l'écart ne compte plus)
    inline bool staysClose (const Section& an, const Section& dg, double fs, double maxDb, double lowDb, double tiny)
    {
        struct Grid { double f[16], t2[16]; Grid() { for (int i = 0; i < 16; ++i) { f[i] = i < 15 ? 0.4 * std::exp2 (-0.65 * i) : 2.0e-5; const double t = std::tan (kPi * f[i]); t2[i] = t * t; } } };
        static const Grid grid;
        static const double around[7] = { -0.1625, -0.0834, -0.0305, 0.0, 0.0296, 0.0770, 0.1570 };     // ln (f / centre), pour une résonance de Q 1
        const double n2 = an.m0, n1 = an.firstOrder ? 0.0 : an.m0 * an.k + an.m1, n0 = an.m0 + an.m2, ig2 = 1.0 / (dg.g * dg.g), ifn2 = 1.0 / (an.fn * an.fn);
        const double top = std::max ({ std::abs (n2), std::abs (n0), an.firstOrder ? 0.0 : std::abs (n1) / an.k }), floor = tiny * top * top;
        const double z2 = dg.m0, z1 = dg.m0 * dg.k + dg.m1, z0 = dg.m0 + dg.m2, n12 = n1 * n1, z12 = z1 * z1, ak2 = an.k * an.k, dk2 = dg.k * dg.k;
        auto close = [&] (double f, double t2)
        {
            const double X = f * f * ifn2, T = t2 * ig2, u = n0 - n2 * X, v = 1.0 - X, U = z0 - z2 * T, V = 1.0 - T;
            const double a = floor + (an.firstOrder ? (n0 * n0 + n2 * n2 * X) / (1.0 + X) : (u * u + n12 * X) / (v * v + ak2 * X));
            const double h = floor + (U * U + z12 * T) / (V * V + dk2 * T);
            const double x = f / (0.15 * fs), y = 0.2302585 * std::min (maxDb, lowDb + maxDb * x * std::sqrt (x)), hi = 1.0 + y * (1.0 + y * (0.5 + y / 6.0));
            return h < a * hi && a < h * hi;                                      // faux aussi pour une valeur non finie
        };
        for (int i = 0; i < 16; ++i) if (! close (grid.f[i] * fs, grid.t2[i])) return false;
        auto closeAround = [&] (double centre, double q)
        {
            if (centre > 0.48 * fs) return true;
            const double e = 1.0 / std::sqrt (std::clamp (q, 1.0, 100.0));
            for (const double l : around)
            {
                const double x = l * e, f = centre * (1.0 + x * (1.0 + 0.5 * x));
                if (f > 0.4 * fs) break;
                const double t = std::tan (kPi * f / fs);
                if (! close (f, t * t)) return false;
            }
            return true;
        };
        if (! closeAround (an.fn, an.firstOrder ? 1.0 : 1.0 / an.k)) return false;
        return n2 * n0 <= 0.0 || std::abs (n0 - n2) < 1.0e-9 * top || closeAround (an.fn * std::sqrt (n0 / n2), std::min (30.0, std::sqrt (n0 * n2) / std::max (1.0e-9, std::abs (n1))));
    }

    // section exacte si elle est d'une des formes connues ; false : à apparier autrement
    // section d'un passe-bande de pente intermédiaire : calée sous son sommet, niveau exact à 0 Hz et à fs / 2
    inline bool matchPeak (Section& s, double hz, double q, double fs)
    {
        const double ny = 0.5 * fs, fn = s.fn, n2 = s.m0, n1 = s.m0 * s.k + s.m1, n0 = s.m0 + s.m2;
        const double a = n2 * n2, b = n1 * n1 - 2.0 * n0 * n2, c = n0 * n0, e = s.k * s.k - 2.0;
        auto an = [&] (double f) { const double X = (f / fn) * (f / fn); return ((a * X + b) * X + c) / ((X + e) * X + 1.0); };
        if (std::abs (fn / hz - 1.0) < 1.0e-6)                    // section centrale
            return fn < 0.5 * ny && matchFour (s, fs, { 0.25 * fn, fn, 0.425 * ny + 0.4 * fn }, 0.797 * ny + 0.08 * fn, c, an);
        const double A = a * e - b, B = a - c, C = b - e * c, disc = B * B - A * C;
        if (disc < 0.0 || std::abs (A) < 1.0e-12) return false;
        double peak = 0.0;
        for (const double sg : { 1.0, -1.0 })
        {
            const double X = (-B + sg * std::sqrt (disc)) / A;
            if (X > 1.0e-9 && an (fn * std::sqrt (X)) > std::max (a, c)) peak = fn * std::sqrt (X);
        }
        if (! (peak > 0.0) || peak > 0.98 * ny) return false;
        const double w = 0.17328679513998633 / q;
        return matchFour (s, fs, { peak * std::exp (-3.0 * w), peak * std::exp (-w), peak }, ny, c, an);
    }

    inline bool matchExact (Section& s, int type, double hz, double q, double fs, int cascade)
    {
        const Section an = s; bool ok = false;
        if (s.firstOrder) ok = matchFirst (s, fs);
        else switch (type)
        {
            case bell:       ok = isBellSection (s) ? matchBell (s, fs) : matchBellSide (s, hz, q, fs); break;
            case highCut:    ok = isLpSection (s) && matchLowPass (s, fs); break;
            case lowCut:     ok = isHpSection (s) && matchHighPass (s, fs); break;
            case bandPass:   ok = s.m0 == 0.0 && s.m2 == 0.0 ? matchBandPass (s, fs, cascade, hz, q / kQScale) : s.m0 > 0.0 && s.m0 + s.m2 > 1.0e-9 && matchPeak (s, hz, q, fs); break;
            case lowShelf: case highShelf: case tiltShelf: ok = isShelfSection (s) && matchShelf (s, fs, type == tiltShelf); break;
            case notch:      ok = matchNotch (s, fs); break;
            case allPass:    s.g = prewarp (s.fn, fs); return true;
            default: break;
        }
        if (! ok) { s = an; return false; }
        // contrôle : sous 0,8 x fs / 2, une section ne s'écarte jamais de l'analogique plus que ce que la règle prévoit
        static const double limit[numTypes] = { 1.4, 4.0, 4.0, 6.0, 1.8, 1.6, 1.8, 4.0, 4.0, 4.0 };
        if (! staysClose (an, s, fs, limit[type], type == lowCut ? 0.3 : 0.05, type == notch || type == lowCut ? 4.0e-4 : 1.0e-5)) { s = an; return false; }
        return true;
    }

    // Flat Tilt en numérique : chaque plateau d'ordre 1 garde son niveau exact à 0 Hz et à deux fréquences choisies
    inline void matchFlatTilt (Design& d, double fs)
    {
        for (int i = 0; i < d.n; ++i)
        {
            auto& s = d.s[i];
            const bool high = fs > 64000.0;
            const double f1 = i < 4 ? std::min (s.fn, 0.2 * fs) : high ? 9000.0 : (i == 4 ? 0.01 : 0.4225) * fs, f2 = i < 4 ? 0.45 * fs : high ? 20000.0 : (i == 4 ? 0.499 : 0.4827) * fs;
            const double dc = s.m0 + s.m2, p1 = phi1 (2.0 * kPi * f1 / fs), p2 = phi1 (2.0 * kPi * f2 / fs);
            const double m1 = std::norm (sectionAnalog (s, f1)) / (dc * dc), m2 = std::norm (sectionAnalog (s, f2)) / (dc * dc);
            // |H|² = (1 + B p) / (1 + D p), p = sin²(w / 2)
            const double det = p1 * p2 * (m1 - m2);
            const double D = std::abs (det) < 1.0e-14 ? 0.0 : ((m2 - 1.0) * p1 - (m1 - 1.0) * p2) / det, B = (m1 - 1.0) / p1 + m1 * D;
            const double n = std::sqrt (std::max (1.0e-9, 1.0 + B)), e = std::sqrt (std::max (1.0e-9, 1.0 + D));   // niveaux à fs / 2
            const double a1 = (1.0 - e) / (1.0 + e), b0 = dc * (1.0 + n) / (1.0 + e), b1 = dc * (1.0 - n) / (1.0 + e);
            const double g = (1.0 + a1) / (1.0 - a1), N0 = (b0 + b1) * (1.0 + g) * 0.5 / g, N1 = (b0 - b1) * (1.0 + g) * 0.5;
            s.g = g; s.m0 = N1; s.m2 = N0 - N1;
        }
    }

    // paliers des pentes douces (racines réelles) : chaque section devient deux étages du 1er ordre, au module exact chacun
    inline void splitRealSections (Design& d)
    {
        const int n = d.n;
        for (int i = 0; i < n && d.n < kMaxSections; ++i)
        {
            auto& s = d.s[i];
            const double n2 = s.m0, n1 = s.m0 * s.k + s.m1, n0 = s.m0 + s.m2, dz = n1 * n1 - 4.0 * n2 * n0;
            if (s.firstOrder || s.k <= 2.0 || n2 <= 0.0 || n0 <= 0.0 || n1 <= 0.0 || dz < 0.0) continue;
            const double ph = s.k * 0.5 + std::sqrt (s.k * s.k * 0.25 - 1.0), pl = 1.0 / ph, zh = 0.5 * (n1 + std::sqrt (dz)) / n2, zl = n0 / (n2 * zh), fn = s.fn;
            Section lo, hi; lo.firstOrder = hi.firstOrder = true; lo.k = hi.k = 1.0; lo.m1 = hi.m1 = 0.0;
            lo.fn = fn * pl; lo.m0 = 1.0; lo.m2 = zl / pl - 1.0;
            hi.fn = fn * ph; hi.m0 = n2;  hi.m2 = n2 * (zh / ph - 1.0);
            s = lo; d.s[d.n++] = hi;
        }
    }

    inline Design design (int type, double hz, double db, double q, double slopeDb, double fs, int mode = zeroLatency, int* kinds = nullptr, bool reuse = false, int flavour = flavourClean)
    {
        if (mode == analog) q = flavourQ (flavour, type, q, db);
        auto d = designAnalog (type, hz, db, q, slopeDb);
        if ((type == lowCut || type == highCut) && isBrickwall (slopeDb))    // les sections se complètent : même transposition pour toutes
        {
            const double g = prewarp (hz, fs);
            for (int i = 0; i < d.n; ++i) { d.s[i].g = g * d.s[i].fn / hz; if (kinds != nullptr) kinds[i] = mkBilinear; }
            return d;
        }
        if (type == flatTilt)                                                // même calcul dans tous les modes : des plateaux dépassent fs / 2
        {
            matchFlatTilt (d, fs);
            if (kinds != nullptr) for (int i = 0; i < d.n; ++i) kinds[i] = mkBilinear;
            return d;
        }
        // conception numérique complète selon le mode (en phase linéaire : sections appariées, pour l'affichage d'appoint)
        if (mode != zeroLatency && type == bandPass && bandOrder (slopeDb) < 1.0 - 1.0e-6) splitRealSections (d);
        if (mode != zeroLatency) { toMatched (d, fs, kinds, reuse, type, hz, q * kQScale, type != bandPass ? (d.n > 1 ? 1 : 0) : bandOrder (slopeDb) > 1.0 + 1.0e-6 ? 1 : bandOrder (slopeDb) < 1.0 - 1.0e-6 ? 2 : 0); return d; }
        toBilinear (d, fs);
        // fréquence tout près ou au-delà de fs / 2 et pôles très écartés : chaque pôle est transposé à sa propre fréquence
        for (int i = 0; i < d.n; ++i)
            if (! d.s[i].firstOrder && d.s[i].k > 2.05 && d.s[i].fn > 0.45 * fs) { Section t = d.s[i]; if (matchAs (t, fs, mkSplitBilinear)) d.s[i] = t; }
        return d;
    }

    // Réponse complexe d'une conception numérique à la fréquence hz (identique au moteur audio)
    inline std::complex<double> response (const Design& d, double hz, double fs)
    {
        const double w = prewarp (hz, fs);
        std::complex<double> h (1.0, 0.0);
        for (int i = 0; i < d.n; ++i)
        {
            const auto& s = d.s[i];
            const std::complex<double> sj (0.0, w / s.g);
            if (s.firstOrder) h *= s.m0 + s.m2 / (1.0 + sj);
            else              h *= s.m0 + (s.m1 * sj + s.m2) / (sj * sj + s.k * sj + 1.0);
        }
        return h;
    }

    inline double responseDb (const Design& d, double hz, double fs)
    {
        return 20.0 * std::log10 (std::max (1.0e-12, std::abs (response (d, hz, fs))));
    }
    inline double analogDb (const Design& d, double hz) { return 10.0 * std::log10 (std::max (1.0e-24, analogMag2 (d, hz))); }

    //------------------------------------------------------------------ état audio d'une section (par canal)
    struct SvfState
    {
        double ic1 = 0.0, ic2 = 0.0;
        void reset() { ic1 = ic2 = 0.0; }
    };

    struct SectionCoeffs
    {
        bool firstOrder = false;
        double a1 = 0, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0, G = 0, g = 0, k = 1;
        void from (const Section& s)
        {
            firstOrder = s.firstOrder; m0 = s.m0; m1 = s.m1; m2 = s.m2; g = s.g; k = s.k;
            if (firstOrder) { G = s.g / (1.0 + s.g); return; }
            a1 = 1.0 / (1.0 + s.g * (s.g + s.k)); a2 = s.g * a1; a3 = s.g * a2;
        }
        inline double tick (double x, SvfState& st) const noexcept
        {
            if (firstOrder)
            {
                const double v = (x - st.ic1) * G;
                const double lp = v + st.ic1;
                st.ic1 = lp + v;
                return m0 * x + m2 * lp;
            }
            const double v3 = x - st.ic2;
            const double v1 = a1 * st.ic1 + a2 * v3;
            const double v2 = st.ic2 + a2 * st.ic1 + a3 * v3;
            st.ic1 = 2.0 * v1 - st.ic1;
            st.ic2 = 2.0 * v2 - st.ic2;
            return m0 * x + m1 * v1 + m2 * v2;
        }
    };
}
