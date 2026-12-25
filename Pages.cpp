// Pages de l'écran central de MasterMix : une par module + l'assistant d'analyse
#include "PluginEditor.h"
#include "UiCommon.h"
#include <complex>

using namespace juce;
using namespace MmUi;
using MP = MasterMixProcessor;

namespace
{
    String pct (float v) { return String ((int) std::round (v)) + " %"; }
    String db (float v)  { return dbStr (v); }
    String ms (float v)  { return String (v, v < 10 ? 1 : 0) + " ms"; }

    // historique défilant : niveau d'entrée (gris), sortie (blanc), réductions de gain (courbes depuis le haut)
    void paintHistory (Graphics& g, Rectangle<float> r, float s, const MasterMixEditor& ed, std::initializer_list<std::pair<int, Colour>> grs, float grRange = 12.0f)
    {
        g.setColour (col::screen); g.fillRoundedRectangle (r, 6.0f * s);
        g.setColour (col::panelBorder); g.drawRoundedRectangle (r.reduced (0.5f), 6.0f * s, 1.0f);
        const int N = 600;                                       // 6 s
        const float dx = r.getWidth() / (float) (N - 1);
        auto yLev = [&] (float d) { return r.getBottom() - 3 * s - jlimit (0.0f, 1.0f, (d + 48.0f) / 48.0f) * (r.getHeight() - 6 * s); };
        for (int k = 1; k < 4; ++k)
        {
            g.setColour (col::grid);
            g.fillRect (Rectangle<float> (r.getX() + 4 * s, yLev (-12.0f * k), r.getWidth() - 8 * s, 1.0f));
        }
        Path in, out;
        in.startNewSubPath (r.getX(), r.getBottom());
        for (int i = 0; i < N; ++i)
        {
            const auto& h = ed.ring[(size_t) ((ed.ringPos - N + i + MasterMixEditor::kRing * 2) % MasterMixEditor::kRing)];
            const float x = r.getX() + dx * i;
            in.lineTo (x, yLev (h.inDb));
            float o = h.outDb;                               // enveloppe : maximum sur 50 ms, plus lisible
            for (int q = 1; q < 5; ++q) o = jmax (o, ed.ring[(size_t) ((ed.ringPos - N + i - q + MasterMixEditor::kRing * 2) % MasterMixEditor::kRing)].outDb);
            if (i == 0) out.startNewSubPath (x, yLev (o)); else out.lineTo (x, yLev (o));
        }
        in.lineTo (r.getRight(), r.getBottom()); in.closeSubPath();
        ColourGradient ig (Colour (0xff3a4250).withAlpha (0.55f), r.getX(), r.getY(), Colour (0xff3a4250).withAlpha (0.15f), r.getX(), r.getBottom(), false);
        g.setGradientFill (ig); g.fillPath (in);
        g.setColour (col::marker.withAlpha (0.85f)); g.strokePath (out, PathStrokeType (1.2f * s));
        for (auto& gr : grs)
        {
            Path p; p.startNewSubPath (r.getX(), r.getY() + 3 * s);
            for (int i = 0; i < N; ++i)
            {
                const auto& h = ed.ring[(size_t) ((ed.ringPos - N + i + MasterMixEditor::kRing * 2) % MasterMixEditor::kRing)];
                const float v = gr.first == 0 ? h.grComp : gr.first == 1 ? h.grVca : gr.first == 2 ? h.grMb : h.grLim;
                p.lineTo (r.getX() + dx * i, r.getY() + 3 * s + jlimit (0.0f, 1.0f, v / grRange) * (r.getHeight() * 0.6f));
            }
            Path fill (p); fill.lineTo (r.getRight(), r.getY() + 3 * s); fill.closeSubPath();
            g.setColour (gr.second.withAlpha (0.18f)); g.fillPath (fill);
            g.setColour (gr.second); g.strokePath (p, PathStrokeType (1.4f * s));
        }
    }

    void badge (Graphics& g, float k, Rectangle<float> r, const String& t, const Font& f)
    {
        auto b = Rectangle<float> (r.getRight() - 96 * k, r.getY() + 6 * k, 88 * k, 14 * k);
        g.setColour (Colour (0xe6090b0f)); g.fillRoundedRectangle (b, 4 * k);
        g.setColour (col::panelBorder); g.drawRoundedRectangle (b.reduced (0.5f), 4 * k, 1.0f);
        g.setColour (col::text); g.setFont (f);
        g.drawText (t, b, Justification::centred, false);
    }

    float biquadMagDb (const mm::Biquad& b, double f, double fs)
    {
        const double w = 2.0 * mm::kPi * f / fs;
        const std::complex<double> z1 = std::polar (1.0, -w), z2 = z1 * z1;
        const auto h = (b.b0 + b.b1 * z1 + b.b2 * z2) / (1.0 + b.a1 * z1 + b.a2 * z2);
        return (float) (20.0 * std::log10 (std::abs (h) + 1e-12));
    }
}

//==============================================================================
//  EQ (QMix) : graphique, analyseur, bandes à la souris, fenêtre de la bande
//==============================================================================
class MmUi::EqPage : public Page
{
public:
    EqPage (MasterMixEditor& e) : Page (e, MP::mEq), fft (12)
    {
        animated = true;
        label ("!EQ  " + String::fromUTF8 ("·") + "  QMIX", { 12, 7, 90, 14 });
        static const char* pl[3] = { "Stéréo", "Mid", "Side" };
        static const int pv[3] = { qmix::stereo, qmix::mid, qmix::side };
        for (int i = 0; i < 3; ++i)
            chip (String::fromUTF8 (pl[i]), { 84.0f + 44.0f * i, 6, 41, 16 }, [this, i] { return ed.proc.newBandPlace.load() == pv[i]; },
                  [this, i] { ed.proc.newBandPlace = pv[i]; const int b = ed.proc.selectedBand.load(); if (b >= 0 && ed.proc.eq.bandValues (b).used) ed.proc.eq.setBandParam (b, "place", (float) pv[i]); });
        static const char* md[4] = { "Minimum", "Phase Linéaire", "Analogique", "Phase Naturelle" };
        static const int mv[4] = { qmix::zeroLatency, qmix::linearPhase, qmix::analog, qmix::naturalPhase };
        for (int i = 0; i < 4; ++i)
            chip (String::fromUTF8 (md[i]), { 232.0f + 64.0f * i, 6, i == 3 ? 66.0f : 61.0f, 16 }, [this, i] { return ed.proc.eq.phaseMode.load() == mv[i]; },
                  [this, i] { ed.proc.eq.phaseMode = mv[i]; ed.proc.presetDirty = true; ed.showStatus (String::fromUTF8 ("EQ  ") + String::fromUTF8 (md[i]).toUpperCase()); });
        static const char* fl[3] = { "Précision", "Crisp", "Vintage" };
        for (int i = 0; i < 3; ++i)
            chip (String::fromUTF8 (fl[i]), { 520.0f + 72.0f * i, 6, 69, 16 },
                  [this, i] { return i == 0 ? (ed.proc.eq.phaseMode.load() != qmix::analog || ed.proc.eq.analogFlavour.load() == qmix::flavourClean)
                                             : (ed.proc.eq.phaseMode.load() == qmix::analog && ed.proc.eq.analogFlavour.load() == i); },
                  [this, i] { ed.proc.eq.analogFlavour = i; if (i > 0) ed.proc.eq.phaseMode = qmix::analog; ed.proc.presetDirty = true; });
        // fenêtre de la bande sélectionnée
        typeChip = chip ("BELL", { 248, 196, 84, 16 }, [] { return true; }, [this] { showBandMenu (ed.proc.selectedBand.load()); });
        dynChip  = chip ("Dynamique", { 248, 216, 84, 16 }, [this] { const int b = ed.proc.selectedBand.load(); if (b < 0) return false; const auto v = ed.proc.eq.bandValues (b); return qmix::dynActive (v.dyn, v.type, v.range); },
                         [this] { toggleDynamic (ed.proc.selectedBand.load()); });
        delChip  = chip (String::fromUTF8 ("Supprimer"), { 248, 236, 84, 13 }, [] { return false; }, [this] { const int b = ed.proc.selectedBand.load(); if (b >= 0) { ed.proc.eq.deleteBand (b); ed.proc.selectedBand = -1; } });
        delChip->fontSize = 7.4f;
        kFreq = knob (nullptr, "Freq", { 344, 186, 50, 66 }, [] (float v) { return hzStr (v); });
        kGain = knob (nullptr, "Gain", { 398, 186, 50, 66 }, [] (float v) { return dbStr (v); }, {}, true);
        kQ    = knob (nullptr, "Q", { 452, 186, 50, 66 }, [] (float v) { return String (v, 2); });
        kThr  = knob (nullptr, "Seuil", { 506, 186, 50, 66 }, [this] (float v)
        {
            // le réglage de l'EQ est une position : on affiche le seuil en dB, ou Auto quand l'EQ le règle lui-même
            const int b = ed.proc.selectedBand.load();
            if (qmix::threshIsAuto (v) || (b >= 0 && ed.proc.eq.bandValues (b).threshAuto)) return String ("Auto");
            return String (qmix::threshDbFromPos (v), 1) + " dB";
        });
        autoChip = chip ("Seuil Auto", { 616, 210, 62, 16 }, [this] { const int b = ed.proc.selectedBand.load(); return b >= 0 && ed.proc.eq.bandValues (b).threshAuto; },
                         [this]
                         {
                             const int b = ed.proc.selectedBand.load(); if (b < 0) return;
                             const auto v = ed.proc.eq.bandValues (b);
                             ed.proc.eq.setBandParam (b, "dynauto", v.threshAuto ? 1.0f : 0.0f);
                             if (v.threshAuto && qmix::threshIsAuto (v.threshPos)) ed.proc.eq.setBandParam (b, "thresh", (float) qmix::threshPosFromDb (-24.0));
                             ed.showStatus (v.threshAuto ? String::fromUTF8 ("SEUIL MANUEL") : String::fromUTF8 ("SEUIL AUTOMATIQUE : SUIT LE NIVEAU DE LA BANDE"));
                         });
        autoChip->fontSize = 7.4f; autoChip->setVisible (false);
        kRng  = knob (nullptr, "Plage", { 560, 186, 50, 66 }, [] (float v) { return dbStr (v); }, {}, true);
        for (auto* k : { typeChip, dynChip, delChip }) k->setVisible (false);
        for (auto* k : { kFreq, kGain, kQ, kThr, kRng }) k->setVisible (false);
        win.resize ((size_t) kN); for (int i = 0; i < kN; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * i / (kN - 1));
        fftBuf.resize ((size_t) kN * 2); hold.resize ((size_t) kN); post.assign ((size_t) kN / 2 + 1, -120.0f); pre.assign ((size_t) kN / 2 + 1, -120.0f);
        preHold.resize ((size_t) kN);
    }

    static constexpr int kN = 4096;
    Rectangle<float> graph() const { const float k = s(); return { 8 * k, 28 * k, (float) getWidth() - 16 * k, (float) getHeight() - 36 * k }; }
    float xOf (double f) const { const auto g = graph(); return g.getX() + (float) (std::log10 (f / 20.0) / 3.0) * g.getWidth(); }
    double fAt (float x) const { const auto g = graph(); return 20.0 * std::pow (1000.0, jlimit (0.0, 1.0, (double) ((x - g.getX()) / g.getWidth()))); }
    float yOf (double d) const { const auto g = graph(); return g.getCentreY() - (float) (d / range) * (g.getHeight() * 0.5f - 6 * s()); }
    double dAt (float y) const { const auto g = graph(); return (g.getCentreY() - y) / (g.getHeight() * 0.5f - 6 * s()) * range; }

    void tick() override
    {
        // analyseur : post (couleur) + pré (gris), FFT 4096 Hann, lissage
        pullFifo (ed.proc.eq.postFifo, hold, post);
        pullFifo (ed.proc.eq.preFifo, preHold, pre);
        // fenêtre de la bande sélectionnée
        const int b = ed.proc.selectedBand.load();
        const bool show = b >= 0 && ed.proc.eq.bandValues (b).used;
        if (b != attachedBand)
        {
            attachedBand = b;
            if (show)
            {
                auto& ap = ed.proc.eq.apvts;
                kFreq->attach (ap.getParameter (QmixProcessor::bandId (b, "freq")));
                kGain->attach (ap.getParameter (QmixProcessor::bandId (b, "gain")), true);
                kQ->attach (ap.getParameter (QmixProcessor::bandId (b, "q")));
                kThr->attach (ap.getParameter (QmixProcessor::bandId (b, "thresh")));
                kRng->attach (ap.getParameter (QmixProcessor::bandId (b, "range")), true);
                const auto c = bandColour (b);
                for (auto* k : { kFreq, kGain, kQ, kThr, kRng }) k->colour = c;
                for (auto* ch : { typeChip, dynChip }) ch->colour = c;
            }
        }
        const auto v = show ? ed.proc.eq.bandValues (b) : QmixProcessor::BandValues();
        typeChip->setVisible (show); dynChip->setVisible (show && qmix::canBeDynamic (v.type)); delChip->setVisible (show);
        kFreq->setVisible (show); kGain->setVisible (show && qmix::hasGain (v.type)); kQ->setVisible (show);
        const bool dynOn = show && qmix::dynActive (v.dyn, v.type, v.range);
        kThr->setVisible (dynOn); kRng->setVisible (dynOn); autoChip->setVisible (dynOn);
        if (show) typeChip->text = String (qmix::typeShort (v.type)) + String::fromUTF8 (" ▾");
        Page::tick();
    }

