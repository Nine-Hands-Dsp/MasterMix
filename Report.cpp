// Rapport de séance en PDF (même mise en page que la maquette validée) et sauvegarde du mastering
// cachée dans le PDF (pièce jointe XML), relue par « Charger un master (PDF)… ».
#include "PluginProcessor.h"
#include "PdfWriter.h"
#include "BinaryData.h"

using namespace juce;
using mm::pdf::Writer;

namespace
{
    constexpr float MMt = 2.8346457f;                       // 1 mm en points
    // fiche de master : palette bleue validée (mix en vert, référence en orange, manque en violet)
    const Colour ACC (0xff1f5fd1), INK (0xff111827), GREY (0xff6b7280), LINE (0xffd5d9e0), SOFT (0xfff3f6fb), ORANGE (0xffe8590c),
                 MIXC (0xff16a34a), GREEN (0xff16a34a), RED (0xffdc2626), BLUE (0xff2f8fff), LACK (0xff7c3aed);
    constexpr float Wp = Writer::W, Hp = Writer::H, M = 20 * MMt, BOTTOM = 28 * MMt;

    String f1 (double v) { return v > -150.0 ? String (v, 1) : String::fromUTF8 ("—"); }
    String sg (double v) { return (v >= 0.05 ? "+" : "") + String (v, 1); }
    String orDash (const String& t) { return t.isNotEmpty() ? t : String::fromUTF8 ("—"); }

    // capitales avec les accents français (toUpperCase dépend de la langue du système)
    String upperFr (const String& t)
    {
        String o;
        for (auto p = t.getCharPointer(); ! p.isEmpty();)
        {
            juce_wchar ch = p.getAndAdvance();
            if (ch >= 0xE0 && ch <= 0xFE && ch != 0xF7) ch -= 0x20;             // à..þ -> À..Þ
            else if (ch == 0x153) ch = 0x152;                                     // œ -> Œ
            else ch = CharacterFunctions::toUpperCase (ch);
            o += ch;
        }
        return o;
    }

    struct Ctx
    {
        Writer w;
        Path logo;
        String number, title;
        int section = 0;
    };

    // double cadre et pied de page (le nombre total de pages n'est connu qu'à la fin)
    void frame (Ctx& c, int n, int total)
    {
        auto& w = c.w;
        w.strokeColour (INK); w.lineWidth (1.2f); w.rect (10 * MMt, 10 * MMt, Wp - 20 * MMt, Hp - 20 * MMt, false, true);
        w.lineWidth (0.4f); w.rect (12 * MMt, 12 * MMt, Wp - 24 * MMt, Hp - 24 * MMt, false, true);
        w.fillColour (GREY);
        w.text (M, 16 * MMt, String::fromUTF8 ("MasterMix ") + JucePlugin_VersionString + String::fromUTF8 ("  ·  sauvegarde complète du mastering jointe à ce PDF"), 7, Writer::regular);
        w.text (Wp - M, 16 * MMt, "Page " + String (n) + " / " + String (total), 7, Writer::regular, 2);
    }

    float logoH (const Ctx& c, float width) { const auto b = c.logo.getBounds(); return b.isEmpty() ? 0 : width * b.getHeight() / b.getWidth(); }

    // en-tête des pages suivantes : logo, n° de fiche et titre alignés sur la même ligne
    float smallHeader (Ctx& c)
    {
        auto& w = c.w;
        const float lw = 34 * MMt, lh = logoH (c, lw), ly = Hp - 24 * MMt;
        w.fillColour (INK); w.fillPath (c.logo, { M, ly, lw, lh });
        w.fillColour (GREY); w.text (Wp - M, ly + lh / 2 - 2.85f, String::fromUTF8 ("FICHE DE MASTER  N° ") + c.number + String::fromUTF8 ("  ·  ") + c.title, 8, Writer::bold, 2);
        w.strokeColour (INK); w.lineWidth (0.6f); w.line (M, Hp - 27 * MMt, Wp - M, Hp - 27 * MMt);
        return Hp - 37 * MMt;
    }

    // titre de section numéroté ; top : en haut de page (pas d'espace au-dessus)
    float sec (Ctx& c, float y, const String& t, bool top = false)
    {
        auto& w = c.w;
        if (! top) y -= 6 * MMt;
        ++c.section;
        w.fillColour (ACC); w.rect (M, y - 1 * MMt, 1.6f * MMt, 6 * MMt, true, false);
        w.text (M + 4 * MMt, y + 2.6f * MMt, (c.section < 10 ? "0" : "") + String (c.section), 8, Writer::bold);
        w.fillColour (INK); w.text (M + 4 * MMt, y - 1.5f * MMt, t, 12, Writer::bold);
        return y - 12 * MMt;
    }
    bool atTop (float y) { return y > Hp - 40 * MMt; }
}

