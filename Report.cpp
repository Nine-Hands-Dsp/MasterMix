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
    const Colour ACC (0xffa78bfa), DARK (0xff0d1015), INK (0xff1b2028), GREY (0xff6b7280), LINE (0xffdfe3ea), SOFT (0xfff4f5f8),
                 ORANGE (0xfff59e0b), GREEN (0xff16a34a), RED (0xffdc2626), BLUE (0xff2f8fff), MIDG (0xff9aa3b0), HEADT (0xffc9cfd8);
    constexpr float Wp = Writer::W, Hp = Writer::H, M = 16 * MMt, FOOT = 22 * MMt;

    String f1 (double v, const char* u = "") { return v > -150.0 ? String (v, 1) + (String (u).isNotEmpty() ? String (" ") + u : String()) : String::fromUTF8 ("—"); }
    String sg (double v) { return (v >= 0.05 ? "+" : "") + String (v, 1); }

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
        String title, footerText;
        int page = 0;
        std::vector<int> pageNums;
    };

    void footer (Ctx& c, int n, int total)
    {
        auto& w = c.w;
        w.strokeColour (LINE); w.lineWidth (0.6f); w.line (M, 14 * MMt, Wp - M, 14 * MMt);
        w.fillColour (GREY);
        w.text (M, 9.5f * MMt, c.footerText, 7.5f, Writer::regular);
        w.text (Wp - M, 9.5f * MMt, "Page " + String (n) + " / " + String (total), 7.5f, Writer::regular, 2);
    }

    float smallHeader (Ctx& c, const String& t)
    {
        auto& w = c.w;
        w.fillColour (DARK); w.rect (0, Hp - 14 * MMt, Wp, 14 * MMt, true, false);
        w.fillColour (ACC); w.rect (0, Hp - 15.2f * MMt, Wp, 1.2f * MMt, true, false);
        w.fillColour (Colours::white);
        w.fillPath (c.logo, { M, Hp - 9.6f * MMt, 38 * MMt, 3.6f * MMt });
        w.text (Wp - M, Hp - 8.6f * MMt, t, 10, Writer::bold, 2);
        return Hp - 24 * MMt;
    }

    float h2 (Ctx& c, float y, const String& t)
    {
        auto& w = c.w;
        w.fillColour (ACC); w.text (M, y, upperFr (t), 11, Writer::bold);
        w.strokeColour (ACC); w.lineWidth (0.8f); w.line (M, y - 2.2f * MMt, Wp - M, y - 2.2f * MMt);
        return y - 8 * MMt;
    }

    // tableau simple ; retourne y sous le tableau
    float table (Ctx& c, float y, const StringArray& head, const std::vector<StringArray>& rows, const std::vector<float>& widths,
                 const std::vector<int>& align, int orangeCol = -1)
    {
        auto& w = c.w;
        float tw = 0; for (auto x : widths) tw += x;
        w.fillColour (SOFT); w.rect (M, y - 6 * MMt, tw, 6 * MMt, true, false);
        float x = M;
        w.fillColour (GREY);
        for (int i = 0; i < head.size(); ++i)
        {
            w.text (align[(size_t) i] == 2 ? x + widths[(size_t) i] - 2 * MMt : x + 2 * MMt, y - 4 * MMt, head[i], 7.5f, Writer::bold, align[(size_t) i]);
            x += widths[(size_t) i];
        }
        y -= 6 * MMt;
        for (auto& r : rows)
        {
            x = M;
            for (int i = 0; i < r.size() && i < (int) widths.size(); ++i)
            {
                w.fillColour (i == orangeCol ? ORANGE : INK);
                w.text (align[(size_t) i] == 2 ? x + widths[(size_t) i] - 2 * MMt : x + 2 * MMt, y - 4.3f * MMt, r[i], 8.2f, i == 0 ? Writer::bold : Writer::regular, align[(size_t) i]);
                x += widths[(size_t) i];
            }
            w.strokeColour (LINE); w.lineWidth (0.4f); w.line (M, y - 6 * MMt, M + tw, y - 6 * MMt);
            y -= 6 * MMt;
        }
        return y - 6 * MMt;
    }
}