    void pullFifo (QmixProcessor::Fifo& f, std::vector<float>& h, std::vector<float>& outDb)
    {
        std::vector<float> tmp (8192);
        const int got = f.pull (tmp.data(), (int) tmp.size());
        if (got <= 0) return;
        const int keep = jmax (0, kN - got);
        if (keep > 0) std::memmove (h.data(), h.data() + (kN - keep), sizeof (float) * (size_t) keep);
        std::memcpy (h.data() + keep, tmp.data() + (got > kN ? got - kN : 0), sizeof (float) * (size_t) jmin (got, kN));
        for (int i = 0; i < kN; ++i) fftBuf[(size_t) i] = h[(size_t) i] * win[(size_t) i];
        std::fill (fftBuf.begin() + kN, fftBuf.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (fftBuf.data());
        for (int k = 1; k <= kN / 2; ++k)
        {
            const float d = 20.0f * std::log10 (fftBuf[(size_t) k] / (kN * 0.25f) + 1e-9f);
            auto& o = outDb[(size_t) k];
            o = d > o ? d : o + (d - o) * 0.25f;
        }
    }

    Colour bandColour (int b) const
    {
        static const uint32 cs[12] = { 0xffff5a5f, 0xffff9f43, 0xfffeca57, 0xffa3e048, 0xff2ed573, 0xff1dd1a1, 0xff4fc3f7, 0xff5f8cff, 0xff8a6cff, 0xffc56cf0, 0xffff6bcb, 0xffff7f9f };
        return Colour (cs[b % 12]);
    }

    double bandDb (int b, double f) const
    {
        const auto v = ed.proc.eq.bandValues (b);
        if (! v.used || ! v.on) return 0.0;
        const auto d = qmix::design (v.type, v.freq, qmix::hasGain (v.type) ? v.gain : 0.0, v.q, v.slope, ed.proc.currentRate.load(), qmix::zeroLatency);
        return qmix::responseDb (d, f, ed.proc.currentRate.load());
    }

    void paintVisual (Graphics& g, float k) override
    {
        const auto gr = graph();
        g.setColour (col::screen); g.fillRoundedRectangle (gr, 6 * k);
        g.setColour (col::panelBorder); g.drawRoundedRectangle (gr.reduced (0.5f), 6 * k, 1.0f);
        g.saveState(); g.reduceClipRegion (gr.toNearestInt());
        for (double f : { 30.0, 40.0, 50.0, 60.0, 70.0, 80.0, 90.0, 200.0, 300.0, 400.0, 600.0, 700.0, 800.0, 900.0, 3000.0, 4000.0, 6000.0, 7000.0, 8000.0, 9000.0 })
        { g.setColour (col::grid); g.fillRect (Rectangle<float> (xOf (f), gr.getY(), 1.0f, gr.getHeight())); }
        g.setFont (ed.font (0, 7.0f * k));
        for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            g.setColour (col::gridMajor); g.fillRect (Rectangle<float> (xOf (f), gr.getY(), 1.0f, gr.getHeight()));
            g.setColour (col::label); g.drawText (f >= 1000 ? String ((int) (f / 1000)) + "k" : String ((int) f), Rectangle<float> (xOf (f) + 2 * k, gr.getBottom() - 11 * k, 30 * k, 10 * k), Justification::centredLeft, false);
        }
        for (int d = -9; d <= 9; d += 3)
        {
            g.setColour (d == 0 ? col::gridMajor : col::grid); g.fillRect (Rectangle<float> (gr.getX(), yOf (d), gr.getWidth(), 1.0f));
            g.setColour (col::label); g.drawText ((d > 0 ? "+" : "") + String (d), Rectangle<float> (gr.getRight() - 22 * k, yOf (d) - 10 * k, 20 * k, 9 * k), Justification::centredRight, false);
        }
        // analyseur
        auto specPath = [&] (const std::vector<float>& v, bool close)
        {
            Path p; const double fs = ed.proc.currentRate.load(); bool started = false;
            for (int px = 0; px <= 300; ++px)
            {
                const double f = 20.0 * std::pow (1000.0, px / 300.0);
                const double bin = f * kN / fs;
                const int b0 = jlimit (1, kN / 2 - 1, (int) bin);
                float m = -120.0f; const int span = jmax (1, (int) (bin * 0.012));
                for (int q = b0 - span; q <= b0 + span; ++q) m = jmax (m, v[(size_t) jlimit (1, kN / 2, q)]);
                const float y = gr.getBottom() - jlimit (0.0f, 1.0f, (m + 4.5f * (float) std::log2 (f / 1000.0) + 84.0f) / 78.0f) * gr.getHeight();
                if (! started) { p.startNewSubPath (close ? gr.getX() : xOf (f), close ? gr.getBottom() : y); started = true; }
                p.lineTo (xOf (f), y);
            }
            if (close) { p.lineTo (gr.getRight(), gr.getBottom()); p.closeSubPath(); }
            return p;
        };
        g.setColour (Colour (0xff8d96a4).withAlpha (0.35f)); g.strokePath (specPath (pre, false), PathStrokeType (0.8f * k));
        auto sp = specPath (post, true);
        ColourGradient ag (col::eq.withAlpha (0.26f), 0, gr.getY(), col::eq.withAlpha (0.03f), 0, gr.getBottom(), false);
        g.setGradientFill (ag); g.fillPath (sp);
        // courbes : Mid / stéréo (blanc) et Side (pointillés) si des bandes Side existent
        bool anySide = false, anyMid = false;
        for (int b = 0; b < qmix::kNumBands; ++b) { const auto v = ed.proc.eq.bandValues (b); if (v.used) { anySide |= v.place == qmix::side; anyMid |= v.place == qmix::mid; } }
        auto curve = [&] (std::function<bool (int)> take)
        {
            Path p;
            for (int px = 0; px <= 360; ++px)
            {
                const double f = 20.0 * std::pow (1000.0, px / 360.0);
                double d = 0; for (int b = 0; b < qmix::kNumBands; ++b) if (take (qmix::kNumBands > b ? ed.proc.eq.bandValues (b).place : 0) && ed.proc.eq.bandValues (b).used) d += bandDb (b, f);
                const float y = jlimit (gr.getY() - 4.0f, gr.getBottom() + 4.0f, yOf (d));
                if (px == 0) p.startNewSubPath (xOf (f), y); else p.lineTo (xOf (f), y);
            }
            return p;
        };
        // remplissage de chaque bande
        for (int b = 0; b < qmix::kNumBands; ++b)
        {
            const auto v = ed.proc.eq.bandValues (b);
            if (! v.used) continue;
            Path p; p.startNewSubPath (gr.getX(), yOf (0));
            for (int px = 0; px <= 200; ++px) { const double f = 20.0 * std::pow (1000.0, px / 200.0); p.lineTo (xOf (f), jlimit (gr.getY(), gr.getBottom(), yOf (bandDb (b, f)))); }
            p.lineTo (gr.getRight(), yOf (0)); p.closeSubPath();
            g.setColour (bandColour (b).withAlpha (b == ed.proc.selectedBand.load() ? 0.16f : 0.07f)); g.fillPath (p);
        }
        if (anySide) { g.setColour (col::amber); g.fillPath (dashed (curve ([] (int pl) { return pl == qmix::side || pl == qmix::stereo; }), 6 * k, 5 * k, 1.6f * k)); }
        const auto main = curve ([anyMid, anySide] (int pl) { return pl == qmix::stereo || pl == qmix::left || pl == qmix::right || ((anyMid || anySide) ? pl == qmix::mid : true); });
        g.setColour (col::eq.withAlpha (0.35f)); g.strokePath (main, PathStrokeType (5.0f * k));
        g.setColour (col::marker); g.strokePath (main, PathStrokeType (2.0f * k));
        // tonalité Baxandall (inclinaison + air) en trait fin
        const float tilt = ed.proc.pv ("tone_tilt"), air = ed.proc.pv ("tone_air");
        if (std::abs (tilt) > 0.01f || std::abs (air) > 0.01f)
        {
            mm::Biquad lo, hi, ai; const double fs = ed.proc.currentRate.load();
            lo.lowShelf1 (250, -tilt * 0.5, fs); hi.highShelf1 (4000, tilt * 0.5, fs); ai.highShelf1 (10000, air, fs);
            Path p;
            for (int px = 0; px <= 200; ++px)
            {
                const double f = 20.0 * std::pow (1000.0, px / 200.0);
                const float d = biquadMagDb (lo, f, fs) + biquadMagDb (hi, f, fs) + biquadMagDb (ai, f, fs);
                if (px == 0) p.startNewSubPath (xOf (f), yOf (d)); else p.lineTo (xOf (f), yOf (d));
            }
            g.setColour (col::accent.withAlpha (0.9f)); g.fillPath (dashed (p, 3 * k, 3 * k, 1.3f * k));
            g.setFont (ed.font (2, 6.6f * k).withExtraKerningFactor (0.2f));
            g.drawText ("BAXANDALL", Rectangle<float> (gr.getX() + 8 * k, gr.getY() + 6 * k, 80 * k, 9 * k), Justification::centredLeft, false);
        }
        // points des bandes
        for (int b = 0; b < qmix::kNumBands; ++b)
        {
            const auto v = ed.proc.eq.bandValues (b);
            if (! v.used) continue;
            const float x = xOf (v.freq), y = jlimit (gr.getY() + 8 * k, gr.getBottom() - 8 * k, yOf (qmix::hasGain (v.type) ? v.gain : 0.0));
            const auto c = bandColour (b);
            const float r = 6.0f * k;
            if (b == ed.proc.selectedBand.load()) { g.setColour (Colours::white); g.drawEllipse (Rectangle<float> (2 * r + 6 * k, 2 * r + 6 * k).withCentre ({ x, y }), 1.6f * k); }
            g.setColour (c.withAlpha (0.35f * ed.glow())); g.fillEllipse (Rectangle<float> (2 * r + 6 * k, 2 * r + 6 * k).withCentre ({ x, y }));
            g.setColour (v.on ? c : c.withAlpha (0.4f)); g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre ({ x, y }));
            g.setColour (Colour (0xff0a0c10)); g.setFont (ed.font (2, 7.2f * k));
            g.drawText (String (b + 1), Rectangle<float> (2 * r, 2 * r).withCentre ({ x, y }), Justification::centred, false);
            if (v.place != qmix::stereo)
            { g.setColour (c); g.setFont (ed.font (2, 6.0f * k)); g.drawText (qmix::placementShort (v.place), Rectangle<float> (20 * k, 8 * k).withCentre ({ x, y + 11 * k }), Justification::centred, false); }
        }
        // légende
        g.setFont (ed.font (2, 6.6f * k).withExtraKerningFactor (0.2f));
        g.setColour (col::dim);
        g.drawText (String::fromUTF8 ("DOUBLE-CLIC : AJOUTER  ·  GLISSER : FRÉQ / GAIN  ·  MOLETTE : Q  ·  CLIC DROIT : FORME"), Rectangle<float> (gr.getRight() - 430 * k, gr.getY() + 6 * k, 400 * k, 9 * k), Justification::centredRight, false);
        g.restoreState();
        // fond de la fenêtre de bande
        const int b = ed.proc.selectedBand.load();
        if (b >= 0 && ed.proc.eq.bandValues (b).used)
        {
            const auto v = ed.proc.eq.bandValues (b);
            const float w = qmix::dynActive (v.dyn, v.type, v.range) ? 448.0f : 272.0f;
            auto pr = Rectangle<float> (240 * k, 180 * k, w * k, 74 * k);
            g.setColour (Colour (0xf0151a21)); g.fillRoundedRectangle (pr, 7 * k);
            g.setColour (col::segBorder); g.drawRoundedRectangle (pr.reduced (0.5f), 7 * k, 1.0f);
            g.setColour (bandColour (b)); g.fillEllipse (Rectangle<float> (7 * k, 7 * k).withCentre ({ 254 * k, 188 * k }));
            g.setColour (col::text); g.setFont (ed.font (2, 8.4f * k));
            g.drawText ("BANDE " + String (b + 1) + String::fromUTF8 (" · ") + String (qmix::placementName (v.place)).toUpperCase(), Rectangle<float> (262 * k, 182 * k, 140 * k, 12 * k), Justification::centredLeft, false);
        }
    }

    int hit (Point<float> p) const
    {
        const float k = s();
        int best = -1; float bd = 12.0f * k;
        for (int b = 0; b < qmix::kNumBands; ++b)
        {
            const auto v = ed.proc.eq.bandValues (b);
            if (! v.used) continue;
            const auto gr = graph();
            const Point<float> c (xOf (v.freq), jlimit (gr.getY() + 8 * k, gr.getBottom() - 8 * k, yOf (qmix::hasGain (v.type) ? v.gain : 0.0)));
            const float d = c.getDistanceFrom (p);
            if (d < bd) { bd = d; best = b; }
        }
        return best;
    }

    bool inPopup (Point<float> p) const
    {
        const int b = ed.proc.selectedBand.load();
        if (b < 0 || ! ed.proc.eq.bandValues (b).used) return false;
        const float k = s();
        return Rectangle<float> (240 * k, 180 * k, (ed.proc.eq.bandValues (b).dyn ? 380.0f : 272.0f) * k, 74 * k).contains (p);
    }

    void mouseDown (const MouseEvent& e) override
    {
        if (! graph().contains (e.position) || inPopup (e.position)) return;
        const int b = hit (e.position);
        if (e.mods.isPopupMenu()) { if (b >= 0) { ed.proc.selectedBand = b; showBandMenu (b); } return; }
        ed.proc.selectedBand = b;
        drag = b;
        if (b >= 0)
        {
            const auto v = ed.proc.eq.bandValues (b);
            startF = v.freq; startG = v.gain;
            for (auto* id : { "freq", "gain" }) if (auto* p = ed.proc.eq.apvts.getParameter (QmixProcessor::bandId (b, id))) p->beginChangeGesture();
        }
        repaint();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (drag < 0) return;
        const auto v = ed.proc.eq.bandValues (drag);
        const double f = e.mods.isShiftDown() ? startF : jlimit (10.0, 30000.0, fAt (e.position.x));
        ed.proc.eq.setBandParam (drag, "freq", (float) f);
        if (qmix::hasGain (v.type) && ! e.mods.isCommandDown()) ed.proc.eq.setBandParam (drag, "gain", (float) jlimit (-30.0, 30.0, dAt (e.position.y)));
        ed.proc.presetDirty = true;
        ed.showStatus ("BANDE " + String (drag + 1) + "  " + hzStr (f) + (qmix::hasGain (v.type) ? "  " + dbStr (ed.proc.eq.bandValues (drag).gain) : String()));
    }

    void mouseUp (const MouseEvent&) override
    {
        if (drag >= 0) for (auto* id : { "freq", "gain" }) if (auto* p = ed.proc.eq.apvts.getParameter (QmixProcessor::bandId (drag, id))) p->endChangeGesture();
        drag = -1;
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (! graph().contains (e.position) || inPopup (e.position)) return;
        const int b = hit (e.position);
        if (b >= 0) { ed.proc.eq.setBandParam (b, "on", ed.proc.eq.bandValues (b).on ? 0.0f : 1.0f); return; }
        const double f = fAt (e.position.x);
        const int type = f < 40 ? qmix::lowCut : f > 15000 ? qmix::highCut : qmix::bell;
        const int k = ed.proc.eq.createBand ((float) f, (float) jlimit (-30.0, 30.0, dAt (e.position.y)), type);
        if (k >= 0) { ed.proc.eq.setBandParam (k, "place", (float) ed.proc.newBandPlace.load()); ed.proc.selectedBand = k; ed.proc.setParam ("eq_on", 1.0f); }
        ed.proc.presetDirty = true;
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        int b = hit (e.position);
        if (b < 0) b = ed.proc.selectedBand.load();
        if (b < 0 || ! ed.proc.eq.bandValues (b).used) return;
        const auto v = ed.proc.eq.bandValues (b);
        if (qmix::hasSlope (v.type))
        {
            // molette : pente suivante / précédente parmi les valeurs du menu
            int idx = 0; for (int sl = 0; sl < qmix::kNumSlopes; ++sl) if (std::abs (qmix::slopeMenuDb (sl) - v.slope) < std::abs (qmix::slopeMenuDb (idx) - v.slope)) idx = sl;
            ed.proc.eq.setBandParam (b, "slope", (float) qmix::slopePosFromDb (qmix::slopeMenuDb (jlimit (0, qmix::kNumSlopes - 1, idx + (w.deltaY > 0 ? 1 : -1)))));
        }
        else ed.proc.eq.setBandParam (b, "q", (float) jlimit (0.025, 40.0, v.q * std::pow (1.15, w.deltaY > 0 ? 1.0 : -1.0)));
    }

    // Bande dynamique : en service, elle a une plage non nulle. On l'allume avec -6 dB de plage et le seuil automatique
    // (elle ne descend que sur les pointes) ; on l'éteint en gardant sa plage pour la prochaine fois.
    void toggleDynamic (int b)
    {
        if (b < 0) return;
        auto& q = ed.proc.eq;
        const auto v = q.bandValues (b);
        if (! qmix::canBeDynamic (v.type)) return;
        if (qmix::dynActive (v.dyn, v.type, v.range)) { q.setBandParam (b, "dyn", 0.0f); return; }
        q.setBandParam (b, "dyn", 1.0f);
        if (std::abs (v.range) < 0.005f) { q.setBandParam (b, "range", -6.0f); q.setBandParam (b, "dynauto", 0.0f); }
    }

    void showBandMenu (int b)
    {
        if (b < 0) return;
        const auto v = ed.proc.eq.bandValues (b);
        PopupMenu m; m.setLookAndFeel (&ed.menuLnf);
        MmMenu::addHeader (m, ed.fonts, MmMenu::icoEq, bandColour (b), "Band " + String (b + 1), hzStr (v.freq));
        PopupMenu shape, place, slope;
        for (int t = 0; t < qmix::numTypes; ++t) shape.addItem (100 + t, qmix::typeName (t), true, v.type == t);
        for (int p = 0; p < qmix::numPlacements; ++p) place.addItem (200 + p, qmix::placementName (p), true, v.place == p);
        for (int sl = 0; sl < qmix::kNumSlopes; ++sl) slope.addItem (300 + sl, qmix::isBrickwall (qmix::slopeMenuDb (sl)) ? String ("Brickwall") : String ((int) qmix::slopeMenuDb (sl)) + " dB/oct", true, std::abs (v.slope - qmix::slopeMenuDb (sl)) < 0.5);
        m.addSubMenu ("Shape", shape);
        m.addSubMenu ("Stereo Placement", place);
        if (qmix::hasSlope (v.type)) m.addSubMenu ("Slope", slope);
        if (qmix::canBeDynamic (v.type)) m.addItem (400, "Dynamic Band", true, qmix::dynActive (v.dyn, v.type, v.range));
        m.addItem (401, "Enable Band", true, v.on);
        m.addItem (403, String::fromUTF8 ("Écouter cette bande seule (") + qmix::placementName (v.place) + ")", true, ed.proc.soloBand.load() == b);
        m.addSeparator();
        m.addItem (402, "Delete Band");
        m.showMenuAsync (ed.menuAt(), [this, b] (int r)
        {
            auto& q = ed.proc.eq;
            if (r >= 100 && r < 100 + qmix::numTypes) q.setBandParam (b, "type", (float) (r - 100));
            else if (r >= 200 && r < 200 + qmix::numPlacements) q.setBandParam (b, "place", (float) (r - 200));
            else if (r >= 300 && r < 300 + qmix::kNumSlopes) q.setBandParam (b, "slope", (float) qmix::slopePosFromDb (qmix::slopeMenuDb (r - 300)));
            else if (r == 400) toggleDynamic (b);
            else if (r == 401) q.setBandParam (b, "on", q.bandValues (b).on ? 0.0f : 1.0f);
            else if (r == 402) { q.deleteBand (b); ed.proc.selectedBand = -1; if (ed.proc.soloBand.load() == b) ed.proc.soloBand = -1; }
            else if (r == 403)
            {
                const bool on = ed.proc.soloBand.load() != b;
                ed.proc.soloBand = on ? b : -1;
                ed.showStatus (on ? String::fromUTF8 ("BANDE ") + String (b + 1) + String::fromUTF8 (" SEULE") : String::fromUTF8 ("ÉCOUTE NORMALE"));
                return;
            }
            ed.proc.presetDirty = true;
        });
    }