//==============================================================================
MemoryBlock MasterMixProcessor::buildReportPdf (const String& title)
{
    Ctx c;
    auto& w = c.w;
    if (auto d = Drawable::createFromImageData (BinaryData::NineHandsLogoBlack_svg, BinaryData::NineHandsLogoBlack_svgSize)) c.logo = d->getOutlineAsPath();
    c.title = title;
    c.number = info.number.isNotEmpty() ? info.number : "MM-" + Time::getCurrentTime().formatted ("%Y%m%d-%H%M");
    const auto& IN = analyzer.inputReport;
    const auto& OUT = outputReport;
    const bool haveRef = refAnalysed.load();
    const auto& REF = refReport;
    const String album = info.album.isNotEmpty() ? info.album : (albumName == String::fromUTF8 ("Album") ? String() : albumName);

    //------------------------------------------------------------------ page 1 : informations, synthèse, spectre, zones, signatures
    w.newPage();
    float y;
    {
        const float lw = 46 * MMt, lh = logoH (c, lw), ly = Hp - 28 * MMt;
        w.fillColour (INK); w.fillPath (c.logo, { M, ly, lw, lh });
        w.text (Wp - M, ly + lh / 2 - 3.2f, String::fromUTF8 ("FICHE DE MASTER  N° ") + c.number, 9, Writer::bold, 2);
        w.strokeColour (INK); w.lineWidth (0.8f); w.line (M, Hp - 33 * MMt, Wp - M, Hp - 33 * MMt);
        const std::pair<const char*, String> rows[8] = {
            { "Titre", title }, { "Artiste", info.artist }, { "Album", album }, { "Label", info.label },
            { "Date", Time::getCurrentTime().formatted ("%d/%m/%Y, %Hh%M") }, { "Mastering", info.engineer },
            { "Référence", haveRef ? referenceName() : String() }, { "Livraison", String (mm::Delivery::name (destination.load())) + "  ·  MasterMix " + JucePlugin_VersionString } };
        y = Hp - 42 * MMt;
        for (int i = 0; i < 8; ++i)
        {
            const float x = M + (float) (i % 2) * (Wp - 2 * M) / 2, yy = y - (float) (i / 2) * 7 * MMt;
            w.fillColour (GREY); w.text (x, yy, upperFr (String::fromUTF8 (rows[i].first)), 7.5f, Writer::regular);
            String v = orDash (rows[i].second);
            while (v.length() > 4 && Writer::textWidth (v, 9.5f, Writer::bold) > (Wp - 2 * M) / 2 - 24 * MMt) v = v.dropLastCharacters (2).trimEnd() + String::fromUTF8 ("…");
            w.fillColour (INK); w.text (x + 22 * MMt, yy, v, 9.5f, Writer::bold);
        }
        y -= 32 * MMt;
    }

    y = sec (c, y, String::fromUTF8 ("Synthèse"));
    {
        struct Card { const char* n; double a, b, r; const char* u; Colour col; };
        const Card cards[4] = { { "SONIE INTÉGRÉE", IN.integrated, OUT.integrated, REF.integrated, "LUFS", ACC }, { "TRUE PEAK", IN.tp, OUT.tp, REF.tp, "dBTP", RED },
                                { "PLR", IN.plr, OUT.plr, REF.plr, "dB", INK }, { "LRA", IN.lra, OUT.lra, REF.lra, "LU", INK } };
        const float cw = (Wp - 2 * M) / 4;
        for (int i = 0; i < 4; ++i)
        {
            const float x = M + (float) i * cw;
            w.strokeColour (LINE); w.lineWidth (0.6f); w.rect (x, y - 21 * MMt, cw, 22 * MMt, false, true);
            w.fillColour (GREY); w.text (x + 3 * MMt, y - 3.5f * MMt, String::fromUTF8 (cards[i].n), 6.5f, Writer::regular);
            const String big = OUT.valid ? f1 (cards[i].b) : String::fromUTF8 ("—");
            w.fillColour (cards[i].col); w.text (x + 3 * MMt, y - 12.5f * MMt, big, 18, Writer::bold);
            w.fillColour (GREY); w.text (x + 3 * MMt + Writer::textWidth (big, 18, Writer::bold) + 1.2f * MMt, y - 12.5f * MMt, cards[i].u, 7, Writer::regular);
            if (IN.valid) { w.fillColour (MIXC); w.text (x + 3 * MMt, y - 18.5f * MMt, "mix " + f1 (cards[i].a), 7, Writer::regular); }
            if (haveRef) { w.fillColour (ORANGE); w.text (x + cw - 3 * MMt, y - 18.5f * MMt, String::fromUTF8 ("réf. ") + f1 (cards[i].r), 7, Writer::regular, 2); }
        }
        y -= 25 * MMt;
        String l;
        if (OUT.valid) l << "Limiteur : " << String (OUT.limGrAvg, 1) << String::fromUTF8 (" dB de réduction moyenne, ") << String (OUT.limGrMax, 1) << " dB au maximum.";
        else l << String::fromUTF8 ("Lancez « Contrôler le master » pour mesurer la sortie.");
        if (codecTpLast.load() > -150.0f) l << String::fromUTF8 ("   True peak après codec (") << codecName (codecLast.load()) << ", simulation) : " << String (codecTpLast.load(), 1) << " dBTP.";
        w.fillColour (GREY); w.text (M, y, l, 7.5f, Writer::regular);
        y -= 9 * MMt;
    }

    // spectre moyen
    y = sec (c, y, "Spectre moyen");
    {
        const float gx = M, gw = Wp - 2 * M, gh = 36 * MMt, gy = y - 38 * MMt;
        w.fillColour (SOFT); w.rect (gx, gy, gw, gh, true, false);
        auto X = [&] (double f) { return gx + (float) (std::log10 (f / 20.0) / 3.0) * gw; };
        const float lo = -48, hi = 3;
        auto Y = [&] (double d) { return gy + (jlimit (lo, hi, (float) d) - lo) / (hi - lo) * gh; };
        w.strokeColour (LINE); w.lineWidth (0.4f);
        const std::pair<double, const char*> fr[] = { { 50, "50" }, { 100, "100" }, { 200, "200" }, { 500, "500" }, { 1000, "1k" }, { 2000, "2k" }, { 5000, "5k" }, { 10000, "10k" } };
        for (auto& [f, t] : fr) w.line (X (f), gy, X (f), gy + gh);
        for (int d = -42; d <= 0; d += 6) w.line (gx, Y (d), gx + gw, Y (d));
        w.fillColour (GREY);
        for (auto& [f, t] : fr) w.text (X (f), gy - 3 * MMt, t, 6, Writer::regular, 1);
        static const double zl[mm::MixReport::kZones + 1] = { 20, 45, 120, 500, 2000, 5000, 10000, 20000 };
        static const char* zn[mm::MixReport::kZones] = { "SUB", "GRAVE", "BAS MÉD.", "MÉDIUM", "PRÉSENCE", "SIBIL.", "AIR" };
        for (int z = 0; z < mm::MixReport::kZones; ++z) w.text ((X (zl[z]) + X (zl[z + 1])) * 0.5f, gy + gh - 3 * MMt, String::fromUTF8 (zn[z]), 5.4f, Writer::bold, 1);
        auto norm = [] (const mm::MixReport& r)
        {
            double a = 0; int n = 0;
            for (int b = 0; b < mm::MixReport::kBands; ++b) { const double f = mm::MixReport::bandHz (b); if (f >= 200 && f <= 8000) { a += r.ltas[(size_t) b]; ++n; } }
            return n ? a / n : 0.0;
        };
        const double base = norm (OUT.valid ? OUT : IN);
        auto curve = [&] (const mm::MixReport& r, Colour col, float lw, bool dashed)
        {
            if (! r.valid) return;
            const double off = base - norm (r);
            std::vector<Point<float>> pts;
            for (int b = 0; b < mm::MixReport::kBands; ++b)
            {
                const double f = mm::MixReport::bandHz (b);
                if (f > 20000) break;
                pts.push_back ({ X (f), Y (r.ltas[(size_t) b] + off) });
            }
            w.strokeColour (col); w.lineWidth (lw);
            if (dashed) w.dash (3, 2);
            w.polyline (pts);
            w.noDash();
        };
        curve (IN, MIXC, 1.5f, false);
        if (haveRef) curve (REF, ORANGE, 1.1f, true);
        curve (OUT, ACC, 1.7f, false);
        const float ly = y - 46 * MMt;
        struct Leg { String t; Colour col; bool dash; bool on; };
        const Leg legs[3] = { { String::fromUTF8 ("Mix (entrée)"), MIXC, false, IN.valid }, { "Master (sortie)", ACC, false, OUT.valid },
                              { String::fromUTF8 ("Référence : ") + referenceName(), ORANGE, true, haveRef } };
        float lx = M;
        for (auto& l : legs)
        {
            if (! l.on) continue;
            w.strokeColour (l.col); w.lineWidth (1.6f);
            if (l.dash) w.dash (3, 2);
            w.line (lx, ly + 1, lx + 7 * MMt, ly + 1); w.noDash();
            w.fillColour (INK); w.text (lx + 9 * MMt, ly - 1, l.t, 7.5f, Writer::regular);
            lx += 50 * MMt;
        }
        w.fillColour (GREY); w.text (M, ly - 5.5f * MMt, String::fromUTF8 ("Courbes calées sur le même niveau moyen entre 200 Hz et 8 kHz."), 6.8f, Writer::regular);
        y = ly - 14 * MMt;
    }

    // équilibre par zone
    y = sec (c, y, String::fromUTF8 ("Équilibre par zone"));
    {
        static const char* cols[7] = { "SUB", "GRAVE", "BAS MÉD.", "MÉDIUM", "PRÉSENCE", "SIBIL.", "AIR" };
        const float w0 = 26 * MMt, zw = (Wp - 2 * M - w0) / 7;
        w.fillColour (GREY);
        for (int z = 0; z < 7; ++z) w.text (M + w0 + z * zw + zw / 2, y, String::fromUTF8 (cols[z]), 7, Writer::bold, 1);
        y -= 2.5f * MMt;
        struct Row { const char* n; const mm::MixReport* r; Colour col; bool on; bool bold; };
        const Row rows[3] = { { "Mix", &IN, MIXC, IN.valid, false }, { "Master", &OUT, INK, OUT.valid, true }, { "Référence", &REF, ORANGE, haveRef, false } };
        for (auto& r : rows)
        {
            if (! r.on) continue;
            const auto f = r.bold ? Writer::bold : Writer::regular;
            w.fillColour (r.col); w.text (M, y - 4.5f * MMt, String::fromUTF8 (r.n), 8.5f, f);
            for (int z = 0; z < 7; ++z)
            {
                const float v = r.r->zoneDev[(size_t) z];
                w.fillColour (v > 2.5f ? RED : v < -3.0f ? LACK : r.col);
                w.text (M + w0 + z * zw + zw / 2, y - 4.5f * MMt, sg (v) + " dB", 8.5f, f, 1);
            }
            w.strokeColour (LINE); w.lineWidth (0.4f); w.line (M, y - 6.8f * MMt, Wp - M, y - 6.8f * MMt);
            y -= 6.8f * MMt;
        }
        w.fillColour (GREY);
        w.text (M, y - 4 * MMt, String::fromUTF8 ("Écart à la tendance du spectre du morceau lui-même (200 Hz - 8 kHz). Rouge : excès, violet : manque."), 6.8f, Writer::regular);
    }

    // signatures
    {
        const float sx = Wp - M - 60 * MMt;
        w.strokeColour (INK); w.lineWidth (0.6f); w.line (M, 34 * MMt, M + 60 * MMt, 34 * MMt); w.line (sx, 34 * MMt, Wp - M, 34 * MMt);
        w.fillColour (GREY);
        w.text (M, 30 * MMt, String::fromUTF8 ("Ingénieur de mastering"), 7, Writer::regular);
        w.text (sx, 30 * MMt, String::fromUTF8 ("Validé par (artiste / label)"), 7, Writer::regular);
        StringArray who; if (info.artist.isNotEmpty()) who.add (info.artist); if (info.label.isNotEmpty()) who.add (info.label);
        w.fillColour (INK);
        w.text (M, 25.5f * MMt, info.engineer, 8.5f, Writer::bold);
        w.text (sx, 25.5f * MMt, who.joinIntoString (String::fromUTF8 ("  ·  ")), 8.5f, Writer::bold);
    }

    //------------------------------------------------------------------ pages suivantes
    auto newPage = [&] { w.newPage(); return smallHeader (c); };
    w.newPage();
    y = smallHeader (c);
    y = sec (c, y, String::fromUTF8 ("Mesures détaillées"), true);
    {
        w.fillColour (MIXC); w.text (M + 95 * MMt, y, "MIX", 7, Writer::bold, 2);
        w.fillColour (GREY); w.text (M + 125 * MMt, y, "MASTER", 7, Writer::bold, 2);
        if (haveRef) { w.fillColour (ORANGE); w.text (Wp - M, y, String::fromUTF8 ("RÉFÉRENCE"), 7, Writer::bold, 2); }
        y -= 5 * MMt;
        struct Mz { const char* n; std::function<String (const mm::MixReport&)> fn; };
        const Mz ms[] = { { "Sonie intégrée", [] (const mm::MixReport& r) { return f1 (r.integrated) + " LUFS"; } },
                          { "True peak", [] (const mm::MixReport& r) { return f1 (r.tp) + " dBTP"; } },
                          { "PLR (crête / sonie)", [] (const mm::MixReport& r) { return f1 (r.plr) + " dB"; } },
                          { "LRA", [] (const mm::MixReport& r) { return f1 (r.lra) + " LU"; } },
                          { "Pente du spectre", [] (const mm::MixReport& r) { return String (r.slope, 1) + " dB/oct"; } },
                          { "Transitoires", [] (const mm::MixReport& r) { return String (r.transient, 1) + " dB"; } },
                          { "Corrélation globale", [] (const mm::MixReport& r) { return String (r.corr, 2); } },
                          { "Corrélation du grave", [] (const mm::MixReport& r) { return String (r.lowCorr, 2); } },
                          { "Side / total", [] (const mm::MixReport& r) { return String (r.sideDb, 1) + " dB"; } },
                          { "Perte à l'écoute en mono", [] (const mm::MixReport& r) { return String (r.monoLossDb, 1) + " dB"; } },
                          { "Balance (droite / gauche)", [] (const mm::MixReport& r) { return sg (r.balanceDb) + " dB"; } } };
        for (auto& m : ms)
        {
            w.fillColour (INK); w.text (M, y, String::fromUTF8 (m.n), 8.8f, Writer::regular);
            w.fillColour (MIXC); w.text (M + 95 * MMt, y, IN.valid ? m.fn (IN) : String::fromUTF8 ("—"), 8.8f, Writer::regular, 2);
            w.fillColour (INK); w.text (M + 125 * MMt, y, OUT.valid ? m.fn (OUT) : String::fromUTF8 ("—"), 8.8f, Writer::bold, 2);
            if (haveRef) { w.fillColour (ORANGE); w.text (Wp - M, y, m.fn (REF), 8.8f, Writer::regular, 2); }
            w.strokeColour (LINE); w.lineWidth (0.4f); w.line (M, y - 2 * MMt, Wp - M, y - 2 * MMt);
            y -= 6.2f * MMt;
        }
        y -= 5 * MMt;
    }

    auto suggestionsBlock = [&] (float yy, const String& head, const std::vector<mm::Suggestion>& items)
    {
        if (items.empty()) return yy;
        const float tw = Wp - 2 * M - 40 * MMt;
        auto hOf = [&] (const mm::Suggestion& s) { return 7 * MMt + (float) Writer::wrap (s.detail, 7.8f, Writer::regular, tw).size() * 3.6f * MMt; };
        if (yy - 10 * MMt - hOf (items[0]) < BOTTOM) yy = newPage();          // jamais un titre seul en bas de page
        yy = sec (c, yy, head, atTop (yy));
        for (auto& s : items)
        {
            const auto lines = Writer::wrap (s.detail, 7.8f, Writer::regular, tw);
            if (yy - hOf (s) < BOTTOM) yy = newPage();
            const bool action = ! s.changes.empty();
            if (action)
            {
                w.strokeColour (INK); w.lineWidth (0.8f); w.rect (M + 4 * MMt, yy - 0.6f * MMt, 3 * MMt, 3 * MMt, false, true);
                if (s.applied)
                {
                    w.lineWidth (1.2f);
                    w.line (M + 4.6f * MMt, yy + 0.9f * MMt, M + 5.4f * MMt, yy);
                    w.line (M + 5.4f * MMt, yy, M + 6.6f * MMt, yy + 2 * MMt);
                }
            }
            w.fillColour (s.severity == 2 ? RED : s.severity == 1 ? ORANGE : BLUE); w.circle (M + 10.5f * MMt, yy + 0.9f * MMt, 1 * MMt);
            w.fillColour (INK); w.text (M + 13 * MMt, yy, s.title, 9, Writer::bold);
            if (action)
            {
                w.fillColour (s.applied ? GREEN : RED);
                w.text (Wp - M, yy, s.applied ? String::fromUTF8 ("APPLIQUÉE") : String::fromUTF8 ("NON APPLIQUÉE"), 7, Writer::bold, 2);
            }
            w.fillColour (GREY);
            float ty = yy - 4.4f * MMt;
            for (auto& l : lines) { w.text (M + 13 * MMt, ty, l, 7.8f, Writer::regular); ty -= 3.6f * MMt; }
            w.strokeColour (LINE); w.lineWidth (0.4f); w.line (M + 4 * MMt, ty + 1 * MMt, Wp - M, ty + 1 * MMt);
            yy = ty - 3.5f * MMt;
        }
        return yy - 3 * MMt;
    };
    std::vector<mm::Suggestion> mixL, outL, refL, albL;
    for (auto& s : suggestions) if (s.origin != 3) (s.origin == 1 ? refL : s.origin == 2 ? albL : (suggestionsAreMaster ? outL : mixL)).push_back (s);
    if (suggestionsAreMaster) mixL = mixSuggestions;
    y = suggestionsBlock (y, "Analyse du mix", mixL);
    y = suggestionsBlock (y, String::fromUTF8 ("Contrôle du master"), outL);
    y = suggestionsBlock (y, String::fromUTF8 ("Comparaison à la référence"), refL);
    y = suggestionsBlock (y, "Album", albL);

    // contrôle qualité avant livraison (d'après le dernier contrôle du master)
    {
        const auto qc = qualityCheck();
        if (! qc.empty())
        {
            if (y - 18 * MMt - (float) qc.size() * 6.2f * MMt < BOTTOM) y = newPage();
            y = sec (c, y, String::fromUTF8 ("Contrôle qualité : livraison ") + mm::Delivery::name (destination.load()), atTop (y));
            for (auto& q : qc)
            {
                w.fillColour (q.state == 0 ? GREEN : q.state == 1 ? ORANGE : RED); w.circle (M + 1.5f * MMt, y + 0.9f * MMt, 1 * MMt);
                w.fillColour (INK); w.text (M + 5 * MMt, y, q.name, 8.8f, Writer::regular);
                w.text (M + 95 * MMt, y, q.value, 8.8f, Writer::bold, 2);
                w.fillColour (q.state == 0 ? GREEN : q.state == 1 ? ORANGE : RED);
                w.text (Wp - M, y, q.state == 0 ? String ("CONFORME") : q.state == 1 ? String::fromUTF8 ("À VÉRIFIER") : String::fromUTF8 ("À CORRIGER"), 7, Writer::bold, 2);
                w.strokeColour (LINE); w.lineWidth (0.4f); w.line (M, y - 2 * MMt, Wp - M, y - 2 * MMt);
                y -= 6.2f * MMt;
            }
            y -= 5 * MMt;
        }
    }

    // chaîne
    if (y < 120 * MMt) y = newPage();
    y = sec (c, y, String::fromUTF8 ("Chaîne"), atTop (y));
    {
        std::vector<std::pair<String, bool>> mods { { String::fromUTF8 ("Entrée"), true } };
        static const char* names[numModules] = { "Entrée", "Console", "EQ", "Compression", "Multibande", "Stéréo", "Bande", "Limiteur", "Sortie" };
        for (auto& o : order) mods.push_back ({ String::fromUTF8 (names[o.load()]), moduleOn (o.load()) });
        mods.push_back ({ "Limiteur", moduleOn (mLimit) });
        mods.push_back ({ "Sortie", true });
        const float gap = 2.5f * MMt, bw = (Wp - 2 * M - (float) (mods.size() - 1) * gap) / (float) mods.size();
        for (size_t i = 0; i < mods.size(); ++i)
        {
            const float x = M + (float) i * (bw + gap);
            const bool on = mods[i].second;
            w.strokeColour (on ? INK : LINE); w.lineWidth (0.8f); w.fillColour (on ? INK : Colours::white);
            w.rect (x, y - 7 * MMt, bw, 8 * MMt, true, true);
            w.fillColour (on ? Colours::white : GREY); w.text (x + bw / 2, y - 4 * MMt, mods[i].first, 6.3f, Writer::bold, 1);
        }
        w.fillColour (GREY);
        w.text (M, y - 12 * MMt, String::fromUTF8 ("En blanc : module coupé.  Latence totale : ") + String (1000.0 * getLatencySamples() / jmax (1.0, sr), 1)
                                 + String::fromUTF8 (" ms, compensée par le DAW."), 7, Writer::regular);
        y -= 22 * MMt;
    }

    // bandes de l'EQ
    {
        static const char* tn[] = { "Cloche", "Plateau grave", "Plateau aigu", "Coupe-bas", "Coupe-haut", "Encoche", "Passe-bande", "Tilt" };
        static const char* pn[] = { "Stéréo", "Gauche", "Droite", "Mid", "Side" };
        std::vector<QmixProcessor::BandValues> bands;
        for (int b = 0; b < qmix::kNumBands; ++b) { const auto v = eq.bandValues (b); if (v.used) bands.push_back (v); }
        if (y - 18 * MMt - (float) jmax ((size_t) 1, bands.size()) * 6 * MMt < BOTTOM) y = newPage();
        y = sec (c, y, String::fromUTF8 ("Bandes de l'EQ"), atTop (y));
        const std::tuple<const char*, float, int> head[] = { { "BANDE", M, 0 }, { "FRÉQUENCE", M + 70 * MMt, 2 }, { "GAIN", M + 92 * MMt, 2 }, { "Q", M + 106 * MMt, 2 },
                                                             { "PLACEMENT", M + 112 * MMt, 0 }, { "DYNAMIQUE", M + 134 * MMt, 0 } };
        w.fillColour (GREY);
        for (auto& [t, x, a] : head) w.text (x, y, String::fromUTF8 (t), 7, Writer::bold, a);
        y -= 5 * MMt;
        if (bands.empty()) { w.fillColour (GREY); w.text (M, y, String::fromUTF8 ("Aucune bande."), 8.5f, Writer::regular); y -= 6 * MMt; }
        int n = 0;
        for (auto& v : bands)
        {
            w.fillColour (v.on ? INK : GREY);
            w.text (M, y, String (++n) + "  " + String::fromUTF8 (tn[jlimit (0, 7, v.type)]) + (v.on ? "" : String::fromUTF8 (" (coupée)")), 8.5f, Writer::bold);
            w.text (M + 70 * MMt, y, mm::hz (v.freq), 8.5f, Writer::regular, 2);
            w.text (M + 92 * MMt, y, qmix::hasGain (v.type) ? sg (v.gain) + " dB" : String::fromUTF8 ("—"), 8.5f, Writer::regular, 2);
            w.text (M + 106 * MMt, y, String (v.q, 2), 8.5f, Writer::regular, 2);
            w.text (M + 112 * MMt, y, String::fromUTF8 (pn[jlimit (0, 4, v.place)]), 8.5f, Writer::regular);
            w.text (M + 134 * MMt, y, qmix::dynActive (v.dyn, v.type, v.range) ? (v.threshAuto ? String ("seuil auto, ") : "seuil " + String (v.thresh, 0) + " dB, ") + sg (v.range) + " dB" : String::fromUTF8 ("—"), 8.5f, Writer::regular);
            w.strokeColour (LINE); w.lineWidth (0.4f); w.line (M, y - 2 * MMt, Wp - M, y - 2 * MMt);
            y -= 6 * MMt;
        }
    }

    // moteurs
    {
        static const char* q[] = { "basse", "moyenne", "haute" };
        static const char* em[] = { "latence nulle", "phase linéaire", "analogique" };
        StringArray l;
        l.add (String::fromUTF8 ("EQ : QMix, ") + String::fromUTF8 (em[jlimit (0, 2, (int) eq.phaseMode.load())]) + String::fromUTF8 (" (qualité ") + q[jlimit (0, 2, eq.lpQuality.load())] + ")");
        l.add (String::fromUTF8 ("Compression : CompMix (opto), Vari-Mu, VCA et transformateur MasterMix, suréchantillonnés 4x"));
        l.add (String::fromUTF8 ("Multibande : CompMix 4 bandes, coupures à phase ") + (subValue (multi, "phase") > 0.5f ? String::fromUTF8 ("linéaire") : String::fromUTF8 ("minimale")));
        l.add (String::fromUTF8 ("Limiteur : LMix, style ") + String (lmix::styleName ((int) pv ("lim_style"))) + String::fromUTF8 (", suréchantillonnage ")
               + String (LmixProcessor::osFactor ((int) subValue (lim, "os"))) + "x, plafond " + String (pv ("lim_ceiling"), 1) + (pv ("lim_tp") > 0.5f ? " dBTP, true peak" : " dBFS"));
        l.add (String::fromUTF8 ("Mesures : EBU R128 / ITU-R BS.1770-4"));
        if (y - 18 * MMt - (float) l.size() * 5 * MMt < BOTTOM) y = newPage();
        y = sec (c, y, "Moteurs", atTop (y));
        for (auto& t : l) { w.fillColour (INK); w.text (M, y, String::fromUTF8 ("·  ") + t, 8.4f, Writer::regular); y -= 5 * MMt; }
        y -= 2 * MMt;
    }

    // journal de la séance (d'un seul tenant quand il tient sur une page)
    {
        const int n = jmax (1, appliedLog.size());
        if (y - 18 * MMt - (float) n * 4.6f * MMt < 30 * MMt) y = newPage();
        y = sec (c, y, String::fromUTF8 ("Journal de la séance"), atTop (y));
        if (appliedLog.isEmpty()) { w.fillColour (GREY); w.text (M, y, String::fromUTF8 ("Aucune suggestion appliquée pendant cette séance."), 8.2f, Writer::regular); y -= 4.6f * MMt; }
        for (auto& l : appliedLog)
        {
            if (y < 30 * MMt) y = newPage();
            const String t = l.upToFirstOccurrenceOf ("  ", false, false), txt = l.fromFirstOccurrenceOf ("  ", false, false);
            const bool undo = txt.startsWith (String::fromUTF8 ("annulé"));
            w.fillColour (GREY); w.text (M, y, t, 8, Writer::bold);
            w.fillColour (undo ? RED : INK);
            w.text (M + 14 * MMt, y, undo ? String::fromUTF8 ("Annulé : ") + txt.fromFirstOccurrenceOf (": ", false, false)
                                           : (txt.startsWith ("Charg") ? txt : String::fromUTF8 ("Appliqué : ") + txt), 8.2f, Writer::regular);
            y -= 4.6f * MMt;
        }
    }

    // réglages retenus (à la suite si la place le permet)
    {
        struct G { const char* n; std::vector<const char*> pre; };
        const G groups[] = { { "Entrée", { "in_" } }, { "Console", { "con_" } }, { "EQ et tonalité", { "eq_", "tone_" } }, { "Compression", { "comp_", "vmu_", "vca_", "xfmr_" } },
                             { "Multibande", { "mb_" } }, { "Stéréo", { "st_" } }, { "Bande", { "sat_", "tape_" } }, { "Limiteur", { "lim_" } } };
        if (y < 172 * MMt) y = newPage();
        y = sec (c, y, String::fromUTF8 ("Réglages retenus"), atTop (y));
        const float colw = (Wp - 2 * M - 8 * MMt) / 2;
        float ys[2] = { y, y };
        for (auto& g : groups)
        {
            const int col = ys[0] >= ys[1] ? 0 : 1;
            const float x = M + (float) col * (colw + 8 * MMt);
            float yy = ys[col];
            w.fillColour (ACC); w.text (x, yy, String::fromUTF8 (g.n), 8.6f, Writer::bold); yy -= 4.4f * MMt;
            for (auto* qq : getParameters())
                if (auto* rp = dynamic_cast<RangedAudioParameter*> (qq))
                {
                    bool match = false;
                    for (auto* p : g.pre) match = match || rp->paramID.startsWith (p);
                    if (! match) continue;
                    if (yy < BOTTOM)                                  // très longue liste : suite sur une nouvelle page
                    {
                        const float top = newPage();
                        ys[0] = ys[1] = top; yy = top;
                    }
                    String v = (rp->getCurrentValueAsText() + " " + rp->getLabel()).trim();
                    if (v == "On") v = "oui"; else if (v == "Off") v = "non";
                    w.fillColour (GREY); w.text (x + 2 * MMt, yy, paramLabelFr (rp->paramID, rp->getName (64)), 8, Writer::regular);
                    w.fillColour (INK); w.text (x + colw, yy, v, 8, Writer::bold, 2);
                    w.strokeColour (LINE); w.lineWidth (0.3f); w.line (x + 2 * MMt, yy - 1.4f * MMt, x + colw, yy - 1.4f * MMt);
                    yy -= 4.25f * MMt;
                }
            ys[col] = yy - 3 * MMt;
        }
    }

    // cadres et pieds de page, puis la sauvegarde en pièce jointe
    const auto save = makeSaveXml().toStdString();
    w.addFooters ([&] (int n, int total) { frame (c, n, total); });
    return w.finish (String::fromUTF8 ("MasterMix - fiche de master - ") + title, info.engineer.isNotEmpty() ? info.engineer : String ("NINE HANDS | DSP"), title,
                     "MasterMix - reglages.mmxsave", save);
}