//==============================================================================
MemoryBlock MasterMixProcessor::buildReportPdf (const String& title)
{
    Ctx c;
    auto& w = c.w;
    if (auto d = Drawable::createFromImageData (BinaryData::NineHandsLogoWhite_svg, BinaryData::NineHandsLogoWhite_svgSize)) c.logo = d->getOutlineAsPath();
    c.title = title;
    c.footerText = String::fromUTF8 ("MasterMix ") + JucePlugin_VersionString + String::fromUTF8 ("  ·  Rapport de séance  ·  ") + title;
    const auto& IN = analyzer.inputReport;
    const auto& OUT = outputReport;
    const bool haveRef = refAnalysed.load();
    const auto& REF = refReport;
    auto val = [] (const mm::MixReport& r, bool ok, std::function<String (const mm::MixReport&)> fn) { return ok && r.valid ? fn (r) : String::fromUTF8 ("—"); };

    //------------------------------------------------------------------ page 1 : synthèse, spectre, zones
    w.newPage();
    w.fillColour (DARK); w.rect (0, Hp - 42 * MMt, Wp, 42 * MMt, true, false);
    w.fillColour (ACC); w.rect (0, Hp - 43.5f * MMt, Wp, 1.5f * MMt, true, false);
    w.fillColour (Colours::white); w.fillPath (c.logo, { M, Hp - 15 * MMt, 52 * MMt, 5 * MMt });
    w.text (M, Hp - 29 * MMt, String::fromUTF8 ("Rapport de séance"), 22, Writer::bold);
    w.fillColour (HEADT);
    String sub = title + String::fromUTF8 ("   ·   ") + Time::getCurrentTime().formatted ("%d/%m/%Y, %Hh%M");
    if (albumName.isNotEmpty()) sub << String::fromUTF8 ("   ·   album « ") << albumName << String::fromUTF8 (" »");
    w.text (M, Hp - 36 * MMt, sub, 10, Writer::regular);
    w.fillColour (Colours::white); w.text (Wp - M, Hp - 14 * MMt, "MasterMix", 13, Writer::bold, 2);
    w.fillColour (MIDG);
    w.text (Wp - M, Hp - 19 * MMt, String::fromUTF8 ("Suite de mastering  ·  version ") + JucePlugin_VersionString, 8.5f, Writer::regular, 2);
    w.text (Wp - M, Hp - 23.5f * MMt, "Preset : " + presetName + (presetDirty.load() ? " *" : "") + (haveRef ? String::fromUTF8 ("   ·   Référence : ") + referenceName() : String()), 8.5f, Writer::regular, 2);

    float y = Hp - 54 * MMt;
    y = h2 (c, y, String::fromUTF8 ("Synthèse"));
    struct Card { const char* n; double a, b, r; const char* u; };
    const Card cards[4] = { { "SONIE INTÉGRÉE", IN.integrated, OUT.integrated, REF.integrated, "LUFS" }, { "TRUE PEAK", IN.tp, OUT.tp, REF.tp, "dBTP" },
                            { "PLR", IN.plr, OUT.plr, REF.plr, "dB" }, { "LRA", IN.lra, OUT.lra, REF.lra, "LU" } };
    const float cw = (Wp - 2 * M - 12 * MMt) / 4, ch = 27 * MMt;
    for (int i = 0; i < 4; ++i)
    {
        const float x = M + i * (cw + 4 * MMt);
        w.fillColour (SOFT); w.strokeColour (LINE); w.lineWidth (0.6f); w.roundRect (x, y - ch, cw, ch, 2.5f * MMt, true, true);
        w.fillColour (GREY); w.text (x + 4 * MMt, y - 6 * MMt, String::fromUTF8 (cards[i].n), 7, Writer::bold);
        w.text (x + 4 * MMt, y - 12.5f * MMt, "mix  " + (IN.valid ? String (cards[i].a, 1) : String::fromUTF8 ("—")), 9, Writer::regular);
        const String big = OUT.valid ? String (cards[i].b, 1) : String::fromUTF8 ("—");
        w.fillColour (INK); w.text (x + 4 * MMt, y - 20.5f * MMt, big, 17, Writer::bold);
        w.fillColour (GREY); w.text (x + 4 * MMt + Writer::textWidth (big, 17, Writer::bold) + 1.5f * MMt, y - 20.5f * MMt, cards[i].u, 7.5f, Writer::regular);
        if (haveRef) { w.fillColour (ORANGE); w.text (x + 4 * MMt, y - 25 * MMt, String::fromUTF8 ("référence  ") + String (cards[i].r, 1), 7.5f, Writer::regular); }
    }
    y -= ch + 4 * MMt;
    {
        String l;
        if (OUT.valid) l << "Limiteur : " << String (OUT.limGrAvg, 1) << String::fromUTF8 (" dB de réduction moyenne, ") << String (OUT.limGrMax, 1) << " dB au maximum.";
        else l << String::fromUTF8 ("Lancez « Contrôler le master » pour mesurer la sortie.");
        if (codecTpLast.load() > -150.0f) l << String::fromUTF8 ("   True peak après codec (") << codecName (codecLast.load()) << ", simulation) : " << String (codecTpLast.load(), 1) << " dBTP.";
        w.fillColour (GREY); w.text (M, y, l, 8.2f, Writer::regular);
    }
    y -= 10 * MMt;

    // spectre moyen
    y = h2 (c, y, "Spectre moyen");
    const float gx = M + 9 * MMt, gw = Wp - 2 * M - 9 * MMt, gh = 62 * MMt, gy = y - gh;
    w.fillColour (SOFT); w.rect (gx, gy, gw, gh, true, false);
    auto X = [&] (double f) { return gx + (float) (std::log10 (f / 20.0) / 3.0) * gw; };
    const float lo = -48, hi = 3;
    auto Y = [&] (double d) { return gy + (jlimit (lo, hi, (float) d) - lo) / (hi - lo) * gh; };
    w.lineWidth (0.5f);
    const std::pair<double, const char*> fr[] = { { 50, "50 Hz" }, { 100, "100" }, { 200, "200" }, { 500, "500" }, { 1000, "1k" }, { 2000, "2k" }, { 5000, "5k" }, { 10000, "10k" } };
    for (auto& [f, t] : fr) { w.strokeColour (LINE); w.line (X (f), gy, X (f), gy + gh); w.fillColour (GREY); w.text (X (f), gy - 3.5f * MMt, t, 6.5f, Writer::regular, 1); }
    for (int d = -42; d <= 0; d += 6) { w.strokeColour (LINE); w.line (gx, Y (d), gx + gw, Y (d)); w.fillColour (GREY); w.text (gx - 1.5f * MMt, Y (d) - 2, String (d), 6.5f, Writer::regular, 2); }
    static const double zl[mm::MixReport::kZones + 1] = { 20, 45, 120, 500, 2000, 5000, 10000, 20000 };
    static const char* zn[mm::MixReport::kZones] = { "SUB", "GRAVE", "BAS MÉD.", "MÉDIUM", "PRÉSENCE", "SIBIL.", "AIR" };
    w.fillColour (GREY);
    for (int z = 0; z < mm::MixReport::kZones; ++z) w.text ((X (zl[z]) + X (zl[z + 1])) * 0.5f, gy + gh - 3.5f * MMt, String::fromUTF8 (zn[z]), 5.6f, Writer::bold, 1);
    auto norm = [] (const mm::MixReport& r)
    {
        double a = 0; int n = 0;
        for (int b = 0; b < mm::MixReport::kBands; ++b) { const double f = mm::MixReport::bandHz (b); if (f >= 200 && f <= 8000) { a += r.ltas[(size_t) b]; ++n; } }
        return n ? a / n : 0.0;
    };
    const auto& baseR = OUT.valid ? OUT : IN;
    const double base = norm (baseR);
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
    curve (IN, MIDG, 1.0f, false);
    if (haveRef) curve (REF, ORANGE, 1.1f, true);
    curve (OUT, ACC, 1.6f, false);
    const float ly = gy - 9 * MMt;
    struct Leg { String t; Colour col; bool dash; bool on; };
    const Leg legs[3] = { { String::fromUTF8 ("Mix (entrée)"), MIDG, false, IN.valid }, { "Master (sortie)", ACC, false, OUT.valid }, { String::fromUTF8 ("Référence : ") + referenceName(), ORANGE, true, haveRef } };
    float lx = gx;
    for (auto& l : legs)
    {
        if (! l.on) continue;
        w.strokeColour (l.col); w.lineWidth (1.6f);
        if (l.dash) w.dash (3, 2);
        w.line (lx, ly + 1, lx + 7 * MMt, ly + 1); w.noDash();
        w.fillColour (INK); w.text (lx + 9 * MMt, ly - 1, l.t, 7.5f, Writer::regular);
        lx += 52 * MMt;
    }
    w.fillColour (GREY); w.text (gx, ly - 5.5f * MMt, String::fromUTF8 ("Courbes calées sur le même niveau moyen entre 200 Hz et 8 kHz."), 7, Writer::regular);
    y = ly - 13 * MMt;

    // équilibre par zone
    y = h2 (c, y, String::fromUTF8 ("Équilibre par zone"));
    {
        const char* cols[8] = { "", "Sub", "Grave", "Bas méd.", "Médium", "Présence", "Sibil.", "Air" };
        const float w0 = 28 * MMt, wz = (Wp - 2 * M - w0) / 7;
        w.fillColour (SOFT); w.rect (M, y - 6 * MMt, Wp - 2 * M, 6 * MMt, true, false);
        w.fillColour (GREY);
        for (int i = 1; i < 8; ++i) w.text (M + w0 + (i - 1) * wz + wz / 2, y - 4 * MMt, String::fromUTF8 (cols[i]), 7.5f, Writer::bold, 1);
        y -= 6 * MMt;
        struct Row { const char* n; const mm::MixReport* r; Colour col; bool on; };
        const Row rows[3] = { { "Mix", &IN, GREY, IN.valid }, { "Master", &OUT, INK, OUT.valid }, { "Référence", &REF, ORANGE, haveRef } };
        for (auto& r : rows)
        {
            if (! r.on) continue;
            w.fillColour (r.col); w.text (M + 2 * MMt, y - 4.6f * MMt, String::fromUTF8 (r.n), 8.5f, Writer::bold);
            for (int z = 0; z < 7; ++z)
            {
                const float v = r.r->zoneDev[(size_t) z];
                w.fillColour (v > 2.5f ? RED : v < -3.0f ? BLUE : INK);
                w.text (M + w0 + z * wz + wz / 2, y - 4.6f * MMt, sg (v) + " dB", 8.5f, Writer::regular, 1);
            }
            w.strokeColour (LINE); w.lineWidth (0.5f); w.line (M, y - 7 * MMt, Wp - M, y - 7 * MMt);
            y -= 7 * MMt;
        }
        w.fillColour (GREY);
        w.text (M, y - 4 * MMt, String::fromUTF8 ("Écart à la tendance du spectre du morceau lui-même (200 Hz - 8 kHz) : aucune courbe de genre imposée. Rouge : excès, bleu : manque."), 7, Writer::regular);
    }

    //------------------------------------------------------------------ page 2 : mesures détaillées et suggestions
    w.newPage();
    y = smallHeader (c, "Mesures et suggestions");
    y = h2 (c, y, String::fromUTF8 ("Mesures détaillées"));
    {
        struct Mz { const char* n; std::function<String (const mm::MixReport&)> fn; };
        const Mz ms[] = { { "Sonie intégrée", [] (const mm::MixReport& r) { return f1 (r.integrated, "LUFS"); } },
                          { "True peak", [] (const mm::MixReport& r) { return f1 (r.tp, "dBTP"); } },
                          { "PLR (crête / sonie)", [] (const mm::MixReport& r) { return f1 (r.plr, "dB"); } },
                          { "LRA (plage de sonie)", [] (const mm::MixReport& r) { return f1 (r.lra, "LU"); } },
                          { "Pente du spectre", [] (const mm::MixReport& r) { return String (r.slope, 1) + " dB/oct"; } },
                          { "Transitoires", [] (const mm::MixReport& r) { return sg (r.transient) + " dB"; } },
                          { "Corrélation globale", [] (const mm::MixReport& r) { return String (r.corr, 2); } },
                          { "Corrélation du grave", [] (const mm::MixReport& r) { return String (r.lowCorr, 2); } },
                          { "Side / total", [] (const mm::MixReport& r) { return sg (r.sideDb) + " dB"; } } };
        std::vector<StringArray> rows;
        for (auto& m : ms) rows.push_back ({ String::fromUTF8 (m.n), val (IN, true, m.fn), val (OUT, true, m.fn), val (REF, haveRef, m.fn) });
        y = table (c, y, { "Mesure", String::fromUTF8 ("Mix (entrée)"), "Master (sortie)", String::fromUTF8 ("Référence") }, rows,
                   { 64 * MMt, 36 * MMt, 38 * MMt, Wp - 2 * M - 138 * MMt }, { 0, 2, 2, 2 }, 3);
    }
    auto newPage = [&] (const String& t) { w.newPage(); return smallHeader (c, t); };
    auto suggestionsBlock = [&] (float yy, const String& head, const std::vector<mm::Suggestion>& items)
    {
        if (items.empty()) return yy;
        const float tw = Wp - 2 * M - 34 * MMt;
        auto hOf = [&] (const mm::Suggestion& s) { return 6 * MMt + (float) Writer::wrap (s.detail, 8, Writer::regular, tw).size() * 3.6f * MMt + 2 * MMt; };
        if (yy - 8 * MMt - hOf (items[0]) < FOOT) yy = newPage (String::fromUTF8 ("Suggestions de l'assistant  ·  suite"));   // jamais un titre seul en bas de page
        yy = h2 (c, yy, head);
        for (auto& s : items)
        {
            const auto lines = Writer::wrap (s.detail, 8, Writer::regular, tw);
            if (yy - hOf (s) < FOOT) yy = newPage (String::fromUTF8 ("Suggestions de l'assistant  ·  suite"));
            w.fillColour (s.severity == 2 ? RED : s.severity == 1 ? ORANGE : BLUE); w.circle (M + 1.6f * MMt, yy - 2.6f * MMt, 1.2f * MMt);
            w.fillColour (INK); w.text (M + 5 * MMt, yy - 3.6f * MMt, s.title, 9, Writer::bold);
            if (! s.changes.empty())
            {
                const String pill = s.applied ? String::fromUTF8 ("Appliquée") : String::fromUTF8 ("Non appliquée");
                const float pw = Writer::textWidth (pill, 7, Writer::bold) + 6 * MMt;
                w.fillColour (s.applied ? GREEN : GREY); w.roundRect (Wp - M - pw, yy - 5 * MMt, pw, 4.6f * MMt, 2.3f * MMt, true, false);
                w.fillColour (Colours::white); w.text (Wp - M - pw / 2, yy - 3.6f * MMt, pill, 7, Writer::bold, 1);
            }
            w.fillColour (GREY);
            float ty = yy - 8.2f * MMt;
            for (auto& l : lines) { w.text (M + 5 * MMt, ty, l, 8, Writer::regular); ty -= 3.6f * MMt; }
            yy = ty - 1.6f * MMt;
            w.strokeColour (LINE); w.lineWidth (0.4f); w.line (M + 5 * MMt, yy + 1.2f * MMt, Wp - M, yy + 1.2f * MMt);
            yy -= 1.5f * MMt;
        }
        return yy - 4 * MMt;
    };
    std::vector<mm::Suggestion> mixL, outL, refL, albL;
    for (auto& s : suggestions) (s.origin == 1 ? refL : s.origin == 2 ? albL : (suggestionsAreMaster ? outL : mixL)).push_back (s);
    if (suggestionsAreMaster) mixL = mixSuggestions;
    y = suggestionsBlock (y, "Analyse du mix", mixL);
    y = suggestionsBlock (y, String::fromUTF8 ("Contrôle du master"), outL);
    y = suggestionsBlock (y, String::fromUTF8 ("Comparaison à la référence"), refL);
    y = suggestionsBlock (y, "Album", albL);

    //------------------------------------------------------------------ page 3 : chaîne, bandes de l'EQ, journal
    w.newPage();
    y = smallHeader (c, String::fromUTF8 ("Chaîne, EQ et journal"));
    y = h2 (c, y, String::fromUTF8 ("Chaîne"));
    {
        std::vector<std::pair<String, bool>> mods { { String::fromUTF8 ("Entrée"), true } };
        static const char* names[numModules] = { "Entrée", "Console", "EQ", "Compression", "Multibande", "Stéréo", "Bande", "Limiteur", "Sortie" };
        for (auto& o : order) mods.push_back ({ String::fromUTF8 (names[o.load()]), moduleOn (o.load()) });
        mods.push_back ({ "Limiteur", moduleOn (mLimit) });
        mods.push_back ({ "Sortie", true });
        const float gap = 3 * MMt, bw = (Wp - 2 * M - 8 * gap) / 9;
        for (size_t i = 0; i < mods.size(); ++i)
        {
            const float x = M + (float) i * (bw + gap);
            const bool on = mods[i].second;
            w.fillColour (on ? ACC : SOFT); w.strokeColour (on ? ACC : LINE); w.lineWidth (0.6f);
            w.roundRect (x, y - 9 * MMt, bw, 9 * MMt, 1.8f * MMt, true, true);
            w.fillColour (on ? Colours::white : GREY); w.text (x + bw / 2, y - 5.6f * MMt, mods[i].first, 6.8f, Writer::bold, 1);
            if (i + 1 < mods.size()) { w.fillColour (GREY); w.text (x + bw + gap / 2, y - 5.6f * MMt, String::fromUTF8 ("›"), 7, Writer::regular, 1); }
        }
        y -= 13 * MMt;
        w.fillColour (GREY);
        w.text (M, y, String::fromUTF8 ("En gris : module coupé.  Latence totale : ") + String (1000.0 * getLatencySamples() / jmax (1.0, sr), 1) + String::fromUTF8 (" ms, compensée par le DAW."), 7, Writer::regular);
        y -= 10 * MMt;
    }
    y = h2 (c, y, String::fromUTF8 ("Bandes de l'EQ"));
    {
        static const char* tn[] = { "Cloche", "Plateau grave", "Plateau aigu", "Coupe-bas", "Coupe-haut", "Encoche", "Passe-bande", "Tilt" };
        static const char* pn[] = { "Stéréo", "Gauche", "Droite", "Mid", "Side" };
        std::vector<StringArray> rows;
        int n = 0;
        for (int b = 0; b < qmix::kNumBands; ++b)
        {
            const auto v = eq.bandValues (b);
            if (! v.used) continue;
            rows.push_back ({ String (++n) + "  " + String::fromUTF8 (tn[jlimit (0, 7, v.type)]) + (v.on ? "" : String::fromUTF8 (" (coupée)")), mm::hz (v.freq),
                              qmix::hasGain (v.type) ? sg (v.gain) + " dB" : String::fromUTF8 ("—"), String (v.q, 2), String::fromUTF8 (pn[jlimit (0, 4, v.place)]),
                              v.dyn ? "seuil " + String (v.thresh, 0) + " dB, " + sg (v.range) + " dB" : String::fromUTF8 ("—") });
        }
        if (rows.empty()) rows.push_back ({ String::fromUTF8 ("Aucune bande"), "", "", "", "", "" });
        y = table (c, y, { "Bande", String::fromUTF8 ("Fréquence"), "Gain", "Q", "Placement", "Dynamique" }, rows,
                   { 36 * MMt, 26 * MMt, 22 * MMt, 16 * MMt, 24 * MMt, Wp - 2 * M - 124 * MMt }, { 0, 2, 2, 2, 0, 0 });
    }
    y = h2 (c, y, String::fromUTF8 ("Journal de la séance"));
    if (appliedLog.isEmpty()) { w.fillColour (GREY); w.text (M, y, String::fromUTF8 ("Aucune suggestion appliquée pendant cette séance."), 8.2f, Writer::regular); }
    for (auto& l : appliedLog)
    {
        if (y < FOOT) y = newPage (String::fromUTF8 ("Journal  ·  suite"));
        const String t = l.upToFirstOccurrenceOf ("  ", false, false), txt = l.fromFirstOccurrenceOf ("  ", false, false);
        const bool undo = txt.startsWith (String::fromUTF8 ("annulé"));
        w.fillColour (GREY); w.text (M, y, t, 8, Writer::bold);
        w.fillColour (undo ? RED : INK);
        w.text (M + 14 * MMt, y, undo ? String::fromUTF8 ("Annulé : ") + txt.fromFirstOccurrenceOf (": ", false, false)
                                       : (txt.startsWith ("Charg") ? txt : String::fromUTF8 ("Appliqué : ") + txt), 8.2f, Writer::regular);
        y -= 4.6f * MMt;
    }

    //------------------------------------------------------------------ page 4 : réglages retenus, moteurs
    w.newPage();
    y = smallHeader (c, String::fromUTF8 ("Réglages retenus"));
    y = h2 (c, y, String::fromUTF8 ("Réglages retenus"));
    {
        struct G { const char* n; std::vector<const char*> pre; };
        const G groups[] = { { "Entrée", { "in_" } }, { "Console", { "con_" } }, { "EQ et tonalité", { "eq_", "tone_" } }, { "Compression", { "comp_", "vmu_", "vca_", "xfmr_" } },
                             { "Multibande", { "mb_" } }, { "Stéréo", { "st_" } }, { "Bande", { "sat_", "tape_" } }, { "Limiteur", { "lim_" } } };
        const float colw = (Wp - 2 * M - 8 * MMt) / 2;
        float ys[2] = { y, y };
        for (auto& g : groups)
        {
            const int col = ys[0] >= ys[1] ? 0 : 1;
            const float x = M + col * (colw + 8 * MMt);
            float yy = ys[col];
            w.fillColour (ACC); w.text (x, yy, String::fromUTF8 (g.n), 8.6f, Writer::bold); yy -= 4.6f * MMt;
            for (auto* q : getParameters())
                if (auto* rp = dynamic_cast<RangedAudioParameter*> (q))
                {
                    bool match = false;
                    for (auto* p : g.pre) match = match || rp->paramID.startsWith (p);
                    if (! match) continue;
                    String v = (rp->getCurrentValueAsText() + " " + rp->getLabel()).trim();
                    if (v == "On") v = "oui"; else if (v == "Off") v = "non";
                    w.fillColour (GREY); w.text (x + 2 * MMt, yy, paramLabelFr (rp->paramID, rp->getName (64)), 8, Writer::regular);
                    w.fillColour (INK); w.text (x + colw, yy, v, 8, Writer::bold, 2);
                    w.strokeColour (LINE); w.lineWidth (0.3f); w.line (x + 2 * MMt, yy - 1.4f * MMt, x + colw, yy - 1.4f * MMt);
                    yy -= 4.6f * MMt;
                }
            ys[col] = yy - 3 * MMt;
        }
        y = jmin (ys[0], ys[1]) - 4 * MMt;
    }
    y = h2 (c, y, "Moteurs");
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
        l.add (String::fromUTF8 ("Ce PDF contient la sauvegarde complète du mastering : MasterMix > Charger un master (PDF) remet ces réglages."));
        for (auto& t : l) { w.fillColour (INK); w.text (M, y, String::fromUTF8 ("·  ") + t, 8.4f, Writer::regular); y -= 5 * MMt; }
    }

    // pieds de page (le nombre total de pages n'est connu qu'à la fin), puis la sauvegarde en pièce jointe
    const auto save = makeSaveXml().toStdString();
    w.addFooters ([&] (int n, int total) { footer (c, n, total); });
    return w.finish (String::fromUTF8 ("MasterMix - rapport de séance - ") + title, "NINE HANDS | DSP", title, "MasterMix - reglages.mmxsave", save);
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
    if (all) loadFullTree (st, false);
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