private:
    juce::dsp::FFT fft;
    std::vector<float> win, fftBuf, hold, preHold, post, pre;
    double range = 12.0, startF = 1000, startG = 0;
    int drag = -1, attachedBand = -2;
    Chip* typeChip = nullptr, *dynChip = nullptr, *delChip = nullptr;
    Knob* kFreq = nullptr, *kGain = nullptr, *kQ = nullptr, *kThr = nullptr, *kRng = nullptr;
    Chip* autoChip = nullptr;
};

//==============================================================================
//  Assistant : analyse du mix + suggestions
//==============================================================================
class MmUi::AnalysisPage : public Page
{
public:
    AnalysisPage (MasterMixEditor& e) : Page (e, MasterMixEditor::kAnalysis)
    {
        animated = true;
        label ("!ASSISTANT", { 12, 7, 76, 14 });
        bAnalyse = chip ("Analyser le mix", { 458, 6, 80, 17 }, [this] { auto& a = ed.proc.analyzer; return a.state.load() == mm::MixAnalyzer::capturing && ! a.outputMode.load(); },
                         [this] { toggleCapture (false); });
        bCheck = chip (String::fromUTF8 ("Contrôler le master"), { 541, 6, 94, 17 }, [this] { auto& a = ed.proc.analyzer; return a.state.load() == mm::MixAnalyzer::capturing && a.outputMode.load(); },
                       [this] { toggleCapture (true); });
        bAll = chip ("Tout appliquer", { 638, 6, 66, 17 }, [] { return false; }, [this]
        {
            ed.proc.applyAll();
            ed.showStatus (String::fromUTF8 ("SUGGESTIONS APPLIQUÉES") + (ed.proc.dosage.load() != 100 && ! ed.proc.suggestionsAreMaster ? String::fromUTF8 (" À ") + String (ed.proc.dosage.load()) + " %" : String()));
            repaint();
        });
        bDose = chip ("Dosage", { 707, 6, 37, 17 }, [this] { return ed.proc.dosage.load() != 100; }, [this] { dosageMenu(); });
        bDose->textFn = [this] { return String (ed.proc.dosage.load()) + " %"; };
        bAnalyse->fontSize = bCheck->fontSize = bAll->fontSize = bDose->fontSize = 8.0f;
        // outils de séance : annulation, avant / après, comparaison à la référence, album, livraison, rapport
        bUndo = chip ("Annuler", { 84, 6, 52, 17 }, [] { return false; }, [this] { doUndo(); });
        bCompare = chip (String::fromUTF8 ("Avant / Après"), { 139, 6, 68, 17 }, [this] { return ed.proc.comparing.load(); }, [this]
        {
            if (! ed.proc.toggleCompare()) { ed.showStatus (String::fromUTF8 ("RIEN À COMPARER : AUCUNE ACTION MÉMORISÉE")); return; }
            ed.showStatus (ed.proc.comparing.load() ? String::fromUTF8 ("ÉCOUTE : ") + ed.proc.undoLabel().toUpperCase() : String::fromUTF8 ("RÉGLAGES ACTUELS"));
            repaint();
        });
        bRef = chip (String::fromUTF8 ("Référence"), { 210, 6, 62, 17 }, [this] { return ed.proc.uiRefOverlay.load(); }, [this] { referenceMenu(); });
        bAlbum = chip ("Album", { 275, 6, 50, 17 }, [this] { return ed.proc.uiAlbum.load(); }, [this] { albumMenu(); });
        bDest = chip ("Livraison", { 328, 6, 68, 17 }, [] { return false; }, [this] { deliveryMenu(); });
        bReport = chip ("Rapport", { 399, 6, 56, 17 }, [] { return false; }, [this] { exportReport(); });
        for (auto* c : { bUndo, bCompare, bRef, bAlbum, bDest, bReport }) c->fontSize = 8.0f;
        bRef->textFn = [this] { const float pr = ed.proc.refProgress.load(); return ed.proc.hasReference() && ! ed.proc.refAnalysed.load() && pr >= 0.0f && pr < 1.0f
                                    ? String::fromUTF8 ("Réf. ") + String ((int) (pr * 100)) + " %" : String::fromUTF8 ("Référence ▾"); };
        bAlbum->textFn = [] { return String::fromUTF8 ("Album ▾"); };
        bDest->textFn = [this] { return String (mm::Delivery::name (ed.proc.destination.load())) + String::fromUTF8 (" ▾"); };
        bReport->textFn = [] { return String::fromUTF8 ("Rapport ▾"); };
        bUndo->textFn = [this] { return ed.proc.history.empty() ? String ("Annuler") : String::fromUTF8 ("Annuler ↶"); };
        bCompare->textFn = [this] { return ed.proc.comparing.load() ? String::fromUTF8 ("Avant ◂") : String::fromUTF8 ("Avant / Après"); };
    }

    //---------------------------------------------------------------- dosage des corrections
    void dosageMenu()
    {
        PopupMenu m; m.setLookAndFeel (&ed.menuLnf);
        MmMenu::addHeader (m, ed.fonts, MmMenu::icoAnalyzer, col::accent, String::fromUTF8 ("Dosage des corrections"), String::fromUTF8 ("EQ, glue, couleur, largeur ; pas le volume"));
        const int d = ed.proc.dosage.load();
        static const int v[4] = { 50, 75, 100, 125 };
        static const char* n[4] = { "50 % : Retouche Légère", "75 % : Prudent", "100 % : Ce Que Propose L'Analyse", "125 % : Appuyé" };
        for (int i = 0; i < 4; ++i) m.addItem (i + 1, String::fromUTF8 (n[i]), true, d == v[i]);
        m.showMenuAsync (ed.menuAt(), [this] (int r)
        {
            if (r < 1) return;
            ed.proc.dosage = v[r - 1];
            ed.showStatus (String::fromUTF8 ("DOSAGE DES CORRECTIONS : ") + String (v[r - 1]) + String::fromUTF8 (" % (PROCHAINES APPLICATIONS)"));
            repaint();
        });
    }