//==============================================================================
//  Sauvegarde du mastering (pièce jointe XML du PDF)
//==============================================================================
String MasterMixProcessor::makeSaveXml()
{
    ValueTree t ("MASTERMIXSAVE");
    t.setProperty ("version", JucePlugin_VersionString, nullptr);
    t.setProperty ("abSlot", abSlot.load(), nullptr);
    t.setProperty ("album", albumName, nullptr);
    t.setProperty ("reference", refPath, nullptr);
    ValueTree cur ("CURRENT"); cur.appendChild (saveFullTree(), nullptr); t.appendChild (cur, nullptr);
    const int other = 1 - abSlot.load();
    if (abState[other].isValid()) { ValueTree o ("OTHER"); o.appendChild (abState[other].createCopy(), nullptr); t.appendChild (o, nullptr); }
    return t.toXmlString();
}

ValueTree MasterMixProcessor::readSaveFromPdf (const File& f, String& error)
{
    MemoryBlock mb;
    if (! f.loadFileAsData (mb)) { error = String::fromUTF8 ("Fichier illisible"); return {}; }
    // le PDF est binaire (pages compressées) : recherche brute de la pièce jointe XML, écrite en clair
    const std::string raw ((const char*) mb.getData(), mb.getSize());
    const auto a = raw.find ("<MASTERMIXSAVE"), b = raw.find ("</MASTERMIXSAVE>");
    if (a == std::string::npos || b == std::string::npos || b < a) { error = String::fromUTF8 ("Ce PDF ne contient pas de sauvegarde MasterMix"); return {}; }
    auto xml = parseXML (String::fromUTF8 (raw.data() + a, (int) (b + 16 - a)));
    if (xml == nullptr) { error = String::fromUTF8 ("Sauvegarde endommagée"); return {}; }
    auto t = ValueTree::fromXml (*xml);
    if (! t.hasType ("MASTERMIXSAVE") || ! t.getChildWithName ("CURRENT").getChildWithName ("MASTERMIXSTATE").isValid())
    { error = String::fromUTF8 ("Sauvegarde endommagée"); return {}; }
    return t;
}

