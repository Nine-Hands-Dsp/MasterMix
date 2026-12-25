#pragma once
#include <juce_core/juce_core.h>
#include <functional>
#include <limits>
#include "MixAnalyzer.h"
#include "engines/qmix/EqMath.h"

//==============================================================================
//  MasterMix : ce que dirait l'ingénieur de mastering après écoute
//  Règles tirées du mix lui-même (voir MixAnalyzer.h). Chaque suggestion explique ce qui est entendu
//  et propose des réglages précis, applicables d'un clic.
//==============================================================================
namespace mm
{
    struct Change
    {
        enum Kind { master = 0, sub, eqBand };
        Kind kind = master;
        juce::String target;     // sous-moteur : "comp", "multi", "lim", "console"
        juce::String id;
        float value = 0;
        // bande d'EQ (QMix)
        int type = 0, place = 0, slope = 3; float freq = 1000, gain = 0, q = 1; bool dyn = false; float thresh = -24, range = -4;
        bool threshAuto = true;      // bande dynamique : seuil automatique de l'EQ (il suit le niveau de crête de la bande, quel que soit le niveau du mix)
        bool relative = false;   // le gain s'ajoute à celui d'une bande déjà présente au même endroit (retouche après contrôle)
        static Change m (const char* id, float v) { Change c; c.id = id; c.value = v; return c; }
        static Change s (const char* tgt, const char* id, float v) { Change c; c.kind = sub; c.target = tgt; c.id = id; c.value = v; return c; }
        static Change band (int type, float f, float g, float q, int place = 0, int slope = 3)
        { Change c; c.kind = eqBand; c.type = type; c.freq = f; c.gain = g; c.q = q; c.place = place; c.slope = slope; return c; }
        static Change more (int type, float f, float dg, float q, int place = 0) { Change c = band (type, f, dg, q, place); c.relative = true; return c; }
    };

    struct Suggestion
    {
        enum Area { tone = 0, dynamics, stereo, loudness, health, colour };
        Area area = tone;
        int severity = 1;                 // 0 info, 1 conseillé, 2 important
        juce::String title, detail;
        std::vector<Change> changes;
        bool applied = false;
        int module = -1;                  // module à afficher après application
        int origin = 0;                   // 0 analyse, 1 comparaison à la référence, 2 album, 3 contrôle qualité
        bool manual = false;              // à valider à l'oreille : jamais appliquée par « Tout appliquer »
        // plan de volume : gain total entrée -> sortie du limiteur trouvé par simulation. Le gain du limiteur
        // est calculé au moment d'appliquer, d'après la sonie que la chaîne réglée à cet instant ajoute ou retire.
        double planGain = std::numeric_limits<double>::quiet_NaN();
        // ce que la correction vise, pour la vérifier au contrôle du master : 0..6 zone du spectre, 10 pente,
        // 11 sibilances, 12 Side du grave, 13 perte en mono ; before = mesure sur le mix
        int metric = -1; float before = 0;
    };