    //---------------------------------------------------------------- bilan du contrôle : mesure par mesure
    void bilanMenu()
    {
        PopupMenu m; m.setLookAndFeel (&ed.menuLnf);
        MmMenu::addHeader (m, ed.fonts, MmMenu::icoAnalyzer, col::accent, String::fromUTF8 ("Bilan des corrections"), String::fromUTF8 ("Mix → master"));
        static const char* vd[4] = { "tenue", "améliorée", "inchangée", "allée trop loin" };
        int id = 1;
        for (auto& b : ed.proc.bilan)
            m.addItem (id++, b.title + "   " + b.before + String::fromUTF8 (" → ") + b.after + "   " + String::fromUTF8 (vd[jlimit (0, 3, b.verdict)]), true, b.verdict == 0);
        m.showMenuAsync (ed.menuAt(), [] (int) {});
    }

    //---------------------------------------------------------------- livraison
    void deliveryMenu()
    {
        PopupMenu m; m.setLookAndFeel (&ed.menuLnf);
        MmMenu::addHeader (m, ed.fonts, MmMenu::icoAnalyzer, col::accent, String::fromUTF8 ("Livraison"), String::fromUTF8 ("Ce que le support impose, pas une cible de sonie"));
        const int d = ed.proc.destination.load();
        m.addItem (1, String::fromUTF8 ("Streaming et fichiers : -1 dBTP, 24 bits"), true, d == 0);
        m.addItem (2, String::fromUTF8 ("CD : -0,3 dBTP, dither 16 bits"), true, d == 1);
        m.addItem (3, String::fromUTF8 ("Vinyle (pré-master) : grave mono 150 Hz, 9 dB de marge"), true, d == 2);
        m.showMenuAsync (ed.menuAt(), [this] (int r)
        {
            if (r < 1) return;
            ed.proc.applyDestination (r - 1);
            ed.showStatus (String::fromUTF8 ("LIVRAISON : ") + String (mm::Delivery::name (r - 1)).toUpperCase());
            repaint();
        });
    }

    //---------------------------------------------------------------- annulation
    void doUndo()
    {
        const auto l = ed.proc.undoLabel();
        if (ed.proc.undo()) ed.showStatus (String::fromUTF8 ("ANNULÉ : ") + l.toUpperCase());
        else ed.showStatus (String::fromUTF8 ("RIEN À ANNULER"));
        repaint();
    }

    // place des suggestions venues de la référence ou de l'album en tête de liste (en remplaçant les précédentes)
    void putFirst (std::vector<mm::Suggestion> v, int origin)
    {
        auto& sg = ed.proc.suggestions;
        sg.erase (std::remove_if (sg.begin(), sg.end(), [origin] (const mm::Suggestion& x) { return x.origin == origin; }), sg.end());
        sg.insert (sg.begin(), v.begin(), v.end());
        scroll = 0; repaint();
    }

    //---------------------------------------------------------------- référence comparée
    void referenceMenu()
    {
        PopupMenu m; m.setLookAndFeel (&ed.menuLnf);
        const bool have = ed.proc.hasReference(), an = ed.proc.refAnalysed.load();
        m.addItem (1, String::fromUTF8 ("Charger une référence…"));
        m.addItem (2, String::fromUTF8 ("Superposer la référence au spectre"), an, ed.proc.uiRefOverlay && an);
        m.addItem (3, String::fromUTF8 ("Rapprocher le master de la référence"), an && (ed.proc.outputReport.valid || ed.proc.analyzer.inputReport.valid));
        m.addSeparator();
        m.addItem (4, String::fromUTF8 ("Retirer la référence"), have);
        if (have && ! an) m.addItem (5, ed.proc.refProgress.load() < 0.0f ? String::fromUTF8 ("Référence trop courte pour être analysée (10 s minimum)") : String::fromUTF8 ("Analyse de la référence en cours…"), false, false);
        m.showMenuAsync (ed.menuAt(), [this] (int r)
        {
            if (r == 1) { ed.proc.uiRefOverlay = true; ed.loadReferenceFile(); }
            else if (r == 2) ed.proc.uiRefOverlay = ! ed.proc.uiRefOverlay.load();
            else if (r == 3)
            {
                putFirst (ed.proc.referenceAdvice(), 1);
                ed.showStatus (String::fromUTF8 ("COMPARAISON À LA RÉFÉRENCE"));
            }
            else if (r == 4) { ed.proc.clearReference(); ed.proc.uiRefOverlay = false; }
            repaint();
        });
    }

    //---------------------------------------------------------------- album
    void albumMenu()
    {
        PopupMenu m; m.setLookAndFeel (&ed.menuLnf);
        m.addItem (1, String::fromUTF8 ("Afficher l'album « ") + ed.proc.albumName + String::fromUTF8 (" »"), true, ed.proc.uiAlbum);
        m.addItem (2, String::fromUTF8 ("Ajouter ce titre (dernier contrôle du master)"), ed.proc.outputReport.valid);
        m.addItem (3, String::fromUTF8 ("Aligner ce titre sur l'album"));
        m.addSeparator();
        PopupMenu other;
        int id = 100;
        albums.clear();
        for (auto& f : MasterMixProcessor::albumFolder().findChildFiles (File::findFiles, false, "*.json"))
        {
            albums.add (f.getFileNameWithoutExtension());
            other.addItem (id++, f.getFileNameWithoutExtension(), true, f.getFileNameWithoutExtension() == File::createLegalFileName (ed.proc.albumName));
        }
        if (albums.isEmpty()) other.addItem (99, String::fromUTF8 ("Aucun album enregistré"), false, false);
        m.addSubMenu (String::fromUTF8 ("Changer d'album"), other);
        m.addItem (4, String::fromUTF8 ("Nouvel album…"));
        m.addItem (5, String::fromUTF8 ("Retirer ce titre de l'album"));
        m.addItem (6, String::fromUTF8 ("Ouvrir le dossier des albums"));
        m.showMenuAsync (ed.menuAt(), [this] (int r)
        {
            if (r == 1) ed.proc.uiAlbum = ! ed.proc.uiAlbum.load();
            else if (r == 2)
            {
                String why;
                if (ed.proc.addToAlbum (why)) { ed.proc.uiAlbum = true; ed.showStatus (String::fromUTF8 ("AJOUTÉ À L'ALBUM : ") + why.toUpperCase()); }
                else ed.showStatus (why.toUpperCase());
            }
            else if (r == 3) { ed.proc.uiAlbum = true; putFirst (ed.proc.albumAdvice (ed.proc.readAlbum()), 2); ed.showStatus (String::fromUTF8 ("ALIGNEMENT SUR L'ALBUM")); }
            else if (r == 4) newAlbum();
            else if (r == 5) removeFromAlbum();
            else if (r == 6) { MasterMixProcessor::albumFolder().createDirectory(); MasterMixProcessor::albumFolder().startAsProcess(); }
            else if (r >= 100 && r - 100 < albums.size()) { ed.proc.albumName = albums[r - 100]; ed.proc.uiAlbum = true; ed.showStatus (String::fromUTF8 ("ALBUM : ") + ed.proc.albumName.toUpperCase()); }
            repaint();
        });
    }