const char* MasterMixProcessor::loadGroupName (int bit)
{
    static const char* n[kNumLoadGroups] = { "Entrée", "Console", "EQ et tonalité", "Compression", "Multibande", "Stéréo", "Bande", "Limiteur",
                                             "Ordre de la chaîne", "Réglages A et B", "Référence", "Album" };
    return n[jlimit (0, kNumLoadGroups - 1, bit)];
}

void MasterMixProcessor::applySave (const ValueTree& save, int mask, const String& fileName)
{
    pushHistory (String::fromUTF8 ("Avant chargement de « ") + fileName + String::fromUTF8 (" »"));
    const auto st = save.getChildWithName ("CURRENT").getChildWithName ("MASTERMIXSTATE");
    const bool all = (mask & ((1 << 9) - 1)) == ((1 << 9) - 1);
    if (all) loadFullTree (st, true);
    else
    {
        // modules choisis : paramètres de MasterMix (par préfixe) et état du moteur correspondant
        static const std::vector<std::vector<const char*>> pre = { { "in_" }, { "con_" }, { "eq_", "tone_" }, { "comp_", "vmu_", "vca_", "xfmr_" }, { "mb_" }, { "st_" }, { "sat_", "tape_" }, { "lim_" } };
        AudioProcessor* engines[8] = { nullptr, &console, &eq, &comp, &multi, nullptr, nullptr, &lim };
        const char* keys[8] = { nullptr, "console", "eq", "comp", "multi", nullptr, nullptr, "lim" };
        const auto params = st.getChildWithName (apvts.state.getType());
        for (int g = 0; g < 8; ++g)
        {
            if ((mask & (1 << g)) == 0) continue;
            if (engines[g] != nullptr)
            {
                MemoryBlock mb;
                if (mb.fromBase64Encoding (st.getProperty (keys[g]).toString())) engines[g]->setStateInformation (mb.getData(), (int) mb.getSize());
            }
            if (g == 2) { eq.phaseMode = (int) st.getProperty ("eqMode", (int) qmix::linearPhase); eq.lpQuality = (int) st.getProperty ("eqQuality", 1); eq.analogFlavour = (int) st.getProperty ("eqFlavour", 0); }
            if (g == 4) setSubParam (multi, "multi", 1.0f);
            for (int i = 0; i < params.getNumChildren(); ++i)
            {
                const auto p = params.getChild (i);
                const String id = p.getProperty ("id").toString();
                bool match = false;
                for (auto* x : pre[(size_t) g]) match = match || id.startsWith (x);
                if (match) setParam (id, (float) (double) p.getProperty ("value"));
            }
        }
        if (mask & (1 << 8)) setOrderFromString (st.getProperty ("order").toString());
        forceMasterToSubs();
        presetDirty = true;
    }
    if (mask & (1 << 9))
    {
        const auto o = save.getChildWithName ("OTHER").getChildWithName ("MASTERMIXSTATE");
        if (o.isValid()) abState[1 - abSlot.load()] = o.createCopy();
    }
    if ((mask & (1 << 11)) && save.getProperty ("album").toString().isNotEmpty()) albumName = save.getProperty ("album").toString();
    if (mask & (1 << 10))
    {
        const File rf (save.getProperty ("reference").toString());
        String err;
        if (rf.existsAsFile()) loadReference (rf, err);
    }
    appliedLog.add (Time::getCurrentTime().toString (false, true, false, true) + String::fromUTF8 ("  Chargé depuis « ") + fileName + String::fromUTF8 (" »"));
}