    // ordre de travail d'une séance : état du fichier, équilibre, stéréo, dynamique, couleur, volume en dernier
    inline int workOrder (const Suggestion& s)
    {
        if (std::isfinite (s.planGain)) return 6;
        switch (s.area) { case Suggestion::health: return 0; case Suggestion::tone: return 1; case Suggestion::stereo: return 2;
                          case Suggestion::dynamics: return 3; case Suggestion::colour: return 4; default: return 5; }
    }
    inline const char* areaName (const Suggestion& s)
    {
        static const char* n[7] = { "FICHIER", "\xc3\x89QUILIBRE", "ST\xc3\x89R\xc3\x89O", "DYNAMIQUE", "COULEUR", "VOLUME", "VOLUME" };
        return n[workOrder (s)];
    }
    inline float metricOf (const MixReport& r, int m)
    {
        if (m >= 0 && m < MixReport::kZones) return r.zoneDev[(size_t) m];
        switch (m) { case 10: return (float) r.slope; case 11: return r.sibilance; case 12: return r.lowSideDb; case 13: return r.monoLossDb; default: return 0; }
    }
    // verdict d'une correction appliquée : 0 tenue, 1 améliorée, 2 inchangée, 3 allée trop loin
    inline int verdictOf (int m, float before, float after)
    {
        if (m >= 0 && m < MixReport::kZones)
        {
            if (before * after < 0 && std::abs (after) > 2.5f) return 3;
            if (std::abs (after) <= 2.0f || std::abs (after) <= std::abs (before) * 0.5f) return 0;
            return std::abs (after) <= std::abs (before) - 0.7f ? 1 : 2;
        }
        if (m == 10) { const float lo = -6.0f, hi = -2.5f; if (after >= lo && after <= hi) return 0; const bool dark = before < lo; if (dark ? after > hi : after < lo) return 3; return std::abs (after - before) > 0.4f ? 1 : 2; }
        if (m == 11) return after <= 9.0f ? 0 : after <= before - 1.0f ? 1 : 2;
        if (m == 12) return after <= -14.0f ? 0 : after <= before - 2.0f ? 1 : 2;
        if (m == 13) return after <= 4.0f ? 0 : after <= before - 1.0f ? 1 : 2;
        return 0;
    }
    inline juce::String metricText (int m, float v)
    {
        if (m == 10) return juce::String (v, 1) + " dB/oct";
        if (m == 13) return juce::String (v, 1) + " dB";
        return (v >= 0.05f ? "+" : "") + juce::String (v, 1) + " dB";
    }
    inline juce::String clock (double sec) { const int t = (int) std::round (sec); return juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2); }
    // début (s) du passage de 4 s le plus fort de l'écoute, -1 si l'écoute est trop courte
    inline double loudestAt (const MixReport& r)
    {
        const int W = (int) std::lround (4.0 / MixReport::kBlkSec), N = (int) r.blkMs.size();
        if (N < W * 3) return -1.0;
        double acc = 0, best = -1; int at = 0;
        for (int i = 0; i < N; ++i) { acc += r.blkMs[(size_t) i]; if (i >= W) acc -= r.blkMs[(size_t) (i - W)]; if (i >= W - 1 && acc > best) { best = acc; at = i - W + 1; } }
        return at * MixReport::kBlkSec;
    }

    // modules (mêmes valeurs que MasterMixProcessor::Module)
    enum { kModIn = 0, kModConsole, kModEq, kModComp, kModMulti, kModStereo, kModSat, kModLimit, kModOut };

    inline juce::String hz (double f) { return f >= 1000 ? juce::String (f / 1000.0, f >= 10000 ? 1 : 1) + " kHz" : juce::String ((int) std::round (f)) + " Hz"; }
    inline juce::String db1 (double d) { return (d >= 0.05 ? "+" : "") + juce::String (d, 1) + " dB"; }

    //---------------------------------------------------------------- plan de volume
    // Pas de cible de sonie fixée d'avance. On rejoue le limiteur sur le morceau entier (simulation par blocs
    // de 2,5 ms) et on monte le gain tant que son travail reste inaudible :
    //  - réduction moyenne pondérée par la sonie : 2,5 dB pour un mix à transitoires (le limiteur ne mord que
    //    sur les attaques), 1,8 dB pour un mix dense (la réduction y est continue et s'entend comme un écrasement) ;
    //  - sur les 1 % de passages les plus sollicités : 7 dB (transitoires) ou 5 dB (dense) ;
    //  - une marge crête / sonie d'au moins 7 dB, en dessous de laquelle le master « fatigue ».
    // L'écrêteur doux placé avant le limiteur prend en charge les toutes premières crêtes (1,5 dB / 0,8 dB).
    // chain : gain bloc par bloc de la chaîne réglée (EQ, couleur, compresseurs). Sans lui, le plan porte sur le mix brut ;
    // avec lui, « gain » est directement le gain du limiteur.
    // Destination de livraison : ce que le support impose (plafond, résolution, marge), pas une cible de sonie.
    struct Delivery
    {
        int id = 0; double ceiling = -1.0, minPlr = 7.0; int ditherBits = 24; bool vinyl = false;
        static Delivery get (int d)
        {
            switch (d)
            {
                case 1:  return { 1, -0.3, 7.0, 16, false };     // CD : 16 bits, plafond -0,3 dBTP
                case 2:  return { 2, -1.0, 9.0, 24, true };      // pré-master vinyle : dynamique, grave mono, aigus tenus
                default: return { 0, -1.0, 7.0, 24, false };     // streaming et fichiers : -1 dBTP (marge pour l'encodage)
            }
        }
        static const char* name (int d) { return d == 1 ? "CD" : d == 2 ? "Vinyle" : "Streaming"; }
        static constexpr int kCount = 3;
    };

    struct VolumePlan { bool ok = false, punchy = false; double gain = 0, lufs = -200, clipDb = 0.8, ceiling = -1.0; MixReport::Sim sim; };
    inline int planStyle (const MixReport& r)
    {
        const double density = juce::jlimit (0.0, 1.0, (14.0 - r.plr) / 6.0 * 0.6 + (8.0 - r.transient) / 6.0 * 0.4);
        return r.transient > 7.0 ? (int) lmix::punch : (density > 0.6 ? (int) lmix::modern : (int) lmix::loud);
    }
    inline VolumePlan planVolume (const MixReport& r, const std::vector<float>* chain = nullptr, const MixReport::LimModel* model = nullptr, const Delivery& dv = {})
    {
        VolumePlan p;
        p.ceiling = dv.ceiling;
        p.punchy = r.transient > 7.0;
        p.clipDb = p.punchy ? 1.5 : 0.8;
        const auto lm = model != nullptr ? *model : MixReport::LimModel::forStyle (planStyle (r));
        if (r.blkPk.size() <= 2000) return p;
        const double budAvg = p.punchy ? 2.5 : 1.8, budP99 = p.punchy ? 7.0 : 5.0, minPlr = dv.minPlr;
        auto ok = [&] (double g) { const auto sm = r.simulate (g, p.ceiling, p.clipDb, &lm, chain); return sm.grAvg <= budAvg && sm.grP99 <= budP99 && p.ceiling - sm.lufs >= minPlr; };
        double lo = -12.0, hi = 30.0;
        if (! ok (lo)) hi = lo;
        for (int it = 0; it < 24 && hi - lo > 0.05; ++it) { const double m = 0.5 * (lo + hi); (ok (m) ? lo : hi) = m; }
        p.gain = lo;
        p.sim = r.simulate (lo, p.ceiling, p.clipDb, &lm, chain);
        p.lufs = p.sim.lufs;
        p.ok = true;
        return p;
    }

    inline std::vector<Suggestion> adviseMix (const MixReport& r, float* targetOut = nullptr, const Delivery& dv = {})
    {
        std::vector<Suggestion> out;
        if (! r.valid) return out;
        auto add = [&] (Suggestion::Area a, int sev, juce::String t, juce::String d, std::vector<Change> c, int mod)
        { Suggestion s; s.area = a; s.severity = sev; s.title = t; s.detail = d; s.changes = std::move (c); s.module = mod; out.push_back (s); };

        //---------------------------------------------------------------- santé du fichier
        float inAdj = 0.0f;     // correction d'entrée proposée (prise en compte par les seuils et le gain final)
        if (r.clipped > 3) inAdj = -4.0f;
        else if (r.tp > -1.5 && r.integrated > -14.0) inAdj = (float) juce::jlimit (-8.0, -2.0, -(r.tp + 6.0));
        if (r.clipped > 3)
            add (Suggestion::health, 2, juce::String::fromUTF8 ("Le mix arrive déjà écrêté"),
                 juce::String::fromUTF8 ("J'entends ") + juce::String (r.clipped) + juce::String::fromUTF8 (" écrêtages dans le fichier de mix. Idéalement, réexporte le mix sans limiteur sur le bus master, 3 à 6 dB plus bas. En attendant, je baisse l'entrée pour que les étages analogiques ne soient pas attaqués trop fort."),
                 { Change::m ("in_gain", inAdj) }, kModIn);
        else if (r.tp > -1.5 && r.integrated > -14.0)
            add (Suggestion::health, 1, juce::String::fromUTF8 ("Peu de marge à l'entrée"),
                 juce::String::fromUTF8 ("Le mix monte à ") + db1 (r.tp) + juce::String::fromUTF8 (" true peak pour ") + juce::String (r.integrated, 1)
                 + juce::String::fromUTF8 (" LUFS : il est probablement déjà limité. Je redescends l'entrée pour retrouver de la marge dans la chaîne."),
                 { Change::m ("in_gain", inAdj) }, kModIn);
        if (r.dc > 0.002f)
            add (Suggestion::health, 1, juce::String::fromUTF8 ("Composante continue"),
                 juce::String::fromUTF8 ("Le mix a un décalage continu : il mange de la marge dans le limiteur. Le filtre DC du limiteur le retire."),
                 { Change::s ("lim", "dc", 1.0f) }, kModLimit);

        if (r.seconds < 45.0)
            add (Suggestion::health, 0, juce::String::fromUTF8 ("Analyse courte"),
                 juce::String::fromUTF8 ("Je n'ai écouté que ") + juce::String ((int) std::round (r.seconds)) + juce::String::fromUTF8 (" s. Le volume final et la dynamique se jugent sur le passage le plus fort, l'équilibre sur tout le titre : relance l'analyse sur le morceau entier (ou au moins un couplet et un refrain) avant de valider."),
                 {}, kModIn);
        if (std::abs (r.balanceDb) > 1.0f && r.corr > 0.2f)
            add (Suggestion::stereo, std::abs (r.balanceDb) > 2.0f ? 2 : 1, juce::String::fromUTF8 (r.balanceDb > 0 ? "Le mix penche à droite" : "Le mix penche à gauche"),
                 juce::String::fromUTF8 ("Sur l'ensemble du titre, le canal ") + juce::String::fromUTF8 (r.balanceDb > 0 ? "droit" : "gauche") + juce::String::fromUTF8 (" est ") + juce::String (std::abs (r.balanceDb), 1)
                 + juce::String::fromUTF8 (" dB plus fort que l'autre : le centre (voix, kick, basse) se décale. Je peux recentrer à la balance d'entrée, mais c'est à valider à l'oreille (un instrument placé d'un seul côté donne la même mesure) : ce point n'est pas inclus dans « Tout appliquer »."),
                 { Change::m ("in_bal", (float) juce::jlimit (-30.0, 30.0, (r.balanceDb > 0 ? -1.0 : 1.0) * 100.0 * (1.0 - std::pow (10.0, -std::abs (r.balanceDb) / 20.0)))) }, kModIn),
            out.back().manual = true;

        //---------------------------------------------------------------- infra-grave et grave
        const float sub = r.zoneDev[0], bass = r.zoneDev[1], lowMid = r.zoneDev[2], mid = r.zoneDev[3], pres = r.zoneDev[4], sibz = r.zoneDev[5], air = r.zoneDev[6];
        if (sub > 2.5f)
            add (Suggestion::tone, 2, juce::String::fromUTF8 ("Infra-grave trop chargé"),
                 juce::String::fromUTF8 ("Le bas sous 45 Hz est ") + db1 (sub) + juce::String::fromUTF8 (" au-dessus de la tendance du mix : ça prend de la place dans le limiteur sans s'entendre. Coupe-bas raide à 28 Hz et léger plateau."),
                 { Change::band (qmix::lowCut, 28.0f, 0, 0.71f, 0, 3), Change::band (qmix::lowShelf, 45.0f, juce::jmax (-3.0f, -sub * 0.4f), 0.7f) }, kModEq);
        else
            add (Suggestion::tone, 0, juce::String::fromUTF8 ("Nettoyage de l'infra-grave"),
                 juce::String::fromUTF8 ("Rien d'utile sous 22 Hz : un coupe-bas doux libère de la marge pour le volume final sans toucher au sub."),
                 { Change::band (qmix::lowCut, 22.0f, 0, 0.71f, 0, 2) }, kModEq);

        if (bass > 2.5f)
        {
            const float f = r.zonePeakHz[1] > 0 ? r.zonePeakHz[1] : 80.0f;
            add (Suggestion::tone, 2, juce::String::fromUTF8 ("Grave qui bourdonne"),
                 juce::String::fromUTF8 ("Le grave ressort de ") + db1 (bass) + juce::String::fromUTF8 (" vers ") + hz (f)
                 + juce::String::fromUTF8 (" : il masquera le kick et fera pomper le limiteur. Cloche large en phase linéaire."),
                 { Change::band (qmix::bell, f, juce::jmax (-3.5f, -bass * 0.6f), 0.9f) }, kModEq);
        }
        else if (bass < -3.0f)
            add (Suggestion::tone, 1, juce::String::fromUTF8 ("Grave en retrait"),
                 juce::String::fromUTF8 ("Le grave est ") + db1 (bass) + juce::String::fromUTF8 (" sous la tendance : le mix manque d'assise. ")
                 + (sub > 1.5f ? juce::String::fromUTF8 (" Le sub étant déjà chargé, je remonte le corps (cloche à 90 Hz) plutôt que tout le bas") : juce::String::fromUTF8 (" Plateau doux à 70 Hz"))
                 + juce::String::fromUTF8 (", et un transformateur Iron (relief vers 110 Hz) pour la densité.")
                 + (bass < -6.0f ? juce::String::fromUTF8 (" Au-delà de 6 dB de manque, le vrai remède est au mixage (niveau de la basse et du kick) : le mastering ne fait que compenser.") : juce::String()),
                 { sub > 1.5f ? Change::band (qmix::bell, 90.0f, juce::jmin (3.0f, -bass * 0.5f), 0.8f)
                              : Change::band (qmix::lowShelf, 70.0f, juce::jmin (3.0f, -bass * 0.5f), 0.7f),
                   Change::m ("xfmr_type", 2.0f) }, kModEq);

        if (lowMid > 2.0f)
        {
            const float f = r.zonePeakHz[2] > 0 ? r.zonePeakHz[2] : 300.0f;
            add (Suggestion::tone, 2, juce::String::fromUTF8 ("Bas médium boueux"),
                 juce::String::fromUTF8 ("Accumulation de ") + db1 (lowMid) + juce::String::fromUTF8 (" autour de ") + hz (f)
                 + juce::String::fromUTF8 (" : c'est ce qui rend le mix épais et flou. Cloche en Mid seulement, pour garder la largeur des guitares et des nappes."),
                 { Change::band (qmix::bell, f, juce::jmax (-3.0f, -lowMid * 0.6f), 1.2f, qmix::mid) }, kModEq);
        }
        else if (lowMid < -3.0f)
            add (Suggestion::tone, 1, juce::String::fromUTF8 ("Mix un peu maigre"),
                 juce::String::fromUTF8 ("Le bas médium est en creux (") + db1 (lowMid) + juce::String::fromUTF8 (") : il manque du corps. Légère cloche large à 250 Hz et couleur console Vintage."),
                 { Change::band (qmix::bell, 250.0f, juce::jmin (2.0f, -lowMid * 0.4f), 0.7f), Change::m ("con_model", 3.0f), Change::m ("con_on", 1.0f) }, kModEq);

        if (mid > 2.0f)
        {
            const float f = r.zonePeakHz[3] > 0 ? r.zonePeakHz[3] : 900.0f;
            add (Suggestion::tone, 1, juce::String::fromUTF8 ("Médium « carton »"),
                 juce::String::fromUTF8 ("Bosse de ") + db1 (mid) + juce::String::fromUTF8 (" vers ") + hz (f) + juce::String::fromUTF8 (" : le son paraît nasal, en boîte. Cloche modérée."),
                 { Change::band (qmix::bell, f, juce::jmax (-2.5f, -mid * 0.5f), 1.4f) }, kModEq);
        }

        if (pres > 2.0f)
        {
            const float f = r.zonePeakHz[4] > 0 ? r.zonePeakHz[4] : 3000.0f;
            Change c = Change::band (qmix::bell, f, juce::jmax (-3.0f, -pres * 0.6f), 1.5f);
            const bool dynamicZone = r.zoneSpread[4] > r.zoneSpread[3] + 3.0f;
            if (dynamicZone) { c.dyn = true; c.gain = 0.0f; c.range = juce::jmax (-4.0f, -pres * 0.8f); c.thresh = -30.0f; }
            add (Suggestion::tone, 2, juce::String::fromUTF8 ("Présence agressive"),
                 juce::String::fromUTF8 ("La zone ") + hz (f) + juce::String::fromUTF8 (" dépasse de ") + db1 (pres)
                 + (dynamicZone ? juce::String::fromUTF8 (" et seulement par moments (voix, cymbales) : bande dynamique qui n'agit que quand ça pique.")
                                : juce::String::fromUTF8 (" en permanence : le mix fatiguera l'oreille au volume final. Cloche douce.")),
                 { c }, kModEq);
        }
        else if (pres < -3.0f)
            add (Suggestion::tone, 1, juce::String::fromUTF8 ("Manque de présence"),
                 juce::String::fromUTF8 ("La présence (2 - 5 kHz) est ") + db1 (pres) + juce::String::fromUTF8 (" sous la tendance : la voix et l'attaque des instruments reculent. Cloche large à 3 kHz."),
                 { Change::band (qmix::bell, 3000.0f, juce::jmin (2.0f, -pres * 0.4f), 0.8f) }, kModEq);

        if (r.sibilance > 9.0f || sibz > 3.0f)
        {
            const float f = r.zonePeakHz[5] > 4000 ? r.zonePeakHz[5] : 7000.0f;
            Change c = Change::band (qmix::bell, f, 0.0f, 2.5f); c.dyn = true; c.range = -4.0f; c.thresh = -32.0f;
            add (Suggestion::tone, 2, "Sibilances",
                 juce::String::fromUTF8 ("Les « s » et les cymbales sautent de ") + db1 (r.sibilance) + juce::String::fromUTF8 (" par moments vers ") + hz (f)
                 + juce::String::fromUTF8 (". Le limiteur les rendrait encore plus dures : bande dynamique qui ne descend que sur les pointes."),
                 { c }, kModEq);
        }

        if (air < -3.0f)
            add (Suggestion::tone, 1, juce::String::fromUTF8 ("Pas assez d'air"),
                 juce::String::fromUTF8 ("Au-dessus de 10 kHz le mix tombe de ") + db1 (air) + juce::String::fromUTF8 (" sous sa tendance. Plateau Baxandall « Air » : il ouvre le haut sans pic agressif."),
                 { Change::m ("tone_air", juce::jmin (3.0f, -air * 0.5f)) }, kModEq);
        else if (air > 3.0f)
            add (Suggestion::tone, 1, juce::String::fromUTF8 ("Aigus brillants"),
                 juce::String::fromUTF8 ("Le haut du spectre est ") + db1 (air) + juce::String::fromUTF8 (" au-dessus de la tendance : souffle et cymbales vont griller au limiteur. Plateau doux à 12 kHz."),
                 { Change::band (qmix::highShelf, 12000.0f, juce::jmax (-2.5f, -air * 0.5f), 0.7f) }, kModEq);

        // pente globale
        if (r.slope < -6.0)
            add (Suggestion::tone, 1, "Mix sombre",
                 juce::String::fromUTF8 ("La pente du spectre est de ") + juce::String (r.slope, 1) + juce::String::fromUTF8 (" dB/octave : le mix sonne étouffé. J'incline la tonalité (Baxandall, pivot vers 1 kHz)."),
                 { Change::m ("tone_tilt", (float) juce::jlimit (0.5, 2.5, (-6.0 - r.slope) * 0.8 + 0.8)) }, kModEq);
        else if (r.slope > -2.5)
            add (Suggestion::tone, 1, "Mix brillant",
                 juce::String::fromUTF8 ("La pente du spectre est de ") + juce::String (r.slope, 1) + juce::String::fromUTF8 (" dB/octave : le mix tire vers l'aigu et sera fatigant fort. J'incline la tonalité vers le bas."),
                 { Change::m ("tone_tilt", (float) juce::jlimit (-2.5, -0.5, (-2.5 - r.slope) * 0.8 - 0.5)) }, kModEq);

        // résonances
        for (auto& res : r.resonances)
        {
            add (Suggestion::tone, 0, juce::String::fromUTF8 ("Résonance à ") + hz (res.hz),
                 juce::String::fromUTF8 ("Pic étroit de ") + db1 (res.db) + juce::String::fromUTF8 (" au-dessus du spectre voisin. À vérifier à l'oreille (une note tenue peut créer un pic) : encoche fine."),
                 { Change::band (qmix::bell, res.hz, juce::jmax (-3.0f, -res.db * 0.4f), 5.0f) }, kModEq);
            out.back().manual = true;
        }

        //---------------------------------------------------------------- stéréo
        if (r.lowSideDb > -14.0f || r.lowCorr < 0.6f)
            add (Suggestion::stereo, 2, juce::String::fromUTF8 ("Grave trop large"),
                 juce::String::fromUTF8 ("Sous 120 Hz, le Side est à ") + db1 (r.lowSideDb) + juce::String::fromUTF8 (" (corrélation ") + juce::String (r.lowCorr, 2)
                 + juce::String::fromUTF8 (") : le grave flotte et perd en impact sur les systèmes mono. Basses en mono par filtre elliptique."),
                 { Change::m ("st_on", 1.0f), Change::m ("st_mono", r.lowSideDb > -8.0f ? 140.0f : 110.0f), Change::m ("st_slope", 1.0f) }, kModStereo);
        else
            add (Suggestion::stereo, 0, juce::String::fromUTF8 ("Grave centré"),
                 juce::String::fromUTF8 ("Le grave est déjà bien centré. Une sécurité elliptique à 60 Hz suffit pour garder un sub solide."),
                 { Change::m ("st_on", 1.0f), Change::m ("st_mono", 60.0f), Change::m ("st_slope", 0.0f) }, kModStereo);
        if (r.corr < 0.15f)
            add (Suggestion::stereo, 2, "Risque de phase",
                 juce::String::fromUTF8 ("La corrélation moyenne est de ") + juce::String (r.corr, 2) + juce::String::fromUTF8 (" : des éléments s'annulent en mono. Vérifie la phase dans le mix ; en mastering je resserre l'image."),
                 { Change::m ("st_width", 85.0f) }, kModStereo);
        else if (r.sideDb < -15.0f && r.corr > 0.85f)
            add (Suggestion::stereo, 1, juce::String::fromUTF8 ("Image étroite"),
                 juce::String::fromUTF8 ("Le Side n'est qu'à ") + db1 (r.sideDb) + juce::String::fromUTF8 (" du total : le mix paraît serré au centre. J'élargis au-dessus du grave (le grave reste mono)."),
                 { Change::m ("st_width", 118.0f) }, kModStereo);

        //---------------------------------------------------------------- dynamique et plan de volume
        const double density = juce::jlimit (0.0, 1.0, (14.0 - r.plr) / 6.0 * 0.6 + (8.0 - r.transient) / 6.0 * 0.4);
        const auto vp = planVolume (r, nullptr, nullptr, dv);
        const bool punchy = vp.punchy;
        const double ceiling = vp.ceiling, clipDb = vp.clipDb;
        const mm::MixReport::Sim plan = vp.sim;
        // morceau trop court pour la simulation : marge crête / sonie déduite de la densité
        const double planG = vp.ok ? vp.gain : std::numeric_limits<double>::quiet_NaN();
        const double targetI = vp.ok ? vp.lufs : ceiling - (9.5 - 2.0 * density);
        if (targetOut != nullptr) *targetOut = (float) targetI;
        // compression lente (glue) selon l'écart de niveau du morceau
        float glue = 0;
        if (r.lra > 7.0 || r.plr > 13.0) glue = (float) juce::jlimit (1.5, 3.0, std::max ((r.lra - 5.0) * 0.4 + 1.0, (r.plr - 11.0) * 0.4));
        else if (r.lra > 4.0) glue = 1.5f;
        if (glue > 0)
            add (Suggestion::dynamics, 1, juce::String::fromUTF8 ("Cohésion (glue)"),
                 (r.lra > 4.0 ? juce::String::fromUTF8 ("Le morceau varie de ") + juce::String (r.lra, 1) + juce::String::fromUTF8 (" LU entre ses parties")
                              : juce::String::fromUTF8 ("Les crêtes dépassent de ") + juce::String (r.plr, 1) + juce::String::fromUTF8 (" dB la sonie moyenne"))
                 + juce::String::fromUTF8 (" : une compression lente à lampe (Vari-Mu, ")
                 + juce::String (glue, 1) + juce::String::fromUTF8 (" dB de réduction environ) soude le mix et prépare le limiteur, sans écraser les attaques."),
                 { Change::m ("comp_on", 1.0f), Change::m ("comp_type", 1.0f), Change::m ("vmu_thresh", (float) juce::jlimit (-30.0, -8.0, r.integrated + inAdj + 4.0 - glue)),
                   Change::m ("vmu_attack", punchy ? 8.0f : 4.0f), Change::m ("vmu_release", r.lra > 9.0 ? 3.0f : 2.0f), Change::m ("vmu_makeup", glue * 0.8f) }, kModComp);
        if (r.plr > 12.0 && punchy)
            add (Suggestion::dynamics, 1, juce::String::fromUTF8 ("Crêtes de batterie à canaliser"),
                 juce::String::fromUTF8 ("Les transitoires dépassent de ") + db1 (r.transient) + juce::String::fromUTF8 (" le niveau moyen : un VCA lent (attaque 30 ms, ratio 2:1) les arrondit avant le limiteur sans tuer le claquement."),
                 { Change::m ("vca_on", 1.0f), Change::m ("vca_ratio", 2.0f), Change::m ("vca_attack", 5.0f), Change::m ("vca_release", 5.0f),
                   Change::m ("vca_thresh", (float) juce::jlimit (-30.0, -6.0, r.integrated + inAdj + 6.0)), Change::m ("vca_makeup", 1.0f) }, kModComp);
        if (r.zoneSpread[1] > r.zoneSpread[3] + 4.0f)
            add (Suggestion::dynamics, 1, juce::String::fromUTF8 ("Grave irrégulier"),
                 juce::String::fromUTF8 ("Le grave varie de ") + juce::String (r.zoneSpread[1], 1) + juce::String::fromUTF8 (" dB contre ") + juce::String (r.zoneSpread[3], 1)
                 + juce::String::fromUTF8 (" dB pour le médium : certaines notes de basse sortent. Compression multibande sur la bande basse seulement."),
                 { Change::m ("mb_on", 1.0f), Change::s ("multi", "xo1", 150.0f), Change::s ("multi", "peak", 35.0f), Change::s ("multi", "b1_pr", 6.0f),
                   Change::s ("multi", "b2_pr", -10.0f), Change::s ("multi", "b3_pr", -12.0f), Change::s ("multi", "b4_pr", -12.0f) }, kModMulti);

        {
            const int style = planStyle (r);
            const float clip = (float) (clipDb > 1.0 ? 20.0 : 10.0);
            const double gainNow = std::isfinite (planG) ? planG : targetI - r.integrated;
            juce::String why = std::isfinite (planG)
                ? juce::String::fromUTF8 ("J'ai rejoué le limiteur sur tout le morceau : à ") + juce::String (targetI, 1)
                  + juce::String::fromUTF8 (" LUFS il travaille ") + juce::String (plan.grAvg, 1) + juce::String::fromUTF8 (" dB en moyenne et ") + juce::String (plan.grP99, 1)
                  + juce::String::fromUTF8 (" dB sur les passages les plus forts. Plus haut, ")
                  + (punchy ? juce::String::fromUTF8 ("les attaques de batterie commenceraient à s'écraser.") : juce::String::fromUTF8 ("le mix, déjà dense, commencerait à pomper et à durcir."))
                : juce::String::fromUTF8 ("Vu sa densité, le mix tient ") + juce::String (ceiling - targetI, 1) + juce::String::fromUTF8 (" dB de marge crête / sonie sans saturation audible.");
            add (Suggestion::loudness, 2, juce::String::fromUTF8 ("Volume final : ") + juce::String (targetI, 1) + " LUFS",
                 juce::String::fromUTF8 ("Le mix est à ") + juce::String (r.integrated, 1) + juce::String::fromUTF8 (" LUFS avec ") + juce::String (r.plr, 1)
                 + juce::String::fromUTF8 (" dB de dynamique crête / sonie. ") + why
                  + (loudestAt (r) >= 0 ? juce::String::fromUTF8 (" Passage le plus fort à ") + clock (loudestAt (r)) + juce::String::fromUTF8 (" de l'écoute : c'est là qu'il faut juger le limiteur.") : juce::String())
                 + juce::String::fromUTF8 (" Livraison ") + Delivery::name (dv.id) + juce::String::fromUTF8 (" : plafond ") + juce::String (ceiling, 1) + juce::String::fromUTF8 (" dBTP, au moins ") + juce::String (dv.minPlr, 0) + juce::String::fromUTF8 (" dB de marge crête / sonie. Style ") + juce::String (lmix::styleName (style))
                 + juce::String::fromUTF8 (", écrêtage doux sur les premières crêtes. Au moment d'appliquer, le plan est recalculé avec la chaîne réglée (EQ, couleur, compresseurs) : appliquez-le en dernier."),
                 { Change::m ("lim_on", 1.0f), Change::m ("lim_gain", (float) juce::jlimit (-12.0, 30.0, gainNow - inAdj)), Change::m ("lim_ceiling", (float) ceiling),
                   Change::m ("lim_tp", 1.0f), Change::m ("lim_style", (float) style), Change::s ("lim", "clip", clip),
                   Change::m ("lim_transient", punchy ? 30.0f : 10.0f), Change::s ("lim", "os", 3.0f) }, kModLimit);
            out.back().planGain = gainNow;
        }

        //---------------------------------------------------------------- couleur
        if (r.slope < -5.0 || lowMid < -1.5f)
            add (Suggestion::colour, 0, "Couleur",
                 juce::String::fromUTF8 ("Mix plutôt doux et rond : une console Vintage et le transformateur Iron ajoutent de la densité sans durcir le haut."),
                 { Change::m ("con_on", 1.0f), Change::m ("con_model", 3.0f), Change::m ("con_drive", 2.0f), Change::m ("xfmr_type", 2.0f), Change::m ("xfmr_drive", 30.0f) }, kModConsole);
        else if (r.slope > -3.5 || pres > 1.0f)
        {
            // le grave en retrait a déjà reçu le transformateur Iron, le bas médium en creux la console Vintage : la couleur ne les défait pas
            const bool ironKept = bass < -3.0f, vintageKept = lowMid < -3.0f;
            std::vector<Change> c { Change::m ("con_on", 1.0f), Change::m ("con_drive", 1.0f), Change::m ("con_mix", 60.0f), Change::m ("xfmr_drive", 15.0f) };
            if (! vintageKept) c.push_back (Change::m ("con_model", 4.0f));
            if (! ironKept) c.push_back (Change::m ("xfmr_type", 1.0f));
            add (Suggestion::colour, 0, "Couleur",
                 juce::String::fromUTF8 ("Mix déjà clair : je garde une couleur propre (")
                 + juce::String::fromUTF8 (ironKept ? "transformateur Iron peu poussé pour l'assise du grave" : "transformateur Nickel")
                 + juce::String::fromUTF8 (vintageKept ? ", console Vintage légère" : ", console Crisp légère") + juce::String::fromUTF8 (") pour ne pas ajouter de dureté."),
                 c, kModConsole);
        }
        else
            add (Suggestion::colour, 0, "Couleur",
                 juce::String::fromUTF8 ("Équilibre sain : une touche de bande (30 ips, mélange 40 %) arrondit les crêtes et colle le haut du spectre."),
                 { Change::m ("sat_on", 1.0f), Change::m ("tape_speed", 1.0f), Change::m ("tape_drive", 3.0f), Change::m ("tape_mix", 40.0f) }, kModSat);

        // ce que chaque correction vise, pour le bilan au contrôle du master
        {
            struct T { const char* title; int metric; };
            static const T tt[] = {
            { "Infra-grave trop chargé", 0 },
            { "Grave qui bourdonne", 1 },
            { "Grave en retrait", 1 },
            { "Bas médium boueux", 2 },
            { "Mix un peu maigre", 2 },
            { "Médium « carton »", 3 },
            { "Présence agressive", 4 },
            { "Manque de présence", 4 },
            { "Pas assez d'air", 6 },
            { "Aigus brillants", 6 },
            { "Grave trop large", 12 },
            { "Mix sombre", 10 }, { "Mix brillant", 10 }, { "Sibilances", 11 } };
            for (auto& x : out)
                for (auto& t : tt)
                    if (x.title == juce::String::fromUTF8 (t.title))
                    {
                        x.metric = t.metric;
                        if (t.metric == 11 && r.sibilance <= 9.0f) x.metric = 5;      // déclenchée par la zone 5 - 10 kHz, pas par les pointes
                        x.before = metricOf (r, x.metric);
                    }
        }

        //---------------------------------------------------------------- diagnostic d'ouverture : ce que dirait l'ingénieur avant de toucher à quoi que ce soit
        {
            int imp = 0, rec = 0; for (auto& x : out) { if (x.changes.empty() || x.manual) continue; if (x.severity == 2) ++imp; else if (x.severity == 1) ++rec; }
            juce::StringArray back;      // ce que le mastering ne rattrape pas
            if (r.clipped > 3) back.add (juce::String::fromUTF8 ("écrêtages dans le fichier (réexporter sans limiteur, 3 à 6 dB plus bas)"));
            else if (r.plr < 8.5 && r.tp > -1.5) back.add (juce::String::fromUTF8 ("mix déjà limité, ") + juce::String (r.plr, 1) + juce::String::fromUTF8 (" dB de marge crête / sonie (réexporter sans limiteur de bus)"));
            if (bass < -6.0f) back.add (juce::String::fromUTF8 ("grave très en retrait, ") + db1 (bass) + juce::String::fromUTF8 (" (niveau de la basse et du kick)"));
            if (r.corr < 0.15f || r.monoLossDb > 6.0f) back.add (juce::String::fromUTF8 ("problème de phase : ") + juce::String (r.monoLossDb, 1) + juce::String::fromUTF8 (" dB perdus en mono (pistes doublées, élargisseurs)"));
            if (r.sibilance > 13.0f) back.add (juce::String::fromUTF8 ("sibilances très fortes, ") + db1 (r.sibilance) + juce::String::fromUTF8 (" (dé-esseur sur la voix)"));
            const juce::String tone = juce::String::fromUTF8 (r.slope < -6.0 ? "sombre" : r.slope > -2.5 ? "brillant" : "équilibré en tonalité");
            const juce::String dyn = juce::String::fromUTF8 (r.transient > 7.0 ? "à transitoires marquées" : density > 0.6 ? "dense" : "de dynamique moyenne");
            const juce::String img = juce::String::fromUTF8 (r.corr < 0.15f ? ", image instable" : (r.sideDb < -15.0f && r.corr > 0.85f) ? ", image étroite" : "");
            const double at = loudestAt (r);
            juce::String d = juce::String::fromUTF8 ("Mix ") + tone + ", " + dyn + img + " : " + juce::String (r.integrated, 1) + " LUFS, " + juce::String (r.plr, 1) + juce::String::fromUTF8 (" dB de marge crête / sonie. ")
                           + juce::String (imp) + juce::String::fromUTF8 (imp > 1 ? " corrections importantes, " : " correction importante, ") + juce::String (rec) + juce::String::fromUTF8 (rec > 1 ? " conseillées" : " conseillée")
                           + (at >= 0 ? juce::String::fromUTF8 (" ; passage le plus fort à ") + clock (at) + juce::String::fromUTF8 (" de l'écoute") : juce::String()) + ". "
                           + juce::String::fromUTF8 (back.isEmpty() ? "Rien ne demande de revenir au mixage." : "Voir « À reprendre au mixage ».");
            Suggestion s; s.area = Suggestion::health; s.severity = back.isEmpty() ? 0 : 2; s.module = kModIn; s.origin = 5;
            s.title = juce::String::fromUTF8 (back.isEmpty() ? "Diagnostic : mix prêt pour le mastering" : "Diagnostic : mix à reprendre avant mastering");
            s.detail = d;
            out.push_back (s);
            if (! back.isEmpty())
            {
                Suggestion m; m.area = Suggestion::health; m.severity = 2; m.module = kModIn; m.origin = 5;
                m.title = juce::String::fromUTF8 ("À reprendre au mixage");
                juce::String t = back.joinIntoString (" ; ");
                if (t.length() > 170) { juce::StringArray sh; for (auto& x : back) sh.add (x.upToFirstOccurrenceOf (" (", false, false)); t = sh.joinIntoString (" ; "); }
                m.detail = juce::String::fromUTF8 ("Le mastering compense mais ne répare pas : ") + t + ".";
                out.push_back (m);
            }
        }

        // ordre de la séance : diagnostic, fichier, équilibre, stéréo, dynamique, couleur, volume en dernier ; dans chaque étape, le plus important d'abord
        std::stable_sort (out.begin(), out.end(), [] (const Suggestion& a, const Suggestion& b)
        {
            const int oa = a.origin == 5 ? -1 : workOrder (a), ob = b.origin == 5 ? -1 : workOrder (b);
            return oa != ob ? oa < ob : (a.origin == 5 ? false : a.severity > b.severity);
        });
        return out;
    }

    // contrôle du master : r = analyse de la sortie, get = valeur actuelle d'un paramètre de MasterMix
    inline std::vector<Suggestion> adviseMaster (const MixReport& r, std::function<float (const char*)> get, float targetLufs = -200.0f, const MixReport* in = nullptr, const Delivery& dv = {})
    {
        std::vector<Suggestion> out;
        if (! r.valid) return out;
        auto add = [&] (Suggestion::Area a, int sev, juce::String t, juce::String d, std::vector<Change> c, int mod)
        { Suggestion s; s.area = a; s.severity = sev; s.title = t; s.detail = d; s.changes = std::move (c); s.module = mod; out.push_back (s); };
        const float limGain = get ("lim_gain");
        if (r.limGrAvg > 4.5f)
            add (Suggestion::loudness, 2, juce::String::fromUTF8 ("Le limiteur travaille trop"),
                 juce::String::fromUTF8 ("Réduction moyenne de ") + juce::String (r.limGrAvg, 1) + juce::String::fromUTF8 (" dB : au-delà de 4 dB on entend l'écrasement et la distorsion. Je rends 1.5 dB au limiteur et je confie le reste à l'écrêteur doux et à la multibande."),
                 { Change::m ("lim_gain", limGain - 1.5f), Change::s ("lim", "clip", 25.0f), Change::m ("mb_on", 1.0f) }, kModLimit);
        else if (targetLufs > -100.0f && r.integrated < targetLufs - 0.6 && r.limGrAvg < 3.5f && r.plr > 7.5)
        {
            const float up = (float) juce::jlimit (0.5, 4.0 - (double) r.limGrAvg, targetLufs - r.integrated);
            add (Suggestion::loudness, 2, juce::String::fromUTF8 ("Encore ") + db1 (up) + juce::String::fromUTF8 (" à gagner"),
                 juce::String::fromUTF8 ("Le master est à ") + juce::String (r.integrated, 1) + juce::String::fromUTF8 (" LUFS pour une cible de ") + juce::String (targetLufs, 1)
                 + juce::String::fromUTF8 (" (les corrections d'EQ ont retiré un peu d'énergie). Le limiteur ne travaille que ") + juce::String (r.limGrAvg, 1)
                 + juce::String::fromUTF8 (" dB : on peut monter son gain sans saturer."),
                 { Change::m ("lim_gain", limGain + up) }, kModLimit);
        }
        else if (r.limGrAvg < 1.0f && r.plr > 10.0)
            add (Suggestion::loudness, 1, juce::String::fromUTF8 ("Encore de la marge"),
                 juce::String::fromUTF8 ("Le limiteur ne travaille que ") + juce::String (r.limGrAvg, 1) + juce::String::fromUTF8 (" dB et le PLR est de ") + juce::String (r.plr, 1)
                 + juce::String::fromUTF8 (" dB : on peut gagner 1.5 dB sans risque."),
                 { Change::m ("lim_gain", limGain + 1.5f) }, kModLimit);
        if (targetLufs > -100.0f && r.integrated > targetLufs + 0.7 && r.limGrAvg <= 4.5f && r.plr >= dv.minPlr - 0.5)
        {
            const float down = (float) juce::jlimit (0.5, 4.0, r.integrated - targetLufs);
            add (Suggestion::loudness, 1, juce::String::fromUTF8 ("Plus fort que le plan : ") + db1 (-down),
                 juce::String::fromUTF8 ("Le master sort à ") + juce::String (r.integrated, 1) + juce::String::fromUTF8 (" LUFS alors que le plan de volume visait ") + juce::String (targetLufs, 1)
                 + juce::String::fromUTF8 (" : la compression et la couleur ont ajouté de la densité après le calcul. Le limiteur travaille donc plus que prévu (")
                 + juce::String (r.limGrAvg, 1) + juce::String::fromUTF8 (" dB). Je redescends son gain pour revenir au niveau où il reste inaudible."),
                 { Change::m ("lim_gain", limGain - down) }, kModLimit);
        }
        if (r.plr < dv.minPlr - 0.5)
            add (Suggestion::loudness, 2, juce::String::fromUTF8 ("Master trop écrasé"),
                 juce::String::fromUTF8 ("PLR de ") + juce::String (r.plr, 1) + juce::String::fromUTF8 (" dB")
                 + (dv.vinyl ? juce::String::fromUTF8 (" : pour une gravure vinyle, il faut au moins 9 dB (un master trop dense oblige le graveur à baisser le niveau du disque).") : juce::String::fromUTF8 (" : le master perd ses attaques et fatigue."))
                 + juce::String::fromUTF8 (" Je redescends le gain du limiteur de 2 dB."),
                 { Change::m ("lim_gain", limGain - 2.0f) }, kModLimit);
        if (r.tp > dv.ceiling + 0.2)
            add (Suggestion::health, 2, juce::String::fromUTF8 ("Crêtes true peak"),
                 juce::String::fromUTF8 ("La sortie atteint ") + db1 (r.tp) + juce::String::fromUTF8 (" dBTP : risque de saturation à la conversion et à l'encodage (MP3, AAC). Limitation true peak, plafond de la livraison ") + juce::String (Delivery::name (dv.id)) + ".",
                 { Change::m ("lim_tp", 1.0f), Change::m ("lim_ceiling", (float) dv.ceiling) }, kModLimit);
        if (r.lowLossDb > 1.5f)
            add (Suggestion::dynamics, 1, juce::String::fromUTF8 ("Le grave s'est tassé"),
                 juce::String::fromUTF8 ("Le grave a perdu ") + db1 (r.lowLossDb) + juce::String::fromUTF8 (" par rapport au médium entre l'entrée et la sortie : le limiteur réagit au kick et à la basse. Je les canalise avant lui (multibande) et je resserre le grave en mono."),
                 { Change::m ("mb_on", 1.0f), Change::s ("multi", "xo1", 120.0f), Change::s ("multi", "b1_pr", 6.0f), Change::m ("st_mono", juce::jmax (get ("st_mono"), 120.0f)) }, kModMulti);
        if (r.transientLoss > 2.0f && r.limGrAvg > 1.0f)
            add (Suggestion::dynamics, 2, juce::String::fromUTF8 ("Attaques tassées"),
                 juce::String::fromUTF8 ("Les transitoires ont perdu ") + juce::String (r.transientLoss, 1)
                 + juce::String::fromUTF8 (" dB entre l'entrée et la sortie : la caisse claire et le kick claquent moins. Je laisse passer plus d'attaque au limiteur, je confie un peu plus de crêtes à l'écrêteur et je rends 0.7 dB."),
                 { Change::m ("lim_transient", juce::jmin (100.0f, get ("lim_transient") + 25.0f)), Change::s ("lim", "clip", 25.0f), Change::m ("lim_gain", limGain - 0.7f) }, kModLimit);
        //---------------------------------------------------------------- équilibre tonal du master (après toute la chaîne)
        // Le mono du grave, le limiteur et la saturation déplacent l'équilibre : ce qui a été corrigé à l'entrée
        // peut ne plus l'être en sortie. Retouches relatives (ajoutées aux bandes déjà posées), seuils un peu plus larges
        // qu'à l'analyse du mix pour ne pas tourner en rond.
        {
            const float bass = r.zoneDev[1], lowMid = r.zoneDev[2], pres = r.zoneDev[4], air = r.zoneDev[6];
            const float bIn = in != nullptr && in->valid ? in->zoneDev[1] : bass;
            if (bass < -3.5f)
                add (Suggestion::tone, 1, juce::String::fromUTF8 ("Le grave manque encore"),
                     juce::String::fromUTF8 ("En sortie, le grave est toujours ") + db1 (bass) + juce::String::fromUTF8 (" sous la tendance")
                     + (bIn - bass > -1.0f ? juce::String::fromUTF8 (" : le mono sous 120 Hz et le limiteur ont repris ce que l'EQ avait rendu.") : juce::String ("."))
                     + juce::String::fromUTF8 (" J'ajoute un peu de corps vers 90 Hz."),
                     { Change::more (qmix::bell, 90.0f, juce::jmin (2.0f, -bass * 0.35f), 0.8f) }, kModEq);
            else if (bass > 3.0f)
                add (Suggestion::tone, 1, juce::String::fromUTF8 ("Grave trop présent en sortie"),
                     juce::String::fromUTF8 ("Le grave dépasse la tendance de ") + db1 (bass) + juce::String::fromUTF8 (" : il fait travailler le limiteur pour rien. Je le redescends un peu."),
                     { Change::more (qmix::bell, 90.0f, juce::jmax (-2.0f, -bass * 0.35f), 0.8f) }, kModEq);
            if (lowMid > 2.5f)
                add (Suggestion::tone, 1, juce::String::fromUTF8 ("Encore un peu de boue"),
                     juce::String::fromUTF8 ("Le bas médium reste ") + db1 (lowMid) + juce::String::fromUTF8 (" au-dessus de la tendance vers ") + hz (r.zonePeakHz[2] > 0 ? r.zonePeakHz[2] : 300.0f) + ".",
                     { Change::more (qmix::bell, r.zonePeakHz[2] > 0 ? r.zonePeakHz[2] : 300.0f, juce::jmax (-1.5f, -lowMid * 0.35f), 1.2f, qmix::mid) }, kModEq);
            if (pres > 2.5f)
                add (Suggestion::tone, 1, juce::String::fromUTF8 ("Présence durcie"),
                     juce::String::fromUTF8 ("Après limitation, la zone 2 - 5 kHz ressort de ") + db1 (pres) + juce::String::fromUTF8 (" : elle fatiguera à fort volume. Légère cloche."),
                     { Change::more (qmix::bell, r.zonePeakHz[4] > 0 ? r.zonePeakHz[4] : 3000.0f, juce::jmax (-1.5f, -pres * 0.35f), 1.4f) }, kModEq);
            if (air > 3.5f)
                add (Suggestion::tone, 1, juce::String::fromUTF8 ("Haut du spectre trop vif"),
                     juce::String::fromUTF8 ("Au-dessus de 10 kHz le master est ") + db1 (air) + juce::String::fromUTF8 (" au-dessus de sa tendance : je retire un peu d'air."),
                     { Change::m ("tone_air", get ("tone_air") - juce::jmin (1.5f, air * 0.3f)) }, kModEq);
            else if (air < -3.5f)
                add (Suggestion::tone, 1, juce::String::fromUTF8 ("Le haut s'est éteint"),
                     juce::String::fromUTF8 ("Au-dessus de 10 kHz le master est ") + db1 (air) + juce::String::fromUTF8 (" sous sa tendance : la bande et le limiteur ont arrondi le haut. Un peu plus d'air."),
                     { Change::m ("tone_air", juce::jmin (4.0f, get ("tone_air") + juce::jmin (1.5f, -air * 0.3f))) }, kModEq);
        }
        //---------------------------------------------------------------- écoute en mono (téléphones, enceintes connectées, clubs)
        if (r.monoLossDb > 4.0f)
            add (Suggestion::stereo, r.monoLossDb > 6.0f ? 2 : 1, juce::String::fromUTF8 ("Le master fond en mono"),
                 juce::String::fromUTF8 ("Écouté en mono, le master perd ") + juce::String (r.monoLossDb, 1) + juce::String::fromUTF8 (" dB (un mix sain en perd 1 à 3) : des éléments larges ou hors phase disparaissent sur un téléphone ou une enceinte connectée. Je resserre l'image ; vérifie avec l'écoute Mono.")
                 + (in != nullptr && in->valid && in->monoLossDb > 4.0f ? juce::String::fromUTF8 (" Le mix arrivait déjà ainsi : le vrai remède est au mixage (phase des pistes doublées, élargisseurs).") : juce::String()),
                 { Change::m ("st_on", 1.0f), Change::m ("st_width", juce::jmax (60.0f, get ("st_width") - (r.monoLossDb > 6.0f ? 25.0f : 15.0f))) }, kModStereo);
        if (r.sibilance > 9.0f)
            add (Suggestion::tone, 1, juce::String::fromUTF8 ("Aigus durcis au limiteur"),
                 juce::String::fromUTF8 ("Les sibilances ressortent de ") + db1 (r.sibilance) + juce::String::fromUTF8 (" après traitement. Bande dynamique à 7 kHz."),
                 { [] { Change c = Change::band (qmix::bell, 7000.0f, 0.0f, 2.5f); c.dyn = true; c.range = -4.0f; c.thresh = -32.0f; return c; }() }, kModEq);
        if (out.empty())
            add (Suggestion::loudness, 0, juce::String::fromUTF8 ("Master validé"),
                 juce::String::fromUTF8 ("Sonie ") + juce::String (r.integrated, 1) + juce::String::fromUTF8 (" LUFS, PLR ") + juce::String (r.plr, 1)
                 + juce::String::fromUTF8 (" dB, true peak ") + db1 (r.tp) + juce::String::fromUTF8 (", limiteur à ") + juce::String (r.limGrAvg, 1)
                 + juce::String::fromUTF8 (" dB en moyenne : fort, propre et équilibré. Rien à corriger."), {}, kModLimit);
        //---------------------------------------------------------------- ce que feront les plateformes (information, pas une cible)
        {
            // Normalisation de sonie à l'écoute : -14 LUFS chez Spotify, YouTube, Tidal et Amazon Music, -16 LUFS chez Apple Music
            // (valeurs observées fin 2026 ; YouTube ne remonte jamais un titre plus faible).
            const double d14 = -14.0 - r.integrated, d16 = -16.0 - r.integrated;
            juce::String t = juce::String::fromUTF8 ("À ") + juce::String (r.integrated, 1) + juce::String::fromUTF8 (" LUFS, ");
            if (d14 < -0.5)
                t += juce::String::fromUTF8 ("Spotify, YouTube, Tidal et Amazon Music (-14 LUFS) baisseront ce master de ") + juce::String (-d14, 1)
                   + juce::String::fromUTF8 (" dB, Apple Music (-16 LUFS) de ") + juce::String (-d16, 1)
                   + juce::String::fromUTF8 (" dB. Chez elles, il ne sonnera donc pas plus fort qu'un master plus dynamique : seuls ses ") + juce::String (r.plr, 1)
                   + juce::String::fromUTF8 (" dB de marge crête / sonie feront la différence. Sur CD, en téléchargement et en club, il garde son niveau.");
            else if (d14 > 0.5)
                t += juce::String::fromUTF8 ("ce master est sous le niveau de lecture des plateformes : Spotify et Tidal le remonteront (de ") + juce::String (std::min (d14, std::max (0.0, -1.0 - r.tp)), 1)
                   + juce::String::fromUTF8 (" dB au plus, sans dépasser -1 dBTP), YouTube le laissera tel quel")
                   + (d16 < -0.5 ? juce::String::fromUTF8 (", Apple Music (-16 LUFS) le baissera de ") + juce::String (-d16, 1) + " dB." : juce::String ("."));
            else
                t += juce::String::fromUTF8 ("ce master est au niveau de lecture de Spotify, YouTube, Tidal et Amazon Music (-14 LUFS) : il y sera joué tel quel ; Apple Music (-16 LUFS) le baissera de ")
                   + juce::String (-d16, 1) + " dB.";
            add (Suggestion::loudness, 0, juce::String::fromUTF8 ("Sur les plateformes"), t, {}, kModLimit);
        }
        {
            struct T { const char* title; int metric; };
            static const T tt[] = { { "Le grave manque encore", 1 }, { "Grave trop présent en sortie", 1 }, { "Encore un peu de boue", 2 }, { "Présence durcie", 4 },
                                    { "Haut du spectre trop vif", 6 }, { "Le haut s'est éteint", 6 }, { "Aigus durcis au limiteur", 11 } };
            for (auto& x : out) for (auto& t : tt) if (x.title == juce::String::fromUTF8 (t.title)) x.metric = t.metric;
        }
        std::stable_sort (out.begin(), out.end(), [] (const Suggestion& a, const Suggestion& b) { return a.severity > b.severity; });
        return out;
    }

    // Retouche d'une correction du mix qui n'a pas tenu au contrôle du master (zone du spectre z, écart mesuré en sortie).
    // Dose volontairement faible (35 % de l'écart, 1,5 dB au plus) : on avance par petites touches, un contrôle après chaque.
    inline bool retouchFor (const MixReport& r, int z, const juce::String& what, std::function<float (const char*)> get, Suggestion& s)
    {
        if (z < 0 || z >= MixReport::kZones) return false;
        const float d = r.zoneDev[(size_t) z];
        if (std::abs (d) < 1.2f) return false;
        static const float fc[MixReport::kZones] = { 40.0f, 90.0f, 300.0f, 900.0f, 3000.0f, 7000.0f, 12000.0f };
        static const float qq[MixReport::kZones] = { 0.7f, 0.8f, 1.2f, 1.4f, 1.4f, 2.0f, 0.7f };
        const float g = juce::jlimit (-1.5f, 1.5f, -d * 0.35f);
        const float f = (d > 0 && r.zonePeakHz[(size_t) z] > 0) ? r.zonePeakHz[(size_t) z] : fc[z];
        s = Suggestion(); s.area = Suggestion::tone; s.severity = 1; s.module = kModEq; s.metric = z;
        s.title = juce::String::fromUTF8 ("Retouche : ") + what.toLowerCase();
        s.detail = juce::String::fromUTF8 ("Sur le master, cette zone est encore à ") + db1 (d) + juce::String::fromUTF8 (" de la tendance : la première correction n'a pas suffi (le limiteur, le mono du grave et la couleur déplacent l'équilibre). J'ajoute ")
                 + db1 (g) + juce::String::fromUTF8 (" vers ") + hz (f) + juce::String::fromUTF8 (", puis relancez le contrôle.");
        if (z == 6) s.changes = { Change::m ("tone_air", juce::jlimit (-4.0f, 4.0f, get ("tone_air") + g)) };
        else if (z == 0) s.changes = { Change::more (qmix::lowShelf, 45.0f, g, 0.7f) };
        else s.changes = { Change::more (qmix::bell, f, g, qq[z], z == 2 && d > 0 ? (int) qmix::mid : 0) };
        return true;
    }
}