    void newAlbum()
    {
        auto* w = new AlertWindow (String::fromUTF8 ("Nouvel album"), String::fromUTF8 ("Nom de l'album (chaque titre de l'album, dans son propre MasterMix, choisit ce même nom) :"), MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", String(), String());
        if (auto* te = w->getTextEditor ("name")) te->setLookAndFeel (&ed.menuLnf);   // clic droit : menu standard du plugin
        w->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        w->addButton ("Annuler", 0, KeyPress (KeyPress::escapeKey));
        SafePointer<AnalysisPage> safe (this);
        w->enterModalState (true, ModalCallbackFunction::create ([safe, w] (int r)
        {
            if (safe == nullptr || r != 1) return;
            const auto n = w->getTextEditorContents ("name").trim();
            if (n.isEmpty()) return;
            safe->ed.proc.albumName = n;
            safe->ed.proc.uiAlbum = true;
            safe->ed.showStatus (String::fromUTF8 ("ALBUM : ") + n.toUpperCase());
            safe->repaint();
        }), true);
    }

    void removeFromAlbum()
    {
        auto f = ed.proc.albumFile();
        auto v = JSON::parse (f);
        if (auto* arr = v["tracks"].getArray())
        {
            for (int i = arr->size(); --i >= 0;) if ((*arr)[i]["id"].toString() == ed.proc.trackId) arr->remove (i);
            f.replaceWithText (JSON::toString (v));
            ed.showStatus (String::fromUTF8 ("TITRE RETIRÉ DE L'ALBUM"));
        }
    }

    //---------------------------------------------------------------- rapport
    void exportReport()
    {
        PopupMenu m; m.setLookAndFeel (&ed.menuLnf);
        MmMenu::addHeader (m, ed.fonts, MmMenu::icoAnalyzer, col::accent, String::fromUTF8 ("Rapport de séance"), String::fromUTF8 ("PDF avec la sauvegarde du mastering"));
        m.addItem (3, String::fromUTF8 ("Contrôle qualité avant livraison"));
        m.addSeparator();
        m.addItem (1, String::fromUTF8 ("Enregistrer le rapport (PDF)…"));
        m.addItem (2, String::fromUTF8 ("Charger un master (PDF)…"));
        m.showMenuAsync (ed.menuAt(), [this] (int r)
        {
            if (r == 1) ed.openInfoDialog(); else if (r == 2) ed.loadMasterPdf();
            else if (r == 3) { putFirst (ed.proc.qualityAdvice(), 3); ed.showStatus (String::fromUTF8 ("CONTRÔLE QUALITÉ : ") + String (mm::Delivery::name (ed.proc.destination.load())).toUpperCase()); }
        });
    }

    void toggleCapture (bool output)
    {
        auto& a = ed.proc.analyzer;
        if (a.state.load() == mm::MixAnalyzer::capturing)
        {
            if (a.secondsCaptured.load() < 10.0) { ed.showStatus (String::fromUTF8 ("ÉCOUTE TROP COURTE  (10 S MINIMUM)")); return; }
            ed.proc.finishAnalysis();
            ed.showStatus (String::fromUTF8 ("ANALYSE EN COURS..."));
        }
        else
        {
            ed.proc.startAnalysis (output);
            scroll = 0;
            ed.showStatus (output ? String::fromUTF8 ("LANCEZ LA LECTURE DU MASTER") : String::fromUTF8 ("LANCEZ LA LECTURE DU MIX"));
        }
    }

    void tick() override
    {
        auto& a = ed.proc.analyzer;
        const int st = a.state.load();
        bAnalyse->text = (st == mm::MixAnalyzer::capturing && ! a.outputMode.load()) ? String::fromUTF8 ("Terminer l'écoute") : String ("Analyser le mix");
        bCheck->text = (st == mm::MixAnalyzer::capturing && a.outputMode.load()) ? String::fromUTF8 ("Terminer le contrôle") : String::fromUTF8 ("Contrôler le master");
        if (ed.proc.pollAnalysis()) { scroll = 0; ed.showStatus (String ((int) ed.proc.suggestions.size()) + " SUGGESTIONS"); }
        Page::tick();
    }

    Rectangle<float> listArea() const { const float k = s(); return { 446 * k, 28 * k, 296 * k, (float) getHeight() - 36 * k }; }
    // une carte se déplie d'un clic pour montrer tout son texte
    StringArray detailLines (int i) const
    {
        const float k = s();
        const Font f = ed.font (0, 7.4f * k);
        const float w = listArea().getWidth() - 16 * k;
        StringArray words, lines; words.addTokens (ed.proc.suggestions[(size_t) i].detail, " ", "");
        String cur;
        for (auto& wd : words)
        {
            const String t = cur.isEmpty() ? wd : cur + " " + wd;
            if (cur.isNotEmpty() && GlyphArrangement::getStringWidth (f, t) > w) { lines.add (cur); cur = wd; } else cur = t;
        }
        if (cur.isNotEmpty()) lines.add (cur);
        return lines;
    }
    float cardH (int i) const
    {
        const float k = s();
        if (i != open || ! isPositiveAndBelow (i, (int) ed.proc.suggestions.size())) return 54.0f * k;
        return jmax (54.0f * k, (22.0f + 10.6f * (float) detailLines (i).size()) * k);
    }
    Rectangle<float> card (int i) const
    {
        const auto l = listArea(); const float k = s();
        float y = l.getY();
        for (int j = scroll; j < i; ++j) y += cardH (j) + 4.0f * k;
        for (int j = i; j < scroll; ++j) y -= cardH (j) + 4.0f * k;
        return { l.getX(), y, l.getWidth(), cardH (i) };
    }
    Rectangle<float> applyRect (int i) const { const auto c = card (i); const float k = s(); return { c.getRight() - 58 * k, c.getY() + 5 * k, 52 * k, 14 * k }; }

    void paintVisual (Graphics& g, float k) override
    {
        auto& a = ed.proc.analyzer;
        const int st = a.state.load();
        const auto& r = a.report;
        // spectre
        auto sp = Rectangle<float> (8 * k, 28 * k, 430 * k, 170 * k);
        g.setColour (col::screen); g.fillRoundedRectangle (sp, 6 * k);
        g.setColour (col::panelBorder); g.drawRoundedRectangle (sp.reduced (0.5f), 6 * k, 1.0f);
        g.saveState(); g.reduceClipRegion (sp.reduced (1.0f).toNearestInt());
        auto xOf = [&] (double f) { return sp.getX() + (float) (std::log10 (f / 20.0) / 3.0) * sp.getWidth(); };
        g.setFont (ed.font (0, 6.6f * k));
        const bool albumView = ed.proc.uiAlbum.load() && st != mm::MixAnalyzer::capturing && st != mm::MixAnalyzer::computing;
        for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            if (albumView) break;
            g.setColour (col::grid); g.fillRect (Rectangle<float> (xOf (f), sp.getY(), 1.0f, sp.getHeight()));
            g.setColour (col::label); g.drawText (f >= 1000 ? String ((int) (f / 1000)) + "k" : String ((int) f), Rectangle<float> (xOf (f) + 2 * k, sp.getBottom() - 10 * k, 24 * k, 9 * k), Justification::centredLeft, false);
        }
        if (st == mm::MixAnalyzer::capturing || st == mm::MixAnalyzer::computing)
        {
            const double sec = a.secondsCaptured.load();
            g.setColour (col::text); g.setFont (ed.font (2, 13 * k));
            g.drawText (st == mm::MixAnalyzer::computing ? String::fromUTF8 ("Analyse en cours…") : (a.outputMode.load() ? String::fromUTF8 ("Contrôle du master : ") : String::fromUTF8 ("J'écoute le mix : ")) + String ((int) sec) + " s",
                        sp.withTrimmedBottom (40 * k), Justification::centred, false);
            g.setColour (col::dim); g.setFont (ed.font (0, 8.4f * k));
            g.drawFittedText (String::fromUTF8 ("Jouez le morceau en entier si possible (au moins 10 s, idéalement les passages les plus forts),\npuis cliquez sur « Terminer ». Le mix est mesuré à l'entrée de MasterMix, avant tout traitement."),
                              sp.withTrimmedTop (90 * k).reduced (14 * k, 0).toNearestInt(), Justification::centredTop, 3);
            const float v = (float) jmin (1.0, sec / 60.0);
            auto bar = Rectangle<float> (sp.getX() + 40 * k, sp.getY() + 76 * k, sp.getWidth() - 80 * k, 4 * k);
            g.setColour (col::track); g.fillRoundedRectangle (bar, 2 * k);
            g.setColour (col::accent); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * v), 2 * k);
        }
        else if (albumView) paintAlbum (g, sp, k);
        else if (r.valid)
        {
            float lo = 0;
            for (int b = 0; b < mm::MixReport::kBands; ++b) lo = jmin (lo, r.ltas[(size_t) b]);
            const float floorDb = jmax (-60.0f, lo);
            auto yOf = [&] (float d) { return sp.getY() + 10 * k + (d / floorDb) * (sp.getHeight() - 24 * k); };
            // zones
            static const double zl[mm::MixReport::kZones + 1] = { 20, 45, 120, 500, 2000, 5000, 10000, 20000 };
            static const char* zn[mm::MixReport::kZones] = { "SUB", "GRAVE", "BAS MÉD.", "MÉDIUM", "PRÉSENCE", "SIBIL.", "AIR" };
            for (int z = 0; z < mm::MixReport::kZones; ++z)
            {
                const float d = r.zoneDev[(size_t) z];
                const auto zr = Rectangle<float> (xOf (zl[z]), sp.getY(), xOf (zl[z + 1]) - xOf (zl[z]), sp.getHeight());
                if (std::abs (d) > 2.0f)
                {
                    g.setColour ((d > 0 ? col::red : col::eq).withAlpha (jmin (0.22f, std::abs (d) * 0.035f)));
                    g.fillRect (zr);
                }
                g.setFont (ed.font (2, 5.8f * k).withExtraKerningFactor (0.15f));
                g.setColour (std::abs (d) > 2.0f ? (d > 0 ? col::red : col::eq) : col::label);
                g.drawText (String::fromUTF8 (zn[z]), zr.withHeight (10 * k).translated (0, 2 * k), Justification::centred, false);
                g.setFont (ed.font (3, 6.4f * k));
                g.drawText (dbStr (d), zr.withHeight (10 * k).translated (0, 11 * k), Justification::centred, false);
            }
            Path p, t, sd;
            for (int b = 0; b < mm::MixReport::kBands; ++b)
            {
                const double f = mm::MixReport::bandHz (b);
                if (f > 20000) break;
                const float x = xOf (f);
                if (b == 0) { p.startNewSubPath (x, yOf (r.ltas[0])); t.startNewSubPath (x, yOf (r.trend[0])); sd.startNewSubPath (x, yOf (r.sideLtas[0])); }
                else { p.lineTo (x, yOf (r.ltas[(size_t) b])); t.lineTo (x, yOf (r.trend[(size_t) b])); sd.lineTo (x, yOf (jmax (floorDb, r.sideLtas[(size_t) b]))); }
            }
            // référence superposée, calée sur le même niveau moyen entre 200 Hz et 8 kHz
            const bool refOn = ed.proc.uiRefOverlay && ed.proc.refAnalysed.load();
            if (refOn)
            {
                const auto& rr = ed.proc.refReport;
                double a = 0, bsum = 0; int c = 0;
                for (int b = 0; b < mm::MixReport::kBands; ++b) { const double f = mm::MixReport::bandHz (b); if (f < 200 || f > 8000) continue; a += r.ltas[(size_t) b]; bsum += rr.ltas[(size_t) b]; ++c; }
                const float off = c ? (float) ((a - bsum) / c) : 0.0f;
                Path rp;
                for (int b = 0; b < mm::MixReport::kBands; ++b)
                {
                    const double f = mm::MixReport::bandHz (b);
                    if (f > 20000) break;
                    const float yv = yOf (jmax (floorDb, rr.ltas[(size_t) b] + off));
                    if (b == 0) rp.startNewSubPath (xOf (f), yv); else rp.lineTo (xOf (f), yv);
                }
                g.setColour (col::amber.withAlpha (0.85f)); g.strokePath (rp, PathStrokeType (1.6f * k, PathStrokeType::curved, PathStrokeType::rounded));
            }
            g.setColour (col::green.withAlpha (0.55f)); g.strokePath (sd, PathStrokeType (1.0f * k));
            g.setColour (col::accent.withAlpha (0.9f)); g.fillPath (dashed (t, 5 * k, 4 * k, 1.3f * k));
            g.setColour (col::marker); g.strokePath (p, PathStrokeType (2.0f * k, PathStrokeType::curved, PathStrokeType::rounded));
            g.setFont (ed.font (2, 6.2f * k).withExtraKerningFactor (0.15f));
            g.setColour (col::marker); g.drawText (String::fromUTF8 ("SPECTRE MOYEN"), Rectangle<float> (sp.getX() + 8 * k, sp.getBottom() - 22 * k, 80 * k, 9 * k), Justification::centredLeft, false);
            g.setColour (col::accent); g.drawText (String::fromUTF8 ("TENDANCE  ") + String (r.slope, 1) + " dB/OCT", Rectangle<float> (sp.getX() + 84 * k, sp.getBottom() - 22 * k, 110 * k, 9 * k), Justification::centredLeft, false);
            g.setColour (col::green); g.drawText ("SIDE", Rectangle<float> (sp.getX() + 196 * k, sp.getBottom() - 22 * k, 40 * k, 9 * k), Justification::centredLeft, false);
            if (refOn) { g.setColour (col::amber); g.drawText (String::fromUTF8 ("RÉFÉRENCE  ") + ed.proc.referenceName().toUpperCase(), Rectangle<float> (sp.getX() + 228 * k, sp.getBottom() - 22 * k, 196 * k, 9 * k), Justification::centredLeft, true); }
        }
        else
        {
            g.setColour (col::text); g.setFont (ed.font (2, 12 * k));
            g.drawText (String::fromUTF8 ("Écoute de mastering"), sp.withTrimmedBottom (70 * k), Justification::centred, false);
            g.setColour (col::dim); g.setFont (ed.font (0, 8.4f * k));
            g.drawFittedText (String::fromUTF8 ("1. Cliquez sur « Analyser le mix » et lancez la lecture du morceau.\n2. MasterMix mesure l'équilibre, la dynamique, la stéréo et la marge du mix\n    et propose des réglages adaptés à CE mix (aucun preset, aucune courbe de genre).\n3. Appliquez, écoutez, puis « Contrôler le master » vérifie le résultat."),
                              sp.withTrimmedTop (80 * k).reduced (24 * k, 0).toNearestInt(), Justification::topLeft, 5);
        }
        g.restoreState();
        // mesures
        auto mr = Rectangle<float> (8 * k, 204 * k, 430 * k, 48 * k);
        paintPanel (g, mr, k, Colour (0xff0e1217), Colour (0xff0b0e12));
        struct M { const char* n; String v; };
        const bool ok = r.valid && st != mm::MixAnalyzer::capturing;
        const M ms[6] = { { "SONIE", ok ? String (r.integrated, 1) + " LUFS" : String::fromUTF8 ("—") },
                          { "PLR", ok ? String (r.plr, 1) + " dB" : String::fromUTF8 ("—") },
                          { "LRA", ok ? String (r.lra, 1) + " LU" : String::fromUTF8 ("—") },
                          { "TRUE PEAK", ok ? String (r.tp, 1) + " dBTP" : String::fromUTF8 ("—") },
                          { "TRANSITOIRES", ok ? dbStr (r.transient) : String::fromUTF8 ("—") },
                          { "CORR. GRAVE", ok ? String (r.lowCorr, 2) : String::fromUTF8 ("—") } };
        for (int i = 0; i < 6; ++i)
        {
            const auto c = Rectangle<float> (mr.getX() + 10 * k + i * 70 * k, mr.getY() + 8 * k, 68 * k, 34 * k);
            g.setFont (ed.font (2, 6.0f * k).withExtraKerningFactor (0.18f)); g.setColour (col::dim);
            g.drawText (String::fromUTF8 (ms[i].n), c.withHeight (10 * k), Justification::centredLeft, false);
            g.setFont (ed.font (3, 10.5f * k)); g.setColour (col::text);
            g.drawText (ms[i].v, c.withTrimmedTop (12 * k).withHeight (13 * k), Justification::centredLeft, false);
            if (ed.proc.uiRefOverlay && ed.proc.refAnalysed.load())
            {
                const auto& rr = ed.proc.refReport;
                const String rv = i == 0 ? String (rr.integrated, 1) : i == 1 ? String (rr.plr, 1) : i == 2 ? String (rr.lra, 1) : i == 3 ? String (rr.tp, 1) : i == 4 ? dbStr (rr.transient) : String (rr.lowCorr, 2);
                g.setFont (ed.font (3, 6.6f * k)); g.setColour (col::amber);
                g.drawText (String::fromUTF8 ("réf. ") + rv, c.withTrimmedTop (25 * k).withHeight (9 * k), Justification::centredLeft, false);
            }
        }
        // suggestions
        if (lastGen != ed.proc.analysisGeneration) { lastGen = ed.proc.analysisGeneration; open = -1; scroll = 0; }
        const auto la = listArea();
        g.saveState(); g.reduceClipRegion (la.toNearestInt());
        auto& sg = ed.proc.suggestions;
        if (sg.empty())
        {
            g.setColour (col::dim); g.setFont (ed.font (0, 8.4f * k));
            g.drawFittedText (String::fromUTF8 ("Les suggestions apparaîtront ici après l'écoute."), la.reduced (10 * k).toNearestInt(), Justification::centredTop, 3);
        }
        for (int i = 0; i < (int) sg.size(); ++i)
        {
            const auto c = card (i);
            if (c.getBottom() < la.getY() || c.getY() > la.getBottom()) continue;
            const auto& x = sg[(size_t) i];
            const Colour ac = x.severity == 2 ? col::red : x.severity == 1 ? col::amber : col::eq;
            g.setColour (Colour (0xff11161c)); g.fillRoundedRectangle (c, 6 * k);
            if (x.applied) { g.setColour (col::green.withAlpha (0.6f)); g.drawRoundedRectangle (c.reduced (0.5f), 6 * k, 1.0f); }
            g.setColour (ac); g.fillEllipse (Rectangle<float> (5 * k, 5 * k).withCentre ({ c.getX() + 9 * k, c.getY() + 12 * k }));
            g.setColour (col::text); g.setFont (ed.font (2, 9.0f * k));
            const bool act = ! x.changes.empty();
            g.drawText (x.title, Rectangle<float> (c.getX() + 16 * k, c.getY() + 5 * k, c.getWidth() - (act ? 124 : 24) * k, 13 * k), Justification::centredLeft, true);
            if (act && x.origin != 3)
            {
                // étape de la séance, à gauche du bouton
                g.setFont (ed.font (2, 5.6f * k).withExtraKerningFactor (0.15f)); g.setColour (col::label);
                g.drawText (String::fromUTF8 (mm::areaName (x)) + (x.manual ? String::fromUTF8 ("  ·  À L'OREILLE") : String()), Rectangle<float> (c.getRight() - 168 * k, c.getY() + 6 * k, 104 * k, 12 * k), Justification::centredRight, false);
            }
            g.setColour (col::dim.brighter (0.15f)); g.setFont (ed.font (0, 7.4f * k));
            {
                const auto lines = detailLines (i);
                const int shown = i == open ? lines.size() : jmin (3, lines.size());
                const bool cut = shown < lines.size();
                for (int ln = 0; ln < shown; ++ln)
                {
                    auto lr = Rectangle<float> (c.getX() + 8 * k, c.getY() + (18.0f + 10.6f * ln) * k, c.getWidth() - 16 * k, 10.6f * k);
                    if (cut && ln == shown - 1) lr.removeFromRight (40 * k);
                    g.drawText (lines[ln], lr, Justification::centredLeft, true);
                }
                if (cut)
                {
                    // texte coupé : un clic sur la carte la déplie
                    g.setColour (col::accent); g.setFont (ed.font (2, 7.0f * k));
                    g.drawText (String::fromUTF8 ("suite ▾"), Rectangle<float> (c.getRight() - 46 * k, c.getY() + (18.0f + 10.6f * 2) * k, 38 * k, 10.6f * k), Justification::centredRight, false);
                }
            }
            if (! x.changes.empty())
                paintChip (g, applyRect (i), x.applied ? String::fromUTF8 ("Appliqué ✓") : String ("Appliquer"), x.applied, k, ed.font (1, 7.4f * k), ed.glow(), x.applied ? col::green : col::accent);
        }
        g.restoreState();
    }

    void mouseDown (const MouseEvent& e) override
    {
        auto& sg = ed.proc.suggestions;
        for (int i = 0; i < (int) sg.size(); ++i)
        {
            if (! listArea().contains (e.position)) break;
            if (applyRect (i).contains (e.position) && ! sg[(size_t) i].changes.empty())
            {
                const int keep = ed.proc.selectedModule.load();
                ed.proc.applySuggestion (i);
                ed.proc.selectedModule = keep;              // on reste sur l'assistant
                ed.showStatus (sg[(size_t) i].title.toUpperCase() + String::fromUTF8 ("  APPLIQUÉ"));
                repaint(); return;
            }
            if (card (i).contains (e.position))
            {
                // clic : déplier / replier ; double-clic : le module concerné (ou le détail du bilan)
                if (e.getNumberOfClicks() >= 2)
                {
                    if (sg[(size_t) i].origin == 4) { bilanMenu(); return; }
                    if (sg[(size_t) i].module >= 0) { ed.selectModule (sg[(size_t) i].module); return; }
                }
                open = open == i ? -1 : i;
                repaint(); return;
            }
        }
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (! listArea().contains (e.position)) return;
        const int maxScroll = jmax (0, (int) ed.proc.suggestions.size() - 2);
        scroll = jlimit (0, maxScroll, scroll + (w.deltaY < 0 ? 1 : -1));
        repaint();
    }