float MasterMixProcessor::subValue (AudioProcessor& p, const String& id)
{
    for (auto* q : p.getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (q))
            if (rp->paramID == id) return rp->convertFrom0to1 (rp->getValue());
    return 0.0f;
}

String MasterMixProcessor::paramLabelFr (const String& id, const String& fallback)
{
    static const std::pair<const char*, const char*> fr[] = {
        { "in_gain", "Gain" }, { "in_invL", "Polarité gauche" }, { "in_invR", "Polarité droite" }, { "in_bal", "Balance" },
        { "con_on", "Marche" }, { "con_model", "Modèle" }, { "con_drive", "Drive" }, { "con_out", "Sortie" }, { "con_mix", "Mix" },
        { "eq_on", "Marche" }, { "tone_tilt", "Tonalité (Baxandall)" }, { "tone_air", "Air" },
        { "comp_on", "Marche" }, { "comp_type", "Étage 1" }, { "comp_peak", "Opto : réduction" }, { "comp_gain", "Opto : gain" },
        { "vmu_thresh", "Vari-Mu : seuil" }, { "vmu_attack", "Vari-Mu : attaque" }, { "vmu_release", "Vari-Mu : retour" }, { "vmu_limit", "Vari-Mu : limite" }, { "vmu_makeup", "Vari-Mu : gain" },
        { "vca_on", "VCA : marche" }, { "vca_thresh", "VCA : seuil" }, { "vca_ratio", "VCA : ratio" }, { "vca_attack", "VCA : attaque" }, { "vca_release", "VCA : retour" },
        { "vca_makeup", "VCA : gain" }, { "vca_mix", "VCA : mix" }, { "vca_sc", "Filtre du sidechain" }, { "xfmr_type", "Transformateur" }, { "xfmr_drive", "Transformateur : drive" },
        { "mb_on", "Marche" }, { "st_on", "Marche" }, { "st_width", "Largeur" }, { "st_mono", "Basses mono" }, { "st_slope", "Pente du mono" },
        { "sat_on", "Marche" }, { "tape_speed", "Vitesse" }, { "tape_drive", "Drive" }, { "tape_mix", "Mix" },
        { "lim_on", "Marche" }, { "lim_gain", "Gain" }, { "lim_ceiling", "Plafond" }, { "lim_style", "Style" }, { "lim_transient", "Transitoires" }, { "lim_tp", "True peak" }, { "lim_dither", "Dither" } };
    for (auto& [k, v] : fr) if (id == k) return String::fromUTF8 (v);
    return fallback;
}
