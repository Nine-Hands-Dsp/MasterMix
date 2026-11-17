#pragma once
#include <juce_core/juce_core.h>
#include <functional>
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
        static Change m (const char* id, float v) { Change c; c.id = id; c.value = v; return c; }
        static Change s (const char* tgt, const char* id, float v) { Change c; c.kind = sub; c.target = tgt; c.id = id; c.value = v; return c; }
        static Change band (int type, float f, float g, float q, int place = 0, int slope = 3)
        { Change c; c.kind = eqBand; c.type = type; c.freq = f; c.gain = g; c.q = q; c.place = place; c.slope = slope; return c; }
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
    };

    // modules (mêmes valeurs que MasterMixProcessor::Module)
    enum { kModIn = 0, kModConsole, kModEq, kModComp, kModMulti, kModStereo, kModSat, kModLimit, kModOut };

    inline juce::String hz (double f) { return f >= 1000 ? juce::String (f / 1000.0, f >= 10000 ? 1 : 1) + " kHz" : juce::String ((int) std::round (f)) + " Hz"; }
    inline juce::String db1 (double d) { return (d >= 0.05 ? "+" : "") + juce::String (d, 1) + " dB"; }

    inline std::vector<Suggestion> adviseMix (const MixReport& r, float* targetOut = nullptr)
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
                 juce::String::fromUTF8 ("Le grave est ") + db1 (bass) + juce::String::fromUTF8 (" sous la tendance : le mix manque d'assise. Plateau doux à 70 Hz, et un transformateur Iron (relief vers 110 Hz) pour la densité."),
                 { Change::band (qmix::lowShelf, 70.0f, juce::jmin (2.5f, -bass * 0.5f), 0.7f), Change::m ("xfmr_type", 2.0f) }, kModEq);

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
            add (Suggestion::tone, 0, juce::String::fromUTF8 ("Résonance à ") + hz (res.hz),
                 juce::String::fromUTF8 ("Pic étroit de ") + db1 (res.db) + juce::String::fromUTF8 (" au-dessus du spectre voisin. À vérifier à l'oreille (une note tenue peut créer un pic) : encoche fine."),
                 { Change::band (qmix::bell, res.hz, juce::jmax (-3.0f, -res.db * 0.4f), 5.0f) }, kModEq);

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
        // densité : un mix déjà dense (PLR bas, peu de transitoires) supporte moins de limitation avant de saturer
        const double density = juce::jlimit (0.0, 1.0, (14.0 - r.plr) / 6.0 * 0.6 + (8.0 - r.transient) / 6.0 * 0.4);
        const double targetPlr = 9.5 - 2.0 * density;                // 7.5 (dense) à 9.5 dB (aéré)
        const double ceiling = -1.0;
        const double targetI = ceiling - targetPlr;
        if (targetOut != nullptr) *targetOut = (float) targetI;
        const bool punchy = r.transient > 7.0;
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
            const double gain = targetI - r.integrated - inAdj;
            const int style = punchy ? (int) lmix::punch : (density > 0.6 ? (int) lmix::modern : (int) lmix::loud);
            const float clip = gain > 9.0 ? 20.0f : gain > 6.0 ? 10.0f : 0.0f;
            add (Suggestion::loudness, 2, juce::String::fromUTF8 ("Volume final : ") + juce::String (targetI, 1) + " LUFS",
                 juce::String::fromUTF8 ("Le mix est à ") + juce::String (r.integrated, 1) + juce::String::fromUTF8 (" LUFS avec ") + juce::String (r.plr, 1)
                 + juce::String::fromUTF8 (" dB de dynamique crête / sonie. Vu sa densité, il tient ") + juce::String (targetPlr, 1)
                 + juce::String::fromUTF8 (" dB de PLR sans saturation audible : ") + juce::String (targetI, 1)
                 + juce::String::fromUTF8 (" LUFS sous un plafond de -1 dBTP. Style ") + juce::String (lmix::styleName (style))
                 + (clip > 0 ? juce::String::fromUTF8 (", un peu d'écrêtage doux pour soulager le limiteur.") : juce::String (".")),
                 { Change::m ("lim_on", 1.0f), Change::m ("lim_gain", (float) juce::jlimit (-6.0, 20.0, gain - glue * 0.6)), Change::m ("lim_ceiling", (float) ceiling),
                   Change::m ("lim_tp", 1.0f), Change::m ("lim_style", (float) style), Change::s ("lim", "clip", clip),
                   Change::m ("lim_transient", punchy ? 30.0f : 10.0f), Change::s ("lim", "os", 3.0f) }, kModLimit);
        }

        //---------------------------------------------------------------- couleur
        if (r.slope < -5.0 || lowMid < -1.5f)
            add (Suggestion::colour, 0, "Couleur",
                 juce::String::fromUTF8 ("Mix plutôt doux et rond : une console Vintage et le transformateur Iron ajoutent de la densité sans durcir le haut."),
                 { Change::m ("con_on", 1.0f), Change::m ("con_model", 3.0f), Change::m ("con_drive", 2.0f), Change::m ("xfmr_type", 2.0f), Change::m ("xfmr_drive", 30.0f) }, kModConsole);
        else if (r.slope > -3.5 || pres > 1.0f)
            add (Suggestion::colour, 0, "Couleur",
                 juce::String::fromUTF8 ("Mix déjà clair : je garde une couleur propre (transformateur Nickel, console Crisp légère) pour ne pas ajouter de dureté."),
                 { Change::m ("con_on", 1.0f), Change::m ("con_model", 4.0f), Change::m ("con_drive", 1.0f), Change::m ("con_mix", 60.0f), Change::m ("xfmr_type", 1.0f), Change::m ("xfmr_drive", 15.0f) }, kModConsole);
        else
            add (Suggestion::colour, 0, "Couleur",
                 juce::String::fromUTF8 ("Équilibre sain : une touche de bande (30 ips, mélange 40 %) arrondit les crêtes et colle le haut du spectre."),
                 { Change::m ("sat_on", 1.0f), Change::m ("tape_speed", 1.0f), Change::m ("tape_drive", 3.0f), Change::m ("tape_mix", 40.0f) }, kModSat);

        std::stable_sort (out.begin(), out.end(), [] (const Suggestion& a, const Suggestion& b) { return a.severity > b.severity; });
        return out;
    }

    // contrôle du master : r = analyse de la sortie, get = valeur actuelle d'un paramètre de MasterMix
    inline std::vector<Suggestion> adviseMaster (const MixReport& r, std::function<float (const char*)> get, float targetLufs = -200.0f)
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
        if (r.plr < 6.5)
            add (Suggestion::loudness, 2, juce::String::fromUTF8 ("Master trop écrasé"),
                 juce::String::fromUTF8 ("PLR de ") + juce::String (r.plr, 1) + juce::String::fromUTF8 (" dB : le master perd ses attaques et fatigue. Je redescends le gain du limiteur de 2 dB."),
                 { Change::m ("lim_gain", limGain - 2.0f) }, kModLimit);
        if (r.tp > -0.8)
            add (Suggestion::health, 2, juce::String::fromUTF8 ("Crêtes true peak"),
                 juce::String::fromUTF8 ("La sortie atteint ") + db1 (r.tp) + juce::String::fromUTF8 (" dBTP : risque de saturation à la conversion et à l'encodage (MP3, AAC). Limitation true peak, plafond à -1 dBTP."),
                 { Change::m ("lim_tp", 1.0f), Change::m ("lim_ceiling", -1.0f) }, kModLimit);
        if (r.lowLossDb > 1.5f)
            add (Suggestion::dynamics, 1, juce::String::fromUTF8 ("Le grave s'est tassé"),
                 juce::String::fromUTF8 ("Le grave a perdu ") + db1 (r.lowLossDb) + juce::String::fromUTF8 (" par rapport au médium entre l'entrée et la sortie : le limiteur réagit au kick et à la basse. Je les canalise avant lui (multibande) et je resserre le grave en mono."),
                 { Change::m ("mb_on", 1.0f), Change::s ("multi", "xo1", 120.0f), Change::s ("multi", "b1_pr", 6.0f), Change::m ("st_mono", juce::jmax (get ("st_mono"), 120.0f)) }, kModMulti);
        if (r.sibilance > 9.0f)
            add (Suggestion::tone, 1, juce::String::fromUTF8 ("Aigus durcis au limiteur"),
                 juce::String::fromUTF8 ("Les sibilances ressortent de ") + db1 (r.sibilance) + juce::String::fromUTF8 (" après traitement. Bande dynamique à 7 kHz."),
                 { [] { Change c = Change::band (qmix::bell, 7000.0f, 0.0f, 2.5f); c.dyn = true; c.range = -4.0f; c.thresh = -32.0f; return c; }() }, kModEq);
        if (out.empty())
            add (Suggestion::loudness, 0, juce::String::fromUTF8 ("Master validé"),
                 juce::String::fromUTF8 ("Sonie ") + juce::String (r.integrated, 1) + juce::String::fromUTF8 (" LUFS, PLR ") + juce::String (r.plr, 1)
                 + juce::String::fromUTF8 (" dB, true peak ") + db1 (r.tp) + juce::String::fromUTF8 (", limiteur à ") + juce::String (r.limGrAvg, 1)
                 + juce::String::fromUTF8 (" dB en moyenne : fort, propre et équilibré. Rien à corriger."), {}, kModLimit);
        std::stable_sort (out.begin(), out.end(), [] (const Suggestion& a, const Suggestion& b) { return a.severity > b.severity; });
        return out;
    }
}