private:
    Chip* bAnalyse = nullptr, *bCheck = nullptr, *bAll = nullptr, *bDose = nullptr, *bUndo = nullptr, *bRef = nullptr, *bAlbum = nullptr, *bReport = nullptr, *bCompare = nullptr, *bDest = nullptr;
    int scroll = 0, open = -1, lastGen = -1;
    StringArray albums;
    double lastAlbumRead = 0; std::vector<MasterMixProcessor::AlbumTrack> albumCache;

    void paintAlbum (Graphics& g, Rectangle<float> sp, float k)
    {
        const double now = Time::getMillisecondCounterHiRes() * 0.001;
        if (now - lastAlbumRead > 1.5) { albumCache = ed.proc.readAlbum(); lastAlbumRead = now; }     // les autres instances écrivent dans le même fichier
        g.setFont (ed.font (2, 7.0f * k).withExtraKerningFactor (0.15f));
        g.setColour (col::accent);
        g.drawText (String::fromUTF8 ("ALBUM  « ") + ed.proc.albumName.toUpperCase() + String::fromUTF8 (" »  ·  ") + String ((int) albumCache.size()) + " TITRE" + (albumCache.size() > 1 ? "S" : ""),
                    Rectangle<float> (sp.getX() + 10 * k, sp.getY() + 6 * k, sp.getWidth() - 20 * k, 11 * k), Justification::centredLeft, false);
        if (albumCache.empty())
        {
            g.setColour (col::dim); g.setFont (ed.font (0, 8.2f * k));
            g.drawFittedText (String::fromUTF8 ("Pour chaque titre de l'album, dans son propre MasterMix :\n1. réglez le master, puis « Contrôler le master » ;\n2. Album ▾ > « Ajouter ce titre ».\nPuis « Aligner ce titre sur l'album » sur chacun : sonie et couleur se rapprochent de celles des autres titres."),
                              sp.reduced (24 * k, 30 * k).toNearestInt(), Justification::topLeft, 6);
            return;
        }
        std::vector<double> l; for (auto& t : albumCache) l.push_back (t.lufs);
        std::sort (l.begin(), l.end());
        const double med = l[l.size() / 2];
        static const char* hd[6] = { "TITRE", "SONIE", "ÉCART", "PLR", "PENTE", "GRAVE / AIR" };
        const float cx[6] = { 10, 168, 220, 268, 314, 366 };
        const float rh = 14.0f * k;
        float y = sp.getY() + 22 * k;
        g.setFont (ed.font (2, 5.8f * k).withExtraKerningFactor (0.15f)); g.setColour (col::dim);
        for (int c = 0; c < 6; ++c) g.drawText (String::fromUTF8 (hd[c]), Rectangle<float> (sp.getX() + cx[c] * k, y, 60 * k, 9 * k), Justification::centredLeft, false);
        y += 11 * k;
        for (size_t i = 0; i < albumCache.size() && y + rh < sp.getBottom() - 4 * k; ++i)
        {
            const auto& t = albumCache[i];
            const bool me = t.id == ed.proc.trackId;
            if (me) { g.setColour (col::accent.withAlpha (0.14f)); g.fillRoundedRectangle (Rectangle<float> (sp.getX() + 4 * k, y, sp.getWidth() - 8 * k, rh), 3 * k); }
            g.setFont (ed.font (me ? 2 : 1, 7.6f * k)); g.setColour (me ? col::text : col::dim.brighter (0.3f));
            g.drawText (t.name, Rectangle<float> (sp.getX() + cx[0] * k, y, 154 * k, rh), Justification::centredLeft, true);
            g.setFont (ed.font (3, 7.6f * k));
            const double d = t.lufs - med;
            g.drawText (String (t.lufs, 1), Rectangle<float> (sp.getX() + cx[1] * k, y, 48 * k, rh), Justification::centredLeft, false);
            g.setColour (std::abs (d) > 1.0 ? col::amber : col::green);
            g.drawText ((d >= 0 ? "+" : "") + String (d, 1), Rectangle<float> (sp.getX() + cx[2] * k, y, 44 * k, rh), Justification::centredLeft, false);
            g.setColour (me ? col::text : col::dim.brighter (0.3f));
            g.drawText (String (t.plr, 1), Rectangle<float> (sp.getX() + cx[3] * k, y, 44 * k, rh), Justification::centredLeft, false);
            g.drawText (String (t.slope, 1), Rectangle<float> (sp.getX() + cx[4] * k, y, 48 * k, rh), Justification::centredLeft, false);
            g.drawText (dbStr (t.zones[1]) + " / " + dbStr (t.zones[6]), Rectangle<float> (sp.getX() + cx[5] * k, y, 64 * k, rh), Justification::centredLeft, false);
            y += rh + 1 * k;
        }
    }
};

//==============================================================================
//  Pages des autres modules
//==============================================================================
namespace
{
    class ConsolePage : public Page
    {
    public:
        ConsolePage (MasterMixEditor& e) : Page (e, MP::mConsole)
        {
            label ("!CONSOLE  " + String::fromUTF8 ("·") + "  PREMIX", { 12, 7, 120, 14 });
            static const char* names[6] = { "Tube", "Transistor", "Op-Amp", "Vintage", "Crisp", "Digital" };
            for (int i = 0; i < 6; ++i)
                chip (names[i], { 12.0f + 121.0f * i, 30, 116, 22 }, [this, i] { return (int) ed.proc.pv ("con_model") == i; }, [this, i] { ed.proc.setParam ("con_model", (float) i); });
            auto& c = ed.proc.console;
            const float y = 150;
            knob (ed.mp ("con_drive"), "Drive", { 20, y, 72, 92 }, db, {}, true);
            knob (ed.mp ("con_out"), "Sortie", { 104, y, 72, 92 }, db, {}, true);
            knob (MasterMixEditor::subParam (c, "hpf"), "HPF", { 200, y + 10, 60, 82 }, [] (float v) { return v <= 20.5f ? String ("Off") : hzStr (v); });
            knob (MasterMixEditor::subParam (c, "low"), "Low", { 270, y + 10, 60, 82 }, db, {}, true);
            knob (MasterMixEditor::subParam (c, "high"), "High", { 340, y + 10, 60, 82 }, db, {}, true);
            knob (ed.mp ("con_mix"), "Mix", { 420, y, 72, 92 }, pct);
            auto toggleSub = [this] (const char* id) { if (auto* p = MasterMixEditor::subParam (ed.proc.console, id)) p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f); };
            auto isSub = [this] (const char* id) { auto* p = MasterMixEditor::subParam (ed.proc.console, id); return p != nullptr && p->getValue() > 0.5f; };
            chip ("Mode Bus", { 520, 168, 100, 18 }, [isSub] { return isSub ("bus"); }, [toggleSub] { toggleSub ("bus"); });
            chip ("Transformateur", { 520, 192, 100, 18 }, [isSub] { return isSub ("xfmr"); }, [toggleSub] { toggleSub ("xfmr"); });
            chip (String::fromUTF8 ("Suréchant. 4x"), { 630, 168, 100, 18 }, [isSub] { return isSub ("os"); }, [toggleSub] { toggleSub ("os"); });
            chip ("Gain Auto", { 630, 192, 100, 18 }, [isSub] { return isSub ("autogain"); }, [toggleSub] { toggleSub ("autogain"); });
        }
        void paintVisual (Graphics& g, float k) override
        {
            static const char* d[6] = {
                "Préampli à lampes : harmoniques paires, compression douce des crêtes, grave plein.",
                "Classe A discrète : harmoniques 2 et 3 modérées, bas médium dense, attaque ferme.",
                "Circuit à amplis op : couleur légère et rapide, haut du spectre ouvert.",
                "Vintage : transformateurs, grave rond et haut soyeux, saturation progressive.",
                "Crisp : son précis et percutant, médium avant, légère dureté qui donne du mordant.",
                "Numérique : aucune couleur, seulement les filtres et le gain." };
            auto r = Rectangle<float> (12 * k, 62 * k, (float) getWidth() - 24 * k, 72 * k);
            g.setColour (col::screen); g.fillRoundedRectangle (r, 6 * k);
            g.setColour (col::panelBorder); g.drawRoundedRectangle (r.reduced (0.5f), 6 * k, 1.0f);
            g.setColour (mc); g.setFont (ed.font (2, 12 * k));
            const int m = jlimit (0, 5, (int) ed.proc.pv ("con_model"));
            g.drawText (ed.mp ("con_model")->getCurrentValueAsText(), r.reduced (14 * k, 10 * k).withHeight (16 * k), Justification::centredLeft, false);
            g.setColour (col::dim); g.setFont (ed.font (0, 8.6f * k));
            g.drawFittedText (String::fromUTF8 (d[m]), r.reduced (14 * k, 10 * k).withTrimmedTop (22 * k).toNearestInt(), Justification::topLeft, 2);
            g.setColour (col::label); g.setFont (ed.font (0, 7.2f * k));
            g.drawFittedText (String::fromUTF8 ("Le gain automatique garde le niveau constant : Drive change la couleur, pas le volume."),
                              Rectangle<float> (520 * k, 216 * k, 210 * k, 30 * k).toNearestInt(), Justification::topLeft, 2);
        }
    };

    class CompPage : public Page
    {
    public:
        CompPage (MasterMixEditor& e) : Page (e, MP::mComp)
        {
            animated = true;
            label (String::fromUTF8 ("!COMP  ·  ÉTAGE 1  →  VCA  →  TRANSFO"), { 12, 7, 220, 14 });
            chip ("Opto", { 236, 6, 50, 16 }, [this] { return ed.proc.pv ("comp_type") < 0.5f; }, [this] { ed.proc.setParam ("comp_type", 0); });
            chip ("Vari-Mu", { 289, 6, 54, 16 }, [this] { return ed.proc.pv ("comp_type") > 0.5f; }, [this] { ed.proc.setParam ("comp_type", 1); });
            chip ("VCA", { 356, 6, 44, 16 }, [this] { return ed.proc.pv ("vca_on") > 0.5f; }, [this] { ed.toggleParam ("vca_on"); }, col::multi);
            chip ("SC HPF", { 403, 6, 50, 16 }, [this] { return ed.proc.pv ("vca_sc") > 0.5f; }, [this] { ed.toggleParam ("vca_sc"); });
            static const char* tn[4] = { "Off", "Nickel", "Iron", "Steel" };
            for (int i = 0; i < 4; ++i)
                chip (tn[i], { 528.0f + 54.0f * i, 6, 51, 16 }, [this, i] { return (int) ed.proc.pv ("xfmr_type") == i; }, [this, i] { ed.proc.setParam ("xfmr_type", (float) i); }, col::sat);
            label ("!" + String::fromUTF8 ("ÉTAGE 1"), { 12, 128, 100, 12 });
            label (String::fromUTF8 ("!VCA DISCRET"), { 318, 128, 100, 12 });
            label ("!TRANSFO", { 652, 128, 100, 12 });
            const float y = 144, w = 54, h = 80;
            auto& c = ed.proc.comp;
            opto = { knob (ed.mp ("comp_peak"), "Peak red.", { 10, y, w, h }, pct), knob (ed.mp ("comp_gain"), "Gain", { 68, y, w, h }, pct),
                     knob (MasterMixEditor::subParam (c, "hf"), "HF", { 126, y, w, h }, pct),
                     knob (MasterMixEditor::subParam (c, "hpf"), "SC HPF", { 184, y, w, h }, [] (float v) { return v <= 20.5f ? String ("Off") : hzStr (v); }),
                     knob (MasterMixEditor::subParam (c, "mix"), "Mix", { 242, y, w, h }, pct) };
            mu = { knob (ed.mp ("vmu_thresh"), "Seuil", { 10, y, w, h }, db), knob (ed.mp ("vmu_attack"), "Attaque", { 68, y, w, h }, {}),
                   knob (ed.mp ("vmu_release"), "Retour", { 126, y, w, h }, {}), knob (ed.mp ("vmu_makeup"), "Gain", { 184, y, w, h }, db) };
            muLimit = chip ("Limit", { 246, y + 20, 46, 16 }, [this] { return ed.proc.pv ("vmu_limit") > 0.5f; }, [this] { ed.toggleParam ("vmu_limit"); });
            auto vcaOn = [this] { return ed.proc.pv ("vca_on") > 0.5f; };
            int i = 0;
            for (auto* k : { knob (ed.mp ("vca_thresh"), "Seuil", { 316.0f, y, w, h }, db, col::multi), knob (ed.mp ("vca_ratio"), "Ratio", { 370.0f, y, w, h }, {}, col::multi),
                             knob (ed.mp ("vca_attack"), "Attaque", { 424.0f, y, w, h }, {}, col::multi), knob (ed.mp ("vca_release"), "Retour", { 478.0f, y, w, h }, {}, col::multi),
                             knob (ed.mp ("vca_makeup"), "Gain", { 532.0f, y, w, h }, db, col::multi), knob (ed.mp ("vca_mix"), "Mix", { 586.0f, y, w, h }, pct, col::multi) })
            { k->enabledFn = vcaOn; ++i; }
            knob (ed.mp ("xfmr_drive"), "Drive", { 660, y, 62, h }, pct, col::sat)->enabledFn = [this] { return ed.proc.pv ("xfmr_type") > 0.5f; };
        }
        void tick() override
        {
            const bool isMu = ed.proc.pv ("comp_type") > 0.5f;
            for (auto* k : opto) k->setVisible (! isMu);
            for (auto* k : mu) k->setVisible (isMu);
            muLimit->setVisible (isMu);
            Page::tick();
        }
        void paintVisual (Graphics& g, float k) override
        {
            auto r = Rectangle<float> (8 * k, 28 * k, (float) getWidth() - 16 * k, 94 * k);
            paintHistory (g, r, k, ed, { { 0, col::comp }, { 1, col::multi } });
            g.setFont (ed.font (2, 6.4f * k).withExtraKerningFactor (0.2f));
            g.setColour (col::comp); g.drawText (ed.proc.pv ("comp_type") > 0.5f ? "GR VARI-MU" : "GR OPTO", Rectangle<float> (r.getX() + 8 * k, r.getBottom() - 12 * k, 80 * k, 9 * k), Justification::centredLeft, false);
            g.setColour (col::multi); g.drawText ("GR VCA", Rectangle<float> (r.getX() + 72 * k, r.getBottom() - 12 * k, 60 * k, 9 * k), Justification::centredLeft, false);
            badge (g, k, r, String (ed.proc.comp.grDb.load() + ed.proc.muGr.load(), 1) + " / " + String (ed.proc.vcaGr.load(), 1) + " dB", ed.font (3, 8.6f * k));
            g.setColour (Colour (0xff1f2630)); g.fillRect (Rectangle<float> (309 * k, 130 * k, 1.0f, 120 * k)); g.fillRect (Rectangle<float> (645 * k, 130 * k, 1.0f, 120 * k));
        }
    private:
        std::vector<Knob*> opto, mu;
        Chip* muLimit = nullptr;
    };

    class MultiPage : public Page
    {
    public:
        MultiPage (MasterMixEditor& e) : Page (e, MP::mMulti)
        {
            animated = true;
            label (String::fromUTF8 ("!MULTIBANDE  ·  COMPMIX 4 BANDES"), { 12, 7, 220, 14 });
            auto& m = ed.proc.multi;
            auto isPhase = [this] (int v) { auto* p = MasterMixEditor::subParam (ed.proc.multi, "phase"); return p != nullptr && (int) std::round (p->convertFrom0to1 (p->getValue())) == v; };
            auto setPhase = [this] (int v) { if (auto* p = MasterMixEditor::subParam (ed.proc.multi, "phase")) p->setValueNotifyingHost (p->convertTo0to1 ((float) v)); };
            chip ("Phase Min.", { 560, 6, 76, 16 }, [isPhase] { return isPhase (0); }, [setPhase] { setPhase (0); });
            chip (String::fromUTF8 ("Phase Linéaire"), { 640, 6, 92, 16 }, [isPhase] { return isPhase (1); }, [setPhase] { setPhase (1); });
            const float y = 150, w = 62, h = 86;
            auto hzF = [] (float v) { return hzStr (v); };
            knob (MasterMixEditor::subParam (m, "peak"), "Peak red.", { 8, y, w, h }, pct);
            knob (MasterMixEditor::subParam (m, "xo1"), "X-over 1", { 76, y, w, h }, hzF);
            knob (MasterMixEditor::subParam (m, "xo2"), "X-over 2", { 144, y, w, h }, hzF);
            knob (MasterMixEditor::subParam (m, "xo3"), "X-over 3", { 212, y, w, h }, hzF);
            static const char* bn[4] = { "Grave", "Bas méd.", "Haut méd.", "Aigu" };
            for (int b = 0; b < 4; ++b)
                knob (MasterMixEditor::subParam (m, CompMixProcessor::bandId (b, "pr")), String::fromUTF8 (bn[b]), { 296.0f + 68.0f * b, y, w, h }, db, {}, true);
            knob (MasterMixEditor::subParam (m, "gain"), "Gain", { 584, y, w, h }, pct);
            knob (MasterMixEditor::subParam (m, "mix"), "Mix", { 652, y, w, h }, pct);
            label ("!BANDES  (PEAK RELATIF)", { 300, 136, 200, 12 });
        }
        void paintVisual (Graphics& g, float k) override
        {
            auto r = Rectangle<float> (8 * k, 28 * k, (float) getWidth() - 16 * k, 100 * k);
            g.setColour (col::screen); g.fillRoundedRectangle (r, 6 * k);
            g.setColour (col::panelBorder); g.drawRoundedRectangle (r.reduced (0.5f), 6 * k, 1.0f);
            auto xOf = [&] (double f) { return r.getX() + (float) (std::log10 (f / 20.0) / 3.0) * r.getWidth(); };
            const auto xo = ed.proc.multi.crossovers();
            const double edges[5] = { 20, xo[0], xo[1], xo[2], 20000 };
            static const char* bn[4] = { "GRAVE", "BAS MÉD.", "HAUT MÉD.", "AIGU" };
            for (int b = 0; b < 4; ++b)
            {
                const float x0 = xOf (edges[b]), x1 = xOf (edges[b + 1]);
                const float gr = ed.proc.multi.bandGrDb[b].load();
                const auto br = Rectangle<float> (x0 + 3 * k, r.getY() + 16 * k, x1 - x0 - 6 * k, jlimit (0.0f, 1.0f, gr / 10.0f) * (r.getHeight() - 30 * k));
                g.setColour (mc.withAlpha (0.25f)); g.fillRoundedRectangle (br, 3 * k);
                g.setColour (mc); g.fillRect (br.withHeight (2 * k).withY (br.getBottom() - 2 * k));
                g.setFont (ed.font (2, 6.6f * k).withExtraKerningFactor (0.2f)); g.setColour (col::dim);
                g.drawText (String::fromUTF8 (bn[b]), Rectangle<float> (x0, r.getY() + 4 * k, x1 - x0, 10 * k), Justification::centred, false);
                g.setFont (ed.font (3, 9 * k)); g.setColour (col::text);
                g.drawText ("-" + String (gr, 1) + " dB", Rectangle<float> (x0, r.getBottom() - 14 * k, x1 - x0, 11 * k), Justification::centred, false);
                if (b > 0) { g.setColour (mc.withAlpha (0.8f)); g.fillRect (Rectangle<float> (x0 - 0.5f, r.getY() + 2 * k, 1.5f, r.getHeight() - 4 * k)); }
            }
        }
    };

    class StereoPage : public Page
    {
    public:
        StereoPage (MasterMixEditor& e) : Page (e, MP::mStereo)
        {
            animated = true;
            label (String::fromUTF8 ("!STÉRÉO  ·  IMAGEUR M/S"), { 12, 7, 200, 14 });
            knob (ed.mp ("st_width"), "Largeur", { 470, 60, 100, 118 }, pct);
            knob (ed.mp ("st_mono"), "Basses mono", { 600, 60, 100, 118 }, [] (float v) { return v <= 20.5f ? String ("Off") : String ((int) std::round (v)) + " Hz"; });
            chip ("12 dB/oct", { 600, 190, 48, 16 }, [this] { return ed.proc.pv ("st_slope") < 0.5f; }, [this] { ed.proc.setParam ("st_slope", 0); });
            chip ("24 dB/oct", { 652, 190, 48, 16 }, [this] { return ed.proc.pv ("st_slope") > 0.5f; }, [this] { ed.proc.setParam ("st_slope", 1); });
        }
        void paintVisual (Graphics& g, float k) override
        {
            paintScope (g, Rectangle<float> (12 * k, 28 * k, 222 * k, 222 * k), ed.scope, ed.scopePos, k, mc, 0.55f);
            auto r = Rectangle<float> (246 * k, 28 * k, 206 * k, 222 * k);
            g.setColour (col::screen); g.fillRoundedRectangle (r, 6 * k);
            g.setColour (col::panelBorder); g.drawRoundedRectangle (r.reduced (0.5f), 6 * k, 1.0f);
            // schéma : largeur par fréquence
            const float f0 = ed.proc.pv ("st_mono"), w = ed.proc.pv ("st_width") * 0.01f;
            auto xOf = [&] (double f) { return r.getX() + 10 * k + (float) (std::log10 (f / 20.0) / 3.0) * (r.getWidth() - 20 * k); };
            const float base = r.getY() + 120 * k, top = r.getY() + 36 * k;
            Path p; p.startNewSubPath (xOf (20), base);
            for (int i = 0; i <= 120; ++i)
            {
                const double f = 20.0 * std::pow (1000.0, i / 120.0);
                float wf = w;
                if (f0 > 20.5f) { const double x = f / f0; const int ord = ed.proc.pv ("st_slope") > 0.5f ? 4 : 2; wf *= (float) (std::pow (x, ord) / std::sqrt (1.0 + std::pow (x, 2 * ord))); }
                p.lineTo (xOf (f), base - jlimit (0.0f, 2.0f, wf) * 0.5f * (base - top));
            }
            p.lineTo (xOf (20000), base); p.closeSubPath();
            g.setColour (mc.withAlpha (0.2f)); g.fillPath (p);
            g.setColour (mc); g.strokePath (p, PathStrokeType (1.4f * k));
            g.setColour (col::label); g.fillRect (Rectangle<float> (xOf (20), base - 0.5f * (base - top), xOf (20000) - xOf (20), 1.0f));
            g.setFont (ed.font (2, 6.4f * k).withExtraKerningFactor (0.2f)); g.setColour (col::dim);
            g.drawText (String::fromUTF8 ("LARGEUR PAR FRÉQUENCE"), Rectangle<float> (r.getX() + 10 * k, r.getY() + 8 * k, 180 * k, 10 * k), Justification::centredLeft, false);
            g.drawText ("100 %", Rectangle<float> (r.getRight() - 40 * k, base - 0.5f * (base - top) - 10 * k, 32 * k, 9 * k), Justification::centredRight, false);
            for (double f : { 50.0, 200.0, 1000.0, 5000.0 })
                g.drawText (f >= 1000 ? String ((int) (f / 1000)) + "k" : String ((int) f), Rectangle<float> (xOf (f) - 12 * k, base + 3 * k, 24 * k, 9 * k), Justification::centred, false);
            // mesures
            const float c = ed.proc.corr.load();
            g.setFont (ed.font (2, 6.6f * k).withExtraKerningFactor (0.2f)); g.setColour (col::dim);
            g.drawText (String::fromUTF8 ("CORRÉLATION"), Rectangle<float> (r.getX() + 10 * k, r.getY() + 150 * k, 100 * k, 10 * k), Justification::centredLeft, false);
            g.drawText ("SIDE / MID", Rectangle<float> (r.getX() + 110 * k, r.getY() + 150 * k, 90 * k, 10 * k), Justification::centredLeft, false);
            g.setFont (ed.font (3, 15 * k)); g.setColour (c < 0 ? col::red : col::text);
            g.drawText ((c >= 0 ? "+" : "") + String (c, 2), Rectangle<float> (r.getX() + 10 * k, r.getY() + 162 * k, 100 * k, 18 * k), Justification::centredLeft, false);
            g.setColour (col::text);
            g.drawText (String ((int) std::round (ed.proc.sideRatio.load() * 100)) + " %", Rectangle<float> (r.getX() + 110 * k, r.getY() + 162 * k, 90 * k, 18 * k), Justification::centredLeft, false);
            g.setColour (col::label); g.setFont (ed.font (0, 7.0f * k));
            g.drawFittedText (String::fromUTF8 ("Sous la fréquence choisie, le Side est filtré (égaliseur elliptique) : le grave reste au centre."),
                              Rectangle<float> (r.getX() + 10 * k, r.getY() + 188 * k, r.getWidth() - 20 * k, 28 * k).toNearestInt(), Justification::topLeft, 2);
        }
    };

    class SatPage : public Page
    {
    public:
        SatPage (MasterMixEditor& e) : Page (e, MP::mSat)
        {
            label (String::fromUTF8 ("!BANDE  ·  MAGNÉTOPHONE DE MASTERING 1/2\""), { 12, 7, 300, 14 });
            chip ("15 ips", { 560, 30, 76, 20 }, [this] { return ed.proc.pv ("tape_speed") < 0.5f; }, [this] { ed.proc.setParam ("tape_speed", 0); });
            chip ("30 ips", { 646, 30, 76, 20 }, [this] { return ed.proc.pv ("tape_speed") > 0.5f; }, [this] { ed.proc.setParam ("tape_speed", 1); });
            knob (ed.mp ("tape_drive"), "Drive", { 560, 80, 76, 98 }, db);
            knob (ed.mp ("tape_mix"), "Mix", { 646, 80, 76, 98 }, pct);
        }
        void paintVisual (Graphics& g, float k) override
        {
            auto r = Rectangle<float> (8 * k, 28 * k, 536 * k, 222 * k);
            g.setColour (col::screen); g.fillRoundedRectangle (r, 6 * k);
            g.setColour (col::panelBorder); g.drawRoundedRectangle (r.reduced (0.5f), 6 * k, 1.0f);
            // réponse en fréquence réelle de la bande (bosse de tête, haut du spectre) à la vitesse choisie
            mm::Tape t; const double fs = 96000.0; t.prepare (fs); t.design ((int) ed.proc.pv ("tape_speed"), ed.proc.pv ("tape_mix") * 0.01);
            auto xOf = [&] (double f) { return r.getX() + 12 * k + (float) (std::log10 (f / 20.0) / 3.0) * (r.getWidth() - 24 * k); };
            auto yOf = [&] (double d) { return r.getCentreY() - (float) d * 14 * k; };
            for (int d = -3; d <= 3; ++d) { g.setColour (d == 0 ? col::gridMajor : col::grid); g.fillRect (Rectangle<float> (r.getX() + 6 * k, yOf (d), r.getWidth() - 12 * k, 1.0f)); }
            Path p;
            for (int i = 0; i <= 240; ++i)
            {
                const double f = 20.0 * std::pow (1000.0, i / 240.0);
                const float d = biquadMagDb (t.bump[0], f, fs) + biquadMagDb (t.dip[0], f, fs) + biquadMagDb (t.hf[0], f, fs) + biquadMagDb (t.lp[0], f, fs);
                if (i == 0) p.startNewSubPath (xOf (f), yOf (d)); else p.lineTo (xOf (f), yOf (d));
            }
            g.setColour (mc.withAlpha (0.3f)); g.strokePath (p, PathStrokeType (5 * k));
            g.setColour (mc); g.strokePath (p, PathStrokeType (2 * k));
            g.setFont (ed.font (0, 6.6f * k)); g.setColour (col::label);
            for (double f : { 50.0, 100.0, 1000.0, 10000.0 })
                g.drawText (f >= 1000 ? String ((int) (f / 1000)) + "k" : String ((int) f), Rectangle<float> (xOf (f) - 12 * k, r.getBottom() - 12 * k, 24 * k, 9 * k), Justification::centred, false);
            g.setFont (ed.font (2, 6.6f * k).withExtraKerningFactor (0.2f)); g.setColour (col::dim);
            g.drawText (String::fromUTF8 ("RÉPONSE DE LA BANDE  ±3 dB"), Rectangle<float> (r.getX() + 12 * k, r.getY() + 8 * k, 200 * k, 10 * k), Justification::centredLeft, false);
            g.setColour (col::label); g.setFont (ed.font (0, 7.2f * k));
            g.drawFittedText (String::fromUTF8 ("La saturation passe par l'accentuation d'enregistrement : les aigus se compriment avant le grave, comme sur une vraie bande. 15 ips : bosse de tête plus grave et plus marquée, haut plus doux."),
                              Rectangle<float> (556 * k, 196 * k, 180 * k, 56 * k).toNearestInt(), Justification::topLeft, 4);
        }
    };

    class LimitPage : public Page
    {
    public:
        LimitPage (MasterMixEditor& e) : Page (e, MP::mLimit)
        {
            animated = true;
            label (String::fromUTF8 ("!LIMITEUR  ·  LMIX"), { 12, 7, 140, 14 });
            auto& l = ed.proc.lim;
            for (int i = 0; i < lmix::numStyles; ++i)
                chip (lmix::styleName (i), { 120.0f + 66.0f * i, 6, 63, 16 }, [this, i] { return (int) ed.proc.pv ("lim_style") == i; }, [this, i] { ed.proc.setParam ("lim_style", (float) i); });
            const float y = 148, w = 60, h = 86;
            knob (ed.mp ("lim_gain"), "Gain", { 8, y - 6, 72, h + 6 }, db);
            knob (ed.mp ("lim_ceiling"), "Plafond", { 84, y - 6, 72, h + 6 }, [this] (float v) { return String (v, 1) + (ed.proc.pv ("lim_tp") > 0.5f ? " dBTP" : " dB"); });
            knob (MasterMixEditor::subParam (l, "attack"), "Attaque", { 170, y, w, h }, pct);
            knob (MasterMixEditor::subParam (l, "release"), "Retour", { 234, y, w, h }, ms);
            knob (MasterMixEditor::subParam (l, "lookahead"), "Lookahead", { 298, y, w, h }, ms);
            knob (ed.mp ("lim_transient"), "Transitoires", { 362, y, w, h }, pct);
            knob (MasterMixEditor::subParam (l, "enhance"), "Enhance", { 426, y, w, h }, pct);
            knob (MasterMixEditor::subParam (l, "clip"), "Clip", { 490, y, w, h }, pct);
            auto isSub = [this] (const char* id) { auto* p = MasterMixEditor::subParam (ed.proc.lim, id); return p != nullptr && p->getValue() > 0.5f; };
            auto toggleSub = [this] (const char* id) { if (auto* p = MasterMixEditor::subParam (ed.proc.lim, id)) p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f); };
            chip ("True Peak", { 566, 150, 76, 17 }, [this] { return ed.proc.pv ("lim_tp") > 0.5f; }, [this] { ed.toggleParam ("lim_tp"); });
            chip ("Retour Auto", { 646, 150, 76, 17 }, [isSub] { return isSub ("autoRel"); }, [toggleSub] { toggleSub ("autoRel"); });
            auto* os = chip ("OS", { 566, 172, 76, 17 }, [] { return true; }, [this] { ed.showChoiceMenu (MasterMixEditor::subParam (ed.proc.lim, "os"), String::fromUTF8 ("Suréchantillonnage"), col::limit); });
            os->textFn = [this] { auto* p = MasterMixEditor::subParam (ed.proc.lim, "os"); return "OS " + (p ? p->getCurrentValueAsText() : String()); };
            chip ("Multibande", { 646, 172, 76, 17 }, [isSub] { return isSub ("mb"); }, [toggleSub] { toggleSub ("mb"); });
            chip ("Filtre DC", { 566, 194, 76, 17 }, [isSub] { return isSub ("dc"); }, [toggleSub] { toggleSub ("dc"); });
        }
        void paintVisual (Graphics& g, float k) override
        {
            auto r = Rectangle<float> (8 * k, 28 * k, (float) getWidth() - 16 * k, 104 * k);
            paintHistory (g, r, k, ed, { { 3, mc } });
            badge (g, k, r, "GR " + String (ed.proc.lim.grNow.load(), 1) + " dB", ed.font (3, 8.6f * k));
        }
    };

    class IoPage : public Page
    {
    public:
        IoPage (MasterMixEditor& e, bool isIn) : Page (e, isIn ? MP::mIn : MP::mOut), in (isIn)
        {
            animated = true;
            if (in)
            {
                label (String::fromUTF8 ("!ENTRÉE"), { 12, 7, 100, 14 });
                knob (ed.mp ("in_gain"), "Gain", { 470, 50, 100, 120 }, db, {}, true);
                knob (ed.mp ("in_bal"), "Balance", { 600, 50, 100, 120 }, {}, {}, true);
                chip (String::fromUTF8 ("Ø Gauche"), { 470, 190, 100, 18 }, [this] { return ed.proc.pv ("in_invL") > 0.5f; }, [this] { ed.toggleParam ("in_invL"); });
                chip (String::fromUTF8 ("Ø Droite"), { 600, 190, 100, 18 }, [this] { return ed.proc.pv ("in_invR") > 0.5f; }, [this] { ed.toggleParam ("in_invR"); });
            }
            else
            {
                label ("!SORTIE", { 12, 7, 100, 14 });
                knob (ed.mp ("lim_ceiling"), "Plafond", { 470, 50, 100, 120 }, [this] (float v) { return String (v, 1) + (ed.proc.pv ("lim_tp") > 0.5f ? " dBTP" : " dB"); }, col::limit);
                static const char* dn[3] = { "Sans Dither", "16 bits", "24 bits" };
                for (int i = 0; i < 3; ++i)
                    chip (dn[i], { 600, 54.0f + 24.0f * i, 110, 18 }, [this, i] { return (int) ed.proc.pv ("lim_dither") == i; }, [this, i] { ed.proc.setParam ("lim_dither", (float) i); });
                auto isSub = [this] (const char* id) { auto* p = MasterMixEditor::subParam (ed.proc.lim, id); return p != nullptr && p->getValue() > 0.5f; };
                chip ("Noise Shaping", { 600, 134, 110, 18 }, [isSub] { return isSub ("shaping"); },
                      [this] { if (auto* p = MasterMixEditor::subParam (ed.proc.lim, "shaping")) p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f); });
                chip ("True Peak", { 600, 158, 110, 18 }, [this] { return ed.proc.pv ("lim_tp") > 0.5f; }, [this] { ed.toggleParam ("lim_tp"); });
            }
        }
        void paintVisual (Graphics& g, float k) override
        {
            auto r = Rectangle<float> (8 * k, 28 * k, 448 * k, 222 * k);
            paintHistory (g, r, k, ed, {});
            const float* lv = in ? ed.lvIn : ed.lvOut;
            for (int c = 0; c < 2; ++c)
            {
                auto b = Rectangle<float> (r.getRight() - 40 * k + c * 14 * k, r.getY() + 10 * k, 9 * k, r.getHeight() - 20 * k);
                g.setColour (col::track); g.fillRoundedRectangle (b, 2 * k);
                const float v = jlimit (0.0f, 1.0f, (float) ((mm::gainToDb (lv[c] + 1e-9) + 60.0) / 60.0));
                ColourGradient mg (col::green, 0, b.getBottom(), col::red, 0, b.getY(), false); mg.addColour (0.8, col::amber);
                g.setGradientFill (mg); g.fillRoundedRectangle (b.withTrimmedTop (b.getHeight() * (1 - v)), 2 * k);
            }
            g.setFont (ed.font (2, 6.6f * k).withExtraKerningFactor (0.2f)); g.setColour (col::dim);
            g.drawText (in ? String::fromUTF8 ("NIVEAU D'ENTRÉE (AVANT TRAITEMENT)") : String::fromUTF8 ("NIVEAU DE SORTIE"), Rectangle<float> (r.getX() + 10 * k, r.getBottom() - 14 * k, 200 * k, 10 * k), Justification::centredLeft, false);
            if (in)
            {
                g.setFont (ed.font (3, 10 * k)); g.setColour (col::text);
                const double st = ed.proc.loudIn.shortTerm;
                g.drawText (st > -199 ? String (st, 1) + " LUFS" : String::fromUTF8 ("—"), Rectangle<float> (r.getX() + 10 * k, r.getY() + 8 * k, 120 * k, 12 * k), Justification::centredLeft, false);
            }
        }
    private:
        bool in;
    };
}

//==============================================================================
void MasterMixEditor::buildPages()
{
    pages.resize ((size_t) kAnalysis + 1);
    pages[MP::mIn]      = std::make_unique<IoPage> (*this, true);
    pages[MP::mConsole] = std::make_unique<ConsolePage> (*this);
    pages[MP::mEq]      = std::make_unique<EqPage> (*this);
    pages[MP::mComp]    = std::make_unique<CompPage> (*this);
    pages[MP::mMulti]   = std::make_unique<MultiPage> (*this);
    pages[MP::mStereo]  = std::make_unique<StereoPage> (*this);
    pages[MP::mSat]     = std::make_unique<SatPage> (*this);
    pages[MP::mLimit]   = std::make_unique<LimitPage> (*this);
    pages[MP::mOut]     = std::make_unique<IoPage> (*this, false);
    pages[(size_t) kAnalysis] = std::make_unique<AnalysisPage> (*this);
    for (auto& p : pages) addChildComponent (*p);
}
