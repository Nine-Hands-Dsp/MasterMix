#include <complex>
// Vérifications du moteur + captures de l'interface de MasterMix (hors plugin) : tools/render
#include "PluginEditor.h"
#include <random>
using namespace juce;

//------------------------------------------------------------------ matière de test : « mix » stéréo avec des défauts volontaires
// grave large en stéréo, bas médium chargé, charlestons sibilants, peu de marge
struct TestMix
{
    double fs; std::mt19937 rng { 7 }; std::normal_distribution<double> nd { 0.0, 1.0 };
    double t = 0, bassPh = 0, padPh[4] {}, snLp = 0, hatX = 0, hatHp = 0, bLp = 0, mud[2] {}, bassPh2 = 0;
    mm::Biquad mudF[2];
    explicit TestMix (double f) : fs (f) { for (auto& m : mudF) m.peak (300.0, 1.0, 6.0, fs); }
    void next (float& L, float& R)
    {
        const double bpm = 128.0, beat = t * bpm / 60.0, b = std::fmod (beat, 1.0);
        const double kick = std::exp (-b * 8.0) * std::sin (2 * MathConstants<double>::pi * (50.0 * b + 150.0 * (1 - std::exp (-b * 30.0)) / 30.0)) * 0.8;
        const int beatN = (int) std::floor (beat) % 4;
        double sn = 0;
        if (beatN == 1 || beatN == 3) { snLp += 0.35 * (nd (rng) - snLp); sn = (snLp * 0.9 + std::sin (2 * MathConstants<double>::pi * 200 * b) * 0.4) * std::exp (-b * 12.0) * 0.6; }
        const double h16 = std::fmod (beat * 4.0, 1.0);
        const double w = nd (rng), hp = w - hatX; hatX = w; hatHp = 0.3 * hatHp + 0.7 * hp;
        const double hat = hatHp * std::exp (-h16 * 25.0) * ((int) std::floor (beat * 4.0) % 4 == 2 ? 0.45 : 0.12);
        static const double notes[4] = { 41.2, 55.0, 49.0, 36.7 };
        const double nf = notes[(int) std::floor (beat / 4.0) % 4];
        bassPh += nf / fs; bassPh -= std::floor (bassPh);
        bassPh2 += nf * 1.006 / fs; bassPh2 -= std::floor (bassPh2);
        bLp += 0.06 * ((2.0 * bassPh - 1.0) - bLp);
        const double bassL = bLp * 0.5, bassR = (2.0 * bassPh2 - 1.0) * 0.25;              // basse désaccordée entre L et R : grave large
        double pad = 0; static const double pf[4] = { 196.0, 246.9, 293.7, 392.0 };
        for (int k = 0; k < 4; ++k) { padPh[k] += pf[k] / fs; pad += std::sin (2 * MathConstants<double>::pi * padPh[k]) * 0.07; }
        const double m = kick + sn;
        double l = m + bassL + pad * 1.2 + hat, r = m + bassR + pad * 0.8 + hat * 0.8;
        l = mudF[0].tick (l); r = mudF[1].tick (r);                                       // bas médium boueux
        L = (float) (l * 0.55); R = (float) (r * 0.55);
        t += 1.0 / fs;
    }
};

static void run (MasterMixProcessor& p, TestMix& tm, double seconds, int B = 512, std::vector<float>* outL = nullptr)
{
    AudioBuffer<float> buf (2, B); MidiBuffer midi;
    const int blocks = (int) (seconds * tm.fs / B);
    for (int k = 0; k < blocks; ++k)
    {
        for (int i = 0; i < B; ++i) { float l, r; tm.next (l, r); buf.setSample (0, i, l); buf.setSample (1, i, r); }
        p.processBlock (buf, midi);
        if (outL) for (int i = 0; i < B; ++i) outL->push_back (buf.getSample (0, i));
        if ((k & 63) == 0) MessageManager::getInstance()->runDispatchLoopUntil (1);
    }
}

static void waitAnalysis (MasterMixProcessor& p)
{
    for (int i = 0; i < 400 && ! p.pollAnalysis(); ++i) MessageManager::getInstance()->runDispatchLoopUntil (20);
}

static void printSuggestions (MasterMixProcessor& p)
{
    const auto& r = p.analyzer.report;
    std::printf ("  rapport : %.1f s  I %.1f LUFS  TP %.1f  PLR %.1f  LRA %.1f  pente %.1f dB/oct  trans %.1f dB  corrGrave %.2f  sideGrave %.1f dB  sib %.1f  clip %d  limGR %.1f  perteGrave %.1f\n",
                 r.seconds, r.integrated, r.tp, r.plr, r.lra, r.slope, r.transient, r.lowCorr, r.lowSideDb, r.sibilance, r.clipped, r.limGrAvg, r.lowLossDb);
    std::printf ("  zones :"); for (int z = 0; z < mm::MixReport::kZones; ++z) std::printf (" %+.1f", r.zoneDev[(size_t) z]); std::printf ("\n");
    for (auto& s : p.suggestions)
        std::printf ("   [%d] %s\n       %s\n", s.severity, s.title.toRawUTF8(), s.detail.toRawUTF8());
}

// précision du plan de volume : sonie annoncée par l'assistant et sonie réellement obtenue après « Tout appliquer »
static void planCheck (const char* name, double fs, std::function<void (float&, float&)> shape)
{
    MasterMixProcessor q;
    q.prepareToPlay (fs, 512);
    MessageManager::getInstance()->runDispatchLoopUntil (100);
    auto feed = [&] (TestMix& tm, double seconds)
    {
        AudioBuffer<float> buf (2, 512); MidiBuffer midi;
        for (int k = 0; k < (int) (seconds * fs / 512); ++k)
        {
            for (int i = 0; i < 512; ++i) { float l, r; tm.next (l, r); shape (l, r); buf.setSample (0, i, l); buf.setSample (1, i, r); }
            q.processBlock (buf, midi);
            if ((k & 63) == 0) MessageManager::getInstance()->runDispatchLoopUntil (1);
        }
    };
    TestMix tm (fs);
    q.startAnalysis (false); feed (tm, 30.0); q.finishAnalysis(); waitAnalysis (q);
    const double inI = q.analyzer.report.integrated, inPlr = q.analyzer.report.plr;
    q.applyAll();
    MessageManager::getInstance()->runDispatchLoopUntil (300);
    const double pred = q.predictChainDb();
    TestMix t2 (fs); feed (t2, 4.0);
    q.resetMeters = true; q.startAnalysis (true); feed (t2, 30.0); q.finishAnalysis(); waitAnalysis (q);
    const auto& r = q.analyzer.report;
    std::printf ("  %-26s mix %.1f LUFS (PLR %.1f)  plan %.1f LUFS  master %.1f LUFS  écart %+.1f dB  PLR %.1f  limiteur %.1f dB  style %s\n",
                 name, inI, inPlr, q.targetLufs, r.integrated, r.integrated - q.targetLufs, r.plr, r.limGrAvg, lmix::styleName ((int) q.pv ("lim_style")));
    juce::ignoreUnused (pred);
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const String outDir = argc > 1 ? argv[1] : "/tmp/mastermix";
    File (outDir).createDirectory();
    const double fs = 48000.0;
    MasterMixProcessor p;
    p.prepareToPlay (fs, 512);
    MessageManager::getInstance()->runDispatchLoopUntil (200);

    //------------------------------------------------------------------ 0. charge processeur (argument « bench ») : temps de calcul par configuration
    if (argc > 2 && String (argv[2]) == "bench")
    {
        const int B = 512, NB = (int) (22.0 * fs / B);
        AudioBuffer<float> src (2, B * NB);
        { TestMix tm (fs); for (int i = 0; i < B * NB; ++i) { float l, r; tm.next (l, r); src.setSample (0, i, l); src.setSample (1, i, r); } }
        auto bench = [&] (const char* what)
        {
            MessageManager::getInstance()->runDispatchLoopUntil (300);
            AudioBuffer<float> buf (2, B); MidiBuffer midi;
            double ms = 0;
            for (int k = 0; k < NB; ++k)
            {
                buf.copyFrom (0, 0, src, 0, k * B, B); buf.copyFrom (1, 0, src, 1, k * B, B);
                const double t0 = Time::getMillisecondCounterHiRes();
                p.processBlock (buf, midi);
                if (k * B >= 2 * (int) fs) ms += Time::getMillisecondCounterHiRes() - t0;
                if ((k & 63) == 0) MessageManager::getInstance()->runDispatchLoopUntil (1);
            }
            std::printf ("  %-44s %6.2f %% d'un coeur\n", what, ms / 200.0);
        };
        std::printf ("CHARGE PROCESSEUR (48 kHz, blocs de 512)\n");
        p.loadFactoryPreset (0); bench ("neutre (reglages d'usine)");
        p.setParam ("con_on", 0); p.setParam ("comp_on", 0); p.setParam ("lim_on", 0); p.setParam ("st_on", 0); p.setParam ("eq_on", 0);
        bench ("tous modules coupes");
        p.setParam ("con_on", 1); bench ("+ console"); p.setParam ("con_on", 0);
        p.setParam ("eq_on", 1); bench ("+ EQ (phase lineaire)"); p.setParam ("eq_on", 0);
        p.setParam ("comp_on", 1); bench ("+ comp (opto + transfo)"); p.setParam ("comp_on", 0);
        p.setParam ("mb_on", 1); bench ("+ multibande"); p.setParam ("mb_on", 0);
        p.setParam ("sat_on", 1); bench ("+ bande"); p.setParam ("sat_on", 0);
        p.setParam ("lim_on", 1); bench ("+ limiteur 4x");
        p.setSubParam (p.lim, "os", 3.0f); bench ("+ limiteur 8x"); p.setParam ("lim_on", 0);
        p.setParam ("con_on", 1); p.setParam ("comp_on", 1); p.setParam ("lim_on", 1); p.setParam ("st_on", 1); p.setParam ("eq_on", 1); p.setParam ("mb_on", 1); p.setParam ("sat_on", 1);
        p.setParam ("vca_on", 1); p.setParam ("comp_type", 1);
        bench ("tout actif (Vari-Mu, VCA, bande, 8x)");
        return 0;
    }

    if (argc > 2 && String (argv[2]) == "plan")
    {
        std::printf ("PLAN DE VOLUME (sonie annoncée / obtenue)\n");
        planCheck ("mix de test (percussif)", fs, [] (float&, float&) {});
        planCheck ("même mix, 8 dB plus bas", fs, [] (float& l, float& r) { l *= 0.4f; r *= 0.4f; });
        planCheck ("mix dense (déjà compressé)", fs, [] (float& l, float& r) { l = 0.5f * std::tanh (3.0f * l); r = 0.5f * std::tanh (3.0f * r); });
        planCheck ("mix très dense", fs, [] (float& l, float& r) { l = 0.35f * std::tanh (8.0f * l); r = 0.35f * std::tanh (8.0f * r); });
        planCheck ("mix de test, 96 kHz", 96000.0, [] (float&, float&) {});
        return 0;
    }

    //------------------------------------------------------------------ 0 bis. sûreté du moteur (argument « safe »)
    //------------------------------------------------------------------ argument « meter » : justesse des mesures et tenue du plafond
    if (argc > 2 && String (argv[2]) == "meter")
    {
        std::printf ("MESURES ET PLAFOND\n");
        auto pump = [] (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        const double PI2 = 2.0 * MathConstants<double>::pi;
        auto integ = [] (MasterMixProcessor& q) { uint32_t h[lmix::Loudness::kBins]; lmix::Loudness::snapshot (q.loudOut.hist, h); return lmix::Loudness::integrated (h); };
        auto lraOf = [] (MasterMixProcessor& q) { uint32_t h[lmix::Loudness::kBins]; lmix::Loudness::snapshot (q.loudOut.histS, h); return lmix::Loudness::range (h); };
        auto neutral = [&] (MasterMixProcessor& q, double rate) { q.prepareToPlay (rate, 512); pump (100); for (auto* id : { "con_on", "eq_on", "comp_on", "mb_on", "st_on", "sat_on", "lim_on" }) q.setParam (id, 0); pump (300); };
        auto sine = [&] (MasterMixProcessor& q, double rate, double f, double db, double sec, double phase = 0.0)
        {
            AudioBuffer<float> b (2, 512); MidiBuffer midi; static int64 ph = 0; const double a = std::pow (10.0, db / 20.0), w = PI2 * f / rate;
            for (int k = 0; k < (int) (sec * rate / 512); ++k)
            {
                for (int i = 0; i < 512; ++i, ++ph) { const float v = (float) (a * std::sin (w * (double) ph + phase)); b.setSample (0, i, v); b.setSample (1, i, v); }
                q.processBlock (b, midi); if ((k & 63) == 0) pump (1);
            }
        };
        // crête vraie indépendante : sinus cardinal fenêtré, 8 points entre deux échantillons
        auto truePeak = [] (const std::vector<float>& x)
        {
            const int T = 32; double mx = 0; std::vector<double> k ((size_t) (8 * 2 * T));
            for (int ph = 0; ph < 8; ++ph) for (int j = 0; j < 2 * T; ++j)
            {
                const double t = (double) (j - T + 1) - ph / 8.0, w = 0.5 + 0.5 * std::cos (MathConstants<double>::pi * t / T);
                k[(size_t) (ph * 2 * T + j)] = (std::abs (t) < 1e-9 ? 1.0 : std::sin (MathConstants<double>::pi * t) / (MathConstants<double>::pi * t)) * (std::abs (t) < T ? w : 0.0);
            }
            for (size_t i = (size_t) T; i + (size_t) T < x.size(); ++i)
                for (int ph = 0; ph < 8; ++ph) { double s = 0; const double* kk = &k[(size_t) (ph * 2 * T)]; for (int j = 0; j < 2 * T; ++j) s += kk[j] * x[i - (size_t) T + 1 + (size_t) j]; mx = std::max (mx, std::abs (s)); }
            return 20.0 * std::log10 (mx + 1e-12);
        };
        { MasterMixProcessor q; neutral (q, fs); q.resetMeters = true; sine (q, fs, 997.0, -23.0, 30.0);
          std::printf ("  sinus 997 Hz -23 dBFS : integre %.2f LUFS (attendu -23.0), momentane %.2f, court terme %.2f\n", integ (q), q.momentary.load(), q.shortTerm.load()); }
        { MasterMixProcessor q; neutral (q, fs); q.resetMeters = true; sine (q, fs, 997.0, -36.0, 10.0); sine (q, fs, 997.0, -23.0, 60.0); sine (q, fs, 997.0, -36.0, 10.0);
          std::printf ("  porte relative (-36 / -23 / -36 dBFS) : integre %.2f LUFS (attendu -23.0)\n", integ (q)); }
        { MasterMixProcessor q; neutral (q, fs); q.resetMeters = true; sine (q, fs, 997.0, -20.0, 20.0); sine (q, fs, 997.0, -30.0, 20.0);
          std::printf ("  LRA (-20 puis -30 dBFS) : %.1f LU (attendu 10)\n", lraOf (q)); }
        for (double rate : { 44100.0, 48000.0, 96000.0 })
        { MasterMixProcessor q; neutral (q, rate); q.resetMeters = true; sine (q, rate, rate / 4.0, 0.0, 3.0, MathConstants<double>::pi / 4.0);
          std::printf ("  true peak, sinus fs/4 dephase de 45 deg a %.1f kHz : %.2f dBTP (attendu 0.0, crete echantillon -3.01)\n", rate / 1000.0, mm::gainToDb (q.truePeakMax.load() + 1e-12)); }
        // tenue du plafond : mix pousse de 9 dB dans le limiteur, tous styles
        for (double rate : { 44100.0, 48000.0, 96000.0 })
            for (int st = 0; st < lmix::numStyles; ++st)
            {
                if (rate != 48000.0 && st != (int) lmix::modern && st != 0) continue;
                for (int dith = 0; dith < (rate == 48000.0 ? 2 : 1); ++dith)
                {
                    MasterMixProcessor q; q.prepareToPlay (rate, 512); pump (100);
                    q.setParam ("lim_style", (float) st); q.setParam ("lim_gain", 9.0f); q.setParam ("lim_dither", (float) dith); pump (300);
                    TestMix tm (rate); std::vector<float> o; run (q, tm, 3.0); q.resetMeters = true; run (q, tm, 14.0, 512, &o);
                    std::printf ("  plafond -1 dBTP, %s, %.1f kHz%s : crete vraie %.2f dBTP (mesure du plugin %.2f), integre %.1f LUFS\n", lmix::styleName (st), rate / 1000.0,
                                 dith ? ", dither 16 bits" : "", truePeak (o), mm::gainToDb (q.truePeakMax.load() + 1e-12), integ (q));
                }
            }
        // dither après la garde : la sortie est sur la grille 16 bits, plafond tenu
        {
            MasterMixProcessor q; q.prepareToPlay (fs, 512); pump (100);
            q.setParam ("lim_gain", 9.0f); q.setParam ("lim_dither", 1.0f); pump (300);
            TestMix tm (fs); std::vector<float> o; run (q, tm, 3.0); run (q, tm, 6.0, 512, &o);
            int off = 0; double mx = 0; for (float v : o) { const double g = (double) v * 32768.0; if (std::abs (g - std::round (g)) > 1e-3) ++off; mx = std::max (mx, (double) std::abs (v)); }
            std::printf ("  dither 16 bits : %d echantillons hors de la grille 16 bits sur %d, crete %.2f dBFS\n", off, (int) o.size(), 20.0 * std::log10 (mx));
        }
        // écoute au niveau des plateformes : baisse à l'écoute, rien à l'export
        {
            MasterMixProcessor q; q.prepareToPlay (fs, 512); pump (100); q.setParam ("lim_gain", 9.0f); pump (300);
            auto rmsDb = [] (const std::vector<float>& v) { double e = 0; for (float x : v) e += (double) x * x; return 10.0 * std::log10 (e / (double) v.size() + 1e-20); };
            TestMix tm (fs); std::vector<float> a, b, c; run (q, tm, 3.0); q.resetMeters = true; run (q, tm, 12.0, 512, &a);
            const double I = integ (q);
            q.normListen = true; run (q, tm, 3.0); run (q, tm, 12.0, 512, &b);
            q.setNonRealtime (true); run (q, tm, 3.0); run (q, tm, 12.0, 512, &c); q.setNonRealtime (false);
            std::printf ("  ecoute plateforme (cible -14) : master %.1f LUFS, baisse annoncee %.1f dB, mesuree %.1f dB a l'ecoute, %.1f dB a l'export\n", I, q.normDb.load(), rmsDb (b) - rmsDb (a), rmsDb (c) - rmsDb (a));
        }
        return 0;
    }

    //------------------------------------------------------------------ argument « assist » : ce que dit l'assistant, dosage, bilan
    if (argc > 2 && String (argv[2]) == "assist")
    {
        auto pump = [] (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        auto analyse = [&] (MasterMixProcessor& q, TestMix& tm, bool out)
        {
            q.startAnalysis (out); run (q, tm, 50.0); q.finishAnalysis();
            for (int i = 0; i < 400 && ! q.pollAnalysis(); ++i) pump (25);
        };
        auto list = [] (MasterMixProcessor& q)
        {
            for (auto& x : q.suggestions)
                std::printf ("   [%d] %-9s %s%s%s  (%d car.)\n", x.severity, x.changes.empty() ? "-" : mm::areaName (x), x.title.toRawUTF8(), x.applied ? "  [appliquee]" : "", x.manual ? "  [oreille]" : "", x.detail.length());
        };
        for (int dose : { 100, 50 })
        {
            MasterMixProcessor q; q.prepareToPlay (fs, 512); pump (200);
            TestMix tm (fs); run (q, tm, 2.0);
            analyse (q, tm, false);
            auto shot = [&] (const char* name, int clickCard)
            {
                std::unique_ptr<MasterMixEditor> ed (dynamic_cast<MasterMixEditor*> (q.createEditor()));
                ed->setSize (1600, 900); ed->selectModule ((int) MasterMixEditor::kAnalysis);
                for (int k = 0; k < 6; ++k) ed->timerCallback();
                if (clickCard >= 0)
                {
                    // clic au milieu de la carte voulue : la page est le composant le plus profond sous ce point
                    const juce::Point<int> at (1000, 250 + clickCard * 116);
                    std::function<Component* (Component*, juce::Point<int>)> deep = [&] (Component* c, juce::Point<int> pt) -> Component*
                    {
                        for (int i = c->getNumChildComponents(); --i >= 0;)
                        { auto* ch = c->getChildComponent (i); if (ch->isVisible() && ch->getBounds().contains (pt) && String (typeid (*ch).name()).contains ("Page")) return deep (ch, pt - ch->getPosition()); }
                        return c;
                    };
                    if (auto* pg = deep (ed.get(), at))
                    {
                        const auto pos = pg->getLocalPoint (ed.get(), at.toFloat());
                        std::printf ("   clic sur %s (%d x %d) en %.0f, %.0f\n", typeid (*pg).name(), pg->getWidth(), pg->getHeight(), pos.x, pos.y);
                        pg->mouseDown (MouseEvent (Desktop::getInstance().getMainMouseSource(), pos, ModifierKeys(), 0, 0, 0, 0, 0, pg, pg, Time::getCurrentTime(), pos, Time::getCurrentTime(), 1, false));
                    }
                }
                for (int k = 0; k < 4; ++k) ed->timerCallback();
                auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
                File f (outDir + "/" + name); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (img, os);
            };
            if (dose == 100) { shot ("assist_mix.png", -1); shot ("assist_mix_open.png", 2); }
            std::printf ("ANALYSE DU MIX (dosage %d %%)\n", dose); if (dose == 100) { list (q); for (auto& x : q.suggestions) if (x.origin == 5) std::printf ("   > %s\n", x.detail.toRawUTF8()); }
            q.dosage = dose; q.applyAll(); pump (300);
            for (int b = 0; b < qmix::kNumBands; ++b) { const auto v = q.eq.bandValues (b); if (v.used) std::printf ("   EQ %d : %.0f Hz %+.2f dB\n", b, v.freq, v.gain); }
            std::printf ("   tilt %+.2f, air %+.2f, largeur %.0f, makeup Vari-Mu %.2f, seuil %.1f, gain limiteur %.2f\n", q.pv ("tone_tilt"), q.pv ("tone_air"), q.pv ("st_width"), q.pv ("vmu_makeup"), q.pv ("vmu_thresh"), q.pv ("lim_gain"));
            TestMix tm2 (fs); run (q, tm2, 3.0);
            analyse (q, tm2, true);
            std::printf ("CONTROLE DU MASTER (dosage %d %%)\n", dose); list (q);
            if (dose == 100) shot ("assist_master.png", -1);
            for (auto& b : q.bilan) std::printf ("   bilan : %-28s %s -> %s  verdict %d\n", b.title.toRawUTF8(), b.before.toRawUTF8(), b.after.toRawUTF8(), b.verdict);
            for (auto& x : q.suggestions) if (x.origin == 4) std::printf ("   > %s\n", x.detail.toRawUTF8());
        }
        return 0;
    }

    //------------------------------------------------------------------ argument « state » : un projet enregistré se rouvre avec le même son
    if (argc > 3 && String (argv[2]) == "state")
    {
        auto pump = [] (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        const String what (argv[3]);
        const bool save = what != "load";
        const File stFile (outDir + "/etat.bin"), audio (outDir + (what == "load" ? String ("/rendu_new.f32") : "/rendu_" + what + ".f32"));
        MasterMixProcessor q; q.prepareToPlay (fs, 512); pump (200);
        if (save)
        {
            TestMix tm (fs); run (q, tm, 2.0);
            q.startAnalysis (false); run (q, tm, 50.0); q.finishAnalysis();
            for (int i = 0; i < 400 && ! q.pollAnalysis(); ++i) pump (25);
            q.applyAll(); pump (300);
            // variantes de la bande dynamique posée par l'assistant : seuil automatique (tel quel), seuil fixe à -32 dB, dynamique coupée
            for (int k = 0; k < qmix::kNumBands; ++k)
            {
                const auto v = q.eq.bandValues (k);
                if (! v.used || ! v.dyn || std::abs (v.range) < 0.01f) continue;
                if (what == "fixe") { q.eq.setBandParam (k, "dynauto", 1.0f); q.eq.setBandParam (k, "thresh", (float) qmix::threshPosFromDb (-32.0)); }
                if (what == "sans") q.eq.setBandParam (k, "dyn", 0.0f);
            }
            pump (300);
            MemoryBlock mb; q.getStateInformation (mb); stFile.replaceWithData (mb.getData(), mb.getSize());
        }
        else
        {
            MemoryBlock mb; stFile.loadFileAsData (mb); q.setStateInformation (mb.getData(), (int) mb.getSize()); pump (500);
        }
        for (int k = 0; k < qmix::kNumBands; ++k) { const auto v = q.eq.bandValues (k); if (v.used) std::printf ("   EQ %d : forme %d  %.0f Hz  %+.2f dB  Q %.3f  pente %.2f  dyn %d  seuil %.2f  plage %.2f\n", k, v.type, v.freq, v.gain, v.q, (double) v.slope, (int) v.dyn, (double) v.thresh, (double) v.range); }
        std::printf ("   console %d, eq %d, comp %d, limiteur %d, gain limiteur %.2f, latence %d\n", (int) q.pv ("con_on"), (int) q.pv ("eq_on"), (int) q.pv ("comp_on"), (int) q.pv ("lim_on"), q.pv ("lim_gain"), q.getLatencySamples());
        TestMix tm2 (fs); std::vector<float> o; run (q, tm2, 4.0); run (q, tm2, 20.0, 512, &o);
        audio.replaceWithData (o.data(), o.size() * sizeof (float));
        std::printf ("   %d echantillons ecrits\n", (int) o.size());
        return 0;
    }

    if (argc > 2 && String (argv[2]) == "safe")
    {
        std::printf ("SÛRETÉ DU MOTEUR\n");
        auto pump = [] (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        const double w1 = 2.0 * MathConstants<double>::pi * 997.0 / fs, w2 = 2.0 * MathConstants<double>::pi * 61.0 / fs;
        int64 ph = 0;
        auto sineBlock = [&] (AudioBuffer<float>& b) { for (int i = 0; i < b.getNumSamples(); ++i, ++ph) { const float v = (float) (0.2 * std::sin (w1 * ph) + 0.2 * std::sin (w2 * ph)); b.setSample (0, i, v); b.setSample (1, i, v * 0.8f); } };
        // 1. tout coupé : la sortie est l'entrée retardée, au bit près
        {
            MasterMixProcessor q; q.prepareToPlay (fs, 512); pump (100);
            for (auto* id : { "con_on", "eq_on", "comp_on", "mb_on", "st_on", "sat_on", "lim_on" }) q.setParam (id, 0);
            pump (300);
            std::vector<float> in, out; AudioBuffer<float> b (2, 512); MidiBuffer midi;
            for (int k = 0; k < 800; ++k) { sineBlock (b); for (int i = 0; i < 512; ++i) in.push_back (b.getSample (0, i)); q.processBlock (b, midi); for (int i = 0; i < 512; ++i) out.push_back (b.getSample (0, i)); if ((k & 31) == 0) pump (1); }
            const int lat = q.getLatencySamples(); double mx = 0; int diff = 0;
            for (size_t i = in.size() / 2; i < in.size(); ++i) { const double d = std::abs ((double) out[i] - (double) in[i - (size_t) lat]); mx = jmax (mx, d); diff += d != 0.0 ? 1 : 0; }
            std::printf ("  tous modules coupés : %d échantillons différents de l'entrée retardée (écart maximal %.1f dBFS) %s\n", diff, mm::gainToDb (mx + 1e-30), diff == 0 ? "OK, au bit près" : "ÉCART");
        }
        // 2. coupure / remise en route des modules : aucun clic (saut maximal entre deux échantillons, comparé au régime établi)
        {
            MasterMixProcessor q; q.prepareToPlay (fs, 512); pump (100);
            q.setParam ("lim_on", 0); q.setParam ("sat_on", 1); q.setParam ("mb_on", 1); q.setParam ("vca_on", 1); pump (300);
            AudioBuffer<float> b (2, 512); MidiBuffer midi; ph = 0;
            float prev = 0, prev2 = 0; double worst = 0, steady = 0;
            auto runBlocks = [&] (int nb, double& acc)
            {
                for (int k = 0; k < nb; ++k)
                {
                    sineBlock (b); q.processBlock (b, midi);
                    for (int i = 0; i < 512; ++i) { const float v = b.getSample (0, i); acc = jmax (acc, (double) std::abs (v - 2.0f * prev + prev2)); prev2 = prev; prev = v; }
                    if ((k & 15) == 0) pump (1);
                }
            };
            double dump = 0; runBlocks (400, dump); runBlocks (200, steady);
            const char* ids[] = { "con_on", "comp_on", "mb_on", "sat_on", "eq_on", "st_on" };
            for (int rep = 0; rep < 3; ++rep)
                for (auto* id : ids)
                {
                    const int wait = rep == 0 ? 300 : rep == 1 ? 30 : 7;      // coupure longue (moteur arrêté), courte, très courte
                    double w0 = 0, w1b = 0;
                    q.setParam (id, 0); pump (40); runBlocks (wait, w0);
                    q.setParam (id, 1); pump (40); runBlocks (wait, w1b);
                    if (std::getenv ("MM_DBG")) std::printf ("     %s  %3d blocs : coupure %.1f dB, remise en route %.1f dB\n", id, wait, mm::gainToDb (w0 + 1e-30), mm::gainToDb (w1b + 1e-30));
                    worst = jmax (worst, w0, w1b);
                }
            std::printf ("  coupure / remise en route (6 modules, 3 durées) : courbure maximale %.1f dB, régime établi %.1f dB %s\n",
                         mm::gainToDb (worst + 1e-30), mm::gainToDb (steady + 1e-30), worst < steady * 4.0 ? "OK, aucun clic" : "CLIC");
        }
        // 3. export hors temps réel : les écoutes de contrôle ne passent pas dans le fichier
        {
            auto render = [&] (bool offline, bool listen)
            {
                MasterMixProcessor q; q.prepareToPlay (fs, 512); pump (100);
                if (listen) { q.setParam ("mon_listen", 1); q.setParam ("mon_match", 1); q.setParam ("mon_delta", 1); q.soloModule = MasterMixProcessor::mEq; q.codecMode = 1; }
                q.setNonRealtime (offline); pump (200);
                TestMix tm (fs); std::vector<float> y; AudioBuffer<float> b (2, 512); MidiBuffer midi;
                for (int k = 0; k < 600; ++k) { for (int i = 0; i < 512; ++i) { float l, r; tm.next (l, r); b.setSample (0, i, l * 0.5f); b.setSample (1, i, r * 0.5f); } q.processBlock (b, midi); for (int i = 0; i < 512; ++i) { y.push_back (b.getSample (0, i)); y.push_back (b.getSample (1, i)); } if ((k & 31) == 0) pump (1); }
                return y;
            };
            const auto ref = render (true, false), off = render (true, true), live = render (false, true);
            double dOff = 0, dLive = 0;
            for (size_t i = ref.size() / 2; i < ref.size(); ++i) { dOff = jmax (dOff, (double) std::abs (ref[i] - off[i])); dLive = jmax (dLive, (double) std::abs (ref[i] - live[i])); }
            std::printf ("  export avec Mono + Niveau égal + Delta + Solo + Codec restés allumés : écart avec l'export propre %.1f dBFS %s (en lecture, ces écoutes changent bien le son : %.1f dBFS)\n",
                         mm::gainToDb (dOff + 1e-30), dOff < 1.0e-6 ? "OK, identique" : "ÉCART", mm::gainToDb (dLive + 1e-30));
        }
        // 4. annulation : Power et les écoutes restent en place ; ouverture d'un projet : écoutes au neutre
        {
            MasterMixProcessor q; q.prepareToPlay (fs, 512); pump (100);
            q.pushHistory ("test"); q.setParam ("mon_match", 1); q.setParam ("mon_listen", 1); q.setParam ("in_gain", -3.0f); pump (50);
            q.undo(); pump (50);
            std::printf ("  annulation : gain d'entrée %.1f (attendu 0.0), niveau égal %d, écoute mono %d (attendus 1, 1)\n", q.pv ("in_gain"), (int) q.pv ("mon_match"), (int) q.pv ("mon_listen"));
            q.setParam ("power", 0); MemoryBlock mb; q.getStateInformation (mb);
            MasterMixProcessor q2; q2.prepareToPlay (fs, 512); q2.setStateInformation (mb.getData(), (int) mb.getSize()); pump (50);
            std::printf ("  ouverture du projet : Power %d (attendu 0, comme enregistré), niveau égal %d, écoute mono %d (attendus 0, 0)\n", (int) q2.pv ("power"), (int) q2.pv ("mon_match"), (int) q2.pv ("mon_listen"));
        }
        // 5. référence à 44,1 kHz dans un projet à 48 kHz : sonie et haut du spectre conservés ; elle revient avec le projet
        {
            File wav ("/tmp/mm_ref441.wav"); wav.deleteFile();
            {
                WavAudioFormat fmt;
                std::unique_ptr<AudioFormatWriter> w (fmt.createWriterFor (new FileOutputStream (wav), 44100.0, 2, 24, {}, 0));
                const int N = 44100 * 14; AudioBuffer<float> b (2, N);
                for (int i = 0; i < N; ++i) { const float v = (float) (0.1 * std::sin (2.0 * MathConstants<double>::pi * 1000.0 * i / 44100.0) + 0.1 * std::sin (2.0 * MathConstants<double>::pi * 15000.0 * i / 44100.0)); b.setSample (0, i, v); b.setSample (1, i, v); }
                w->writeFromAudioSampleBuffer (b, 0, N);
            }
            MasterMixProcessor q; q.prepareToPlay (fs, 512); pump (100);
            String err; const bool ok = q.loadReference (wav, err);
            for (int i = 0; i < 800 && ! q.refAnalysed.load(); ++i) pump (20);
            q.setParam ("mon_ref", 1); pump (50);
            AudioBuffer<float> b (2, 512); MidiBuffer midi; std::vector<float> y;
            for (int k = 0; k < 300; ++k) { b.clear(); q.processBlock (b, midi); if (k > 100) for (int i = 0; i < 512; ++i) y.push_back (b.getSample (0, i)); }
            auto tone = [&] (double f) { std::complex<double> X = 0; for (size_t i = 0; i < y.size(); ++i) X += (double) y[i] * std::polar (1.0, -2.0 * MathConstants<double>::pi * f * (double) i / fs); return mm::gainToDb (2.0 * std::abs (X) / (double) y.size() + 1e-30); };
            std::printf ("  référence 44,1 kHz dans un projet 48 kHz : chargée %d, analysée %d, 1 kHz %.2f dB, 15 kHz %.2f dB (attendus -20.00 et -20.00)\n", (int) ok, (int) q.refAnalysed.load(), tone (1000.0), tone (15000.0));
            MemoryBlock mb; q.getStateInformation (mb);
            MasterMixProcessor q2; q2.prepareToPlay (fs, 512); q2.setStateInformation (mb.getData(), (int) mb.getSize());
            for (int i = 0; i < 800 && ! q2.refAnalysed.load(); ++i) pump (20);
            std::printf ("  référence après réouverture du projet : %s, analysée %d, écoute référence %d (attendu 0)\n", q2.referenceName().toRawUTF8(), (int) q2.refAnalysed.load(), (int) q2.pv ("mon_ref"));
        }
        // 6. analyse : bruit rose = spectre plat, à 48 et 96 kHz
        for (double f2 : { 48000.0, 96000.0 })
        {
            MasterMixProcessor q; q.prepareToPlay (f2, 512); pump (100);
            std::mt19937 rng (3); std::normal_distribution<double> nd (0.0, 1.0);
            double st[2][7] {};
            auto pink = [&] (int c) { const double w = nd (rng); double* b = st[c];
                b[0] = 0.99886 * b[0] + w * 0.0555179; b[1] = 0.99332 * b[1] + w * 0.0750759; b[2] = 0.96900 * b[2] + w * 0.1538520; b[3] = 0.86650 * b[3] + w * 0.3104856;
                b[4] = 0.55000 * b[4] + w * 0.5329522; b[5] = -0.7616 * b[5] - w * 0.0168980; const double o = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362; b[6] = w * 0.115926; return o * 0.03; };
            q.startAnalysis (false);
            AudioBuffer<float> b (2, 512); MidiBuffer midi;
            for (int k = 0; k < (int) (40.0 * f2 / 512); ++k) { for (int i = 0; i < 512; ++i) { b.setSample (0, i, (float) pink (0)); b.setSample (1, i, (float) pink (1)); } q.processBlock (b, midi); if ((k & 63) == 0) pump (1); }
            q.finishAnalysis(); waitAnalysis (q);
            const auto& r = q.analyzer.report;
            std::printf ("  bruit rose à %.0f kHz : pente %+.2f dB/oct, zones", f2 / 1000.0, r.slope);
            for (int z = 0; z < mm::MixReport::kZones; ++z) std::printf (" %+.1f", r.zoneDev[(size_t) z]);
            std::printf (", perte en mono %.1f dB, balance %+.1f dB\n", r.monoLossDb, r.balanceDb);
        }
        return 0;
    }

    //------------------------------------------------------------------ 0 ter. outils de livraison (argument « pro »)
    if (argc > 2 && String (argv[2]) == "pro")
    {
        std::printf ("OUTILS DE LIVRAISON\n");
        auto pump = [] (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        // matière : le mix de test, et une « référence » = le même mix avec une autre couleur (grave +4 dB, 3 kHz +3 dB, air -3 dB)
        auto feed = [&] (MasterMixProcessor& q, TestMix& tm, double seconds)
        {
            AudioBuffer<float> buf (2, 512); MidiBuffer midi;
            for (int k = 0; k < (int) (seconds * fs / 512); ++k)
            {
                for (int i = 0; i < 512; ++i) { float l, r; tm.next (l, r); buf.setSample (0, i, l * 0.5f); buf.setSample (1, i, r * 0.5f); }
                q.processBlock (buf, midi);
                if ((k & 63) == 0) pump (1);
            }
        };
        File wav ("/tmp/mm_ref_match.wav"); wav.deleteFile();
        {
            WavAudioFormat fmt;
            std::unique_ptr<AudioFormatWriter> w (fmt.createWriterFor (new FileOutputStream (wav), fs, 2, 24, {}, 0));
            const int N = (int) fs * 40; AudioBuffer<float> b (2, N); TestMix tm (fs);
            mm::Biquad f1[2], f2[2], f3[2];
            for (int c = 0; c < 2; ++c) { f1[c].lowShelf (120.0, 0.7, 4.0, fs); f2[c].peak (3000.0, 1.0, 3.0, fs); f3[c].highShelf (9000.0, 0.7, -3.0, fs); }
            for (int i = 0; i < N; ++i) { float l, r; tm.next (l, r); b.setSample (0, i, (float) f3[0].tick (f2[0].tick (f1[0].tick (l * 0.4)))); b.setSample (1, i, (float) f3[1].tick (f2[1].tick (f1[1].tick (r * 0.4)))); }
            w->writeFromAudioSampleBuffer (b, 0, N);
        }
        MasterMixProcessor q; q.prepareToPlay (fs, 512); pump (100);
        for (auto* id : { "con_on", "comp_on", "st_on" }) q.setParam (id, 0);
        q.setParam ("lim_gain", 4.0f);
        String err; q.loadReference (wav, err);
        for (int i = 0; i < 800 && ! q.refAnalysed.load(); ++i) pump (20);
        auto check = [&] { TestMix tm (fs); feed (q, tm, 3.0); q.resetMeters = true; q.startAnalysis (true); feed (q, tm, 30.0); q.finishAnalysis(); waitAnalysis (q); };
        // 1. courbe de correspondance : l'écart au spectre de la référence doit diminuer à chaque passe
        check();
        std::printf ("  match EQ : écart à la référence %.2f dB", q.referenceDistance());
        for (int pass = 0; pass < 3; ++pass)
        {
            auto adv = q.referenceAdvice();
            int k = -1; for (int i = 0; i < (int) adv.size(); ++i) if (adv[(size_t) i].title.contains ("correspondance")) k = i;
            if (k < 0) { std::printf (" (plus rien à rapprocher)"); break; }
            if (pass == 0) std::printf ("\n     %s\n     %s\n  ", adv[(size_t) k].title.toRawUTF8(), adv[(size_t) k].detail.toRawUTF8());
            q.suggestions = adv; q.applySuggestion (k); pump (300);
            check();
            std::printf (" -> %.2f dB", q.referenceDistance());
        }
        std::printf ("\n");
        // 2. avant / après : bascule entre les réglages d'avant la dernière action et les réglages actuels, sans rien perdre
        {
            const float t0 = q.pv ("tone_tilt"); int b0 = 0; for (int b = 0; b < qmix::kNumBands; ++b) b0 += q.eq.bandValues (b).used ? 1 : 0;
            const bool ok1 = q.toggleCompare(); pump (100);
            int b1 = 0; for (int b = 0; b < qmix::kNumBands; ++b) b1 += q.eq.bandValues (b).used ? 1 : 0;
            MemoryBlock mb; q.getStateInformation (mb);                       // enregistré pendant l'écoute « avant » : les réglages actuels
            q.toggleCompare(); pump (100);
            int b2 = 0; for (int b = 0; b < qmix::kNumBands; ++b) b2 += q.eq.bandValues (b).used ? 1 : 0;
            MasterMixProcessor q2; q2.prepareToPlay (fs, 512); q2.setStateInformation (mb.getData(), (int) mb.getSize()); pump (100);
            int b3 = 0; for (int b = 0; b < qmix::kNumBands; ++b) b3 += q2.eq.bandValues (b).used ? 1 : 0;
            std::printf ("  avant / après : %d, bandes d'EQ actuelles %d, à l'écoute d'avant %d, au retour %d (inclinaison %.2f -> %.2f), projet enregistré pendant l'écoute d'avant : %d bandes (attendu %d)\n",
                         (int) ok1, b0, b1, b2, t0, q.pv ("tone_tilt"), b3, b0);
        }
        // 3. livraison et contrôle qualité
        for (int d = 0; d < mm::Delivery::kCount; ++d)
        {
            q.applyDestination (d); pump (200); check();
            const auto qc = q.qualityCheck(); int bad = 0; String names;
            for (auto& it : qc) if (it.state > 0) { ++bad; names << " [" << it.name << " : " << it.value << "]"; }
            std::printf ("  livraison %-9s : plafond %.1f dBTP, dither %d, grave mono %.0f Hz ; master %.1f LUFS, TP %.2f dBTP, PLR %.1f ; qualité %d / %d%s\n", mm::Delivery::name (d),
                         q.pv ("lim_ceiling"), (int) q.pv ("lim_dither"), q.pv ("st_mono"), q.outputReport.integrated, q.outputReport.tp, q.outputReport.plr, (int) qc.size() - bad, (int) qc.size(), names.toRawUTF8());
        }
        { const auto pdf = q.buildReportPdf ("Titre test"); File f (outDir + "/rapport_pro.pdf"); f.replaceWithData (pdf.getData(), pdf.getSize()); std::printf ("  fiche PDF avec contrôle qualité : %d octets\n", (int) pdf.getSize()); }
        // 4. gain match par module : couper un module qui change le volume ne change plus la sonie
        {
            MasterMixProcessor m; m.prepareToPlay (fs, 512); pump (100);
            m.setParam ("lim_on", 0); m.setParam ("comp_on", 0); m.setParam ("con_drive", 0.0f); m.setParam ("con_out", 5.0f); pump (200);
            auto lufs = [&] { TestMix tm (fs); feed (m, tm, 4.0); m.resetMeters = true; feed (m, tm, 12.0); uint32_t h[lmix::Loudness::kBins]; lmix::Loudness::snapshot (m.loudOut.hist, h); return lmix::Loudness::integrated (h); };
            const double on0 = lufs(); m.setParam ("con_on", 0); pump (100); const double off0 = lufs(); m.setParam ("con_on", 1); pump (100);
            m.setParam ("mon_match", 1); pump (100); const double on1 = lufs(); m.setParam ("con_on", 0); pump (100); const double off1 = lufs();
            std::printf ("  console à +5 dB coupée : sonie %+.2f dB sans Gain match, %+.2f dB avec (gain retenu pour le module %+.2f dB)\n", off0 - on0, off1 - on1, m.moduleGainDb[MasterMixProcessor::mConsole].load());
        }
        return 0;
    }

    //------------------------------------------------------------------ 1. alignement : la latence annoncée doit égaler le retard réel, réglage par réglage
    {
        auto impulseDelay = [&] (const char* what)
        {
            MessageManager::getInstance()->runDispatchLoopUntil (300);
            AudioBuffer<float> buf (2, 512); MidiBuffer midi;
            for (int k = 0; k < 120; ++k) { buf.clear(); p.processBlock (buf, midi); if ((k & 7) == 0) MessageManager::getInstance()->runDispatchLoopUntil (2); }
            std::vector<float> y;
            for (int k = 0; k < 40; ++k)
            {
                buf.clear();
                if (k == 1) { buf.setSample (0, 0, 0.01f); buf.setSample (1, 0, 0.01f); }   // -40 dBFS : ni limiteur ni compresseur ne déforment l'impulsion
                p.processBlock (buf, midi);
                for (int i = 0; i < 512; ++i) y.push_back (buf.getSample (0, i));
            }
            int pk = 0; for (int i = 0; i < (int) y.size(); ++i) if (std::abs (y[(size_t) i]) > std::abs (y[(size_t) pk])) pk = i;
            // retard réel à 1 kHz (phase de la réponse impulsionnelle, sous-échantillon) : c'est ce qui compte pour le bypass,
            // le delta et la comparaison. Le pic d'une impulsion filtrée tombe entre deux échantillons et trompait le test.
            const int L0 = p.getLatencySamples();
            auto delayAt = [&] (double f)
            {
                std::complex<double> X = 0;
                for (int i = 0; i < (int) y.size(); ++i) X += (double) y[(size_t) i] * std::polar (1.0, -2.0 * MathConstants<double>::pi * f * (i - 512 - L0) / fs);
                return L0 - std::arg (X) / (2.0 * MathConstants<double>::pi * f / fs);
            };
            const double d1 = delayAt (1000.0), d10 = delayAt (10000.0);
            std::printf ("  %-34s latence %5d  retard à 1 kHz %8.2f  à 10 kHz %8.2f  %s\n", what, L0, d1, d10, std::abs (d1 - L0) < 0.5 ? "OK" : "ÉCART");
        };
        std::printf ("ALIGNEMENT\n");
        p.loadFactoryPreset (0); impulseDelay ("neutre (tout actif)");
        p.setParam ("power", 0); impulseDelay ("bypass global"); p.setParam ("power", 1);
        p.setParam ("con_on", 0); p.setParam ("comp_on", 0); p.setParam ("xfmr_type", 0); p.setParam ("lim_on", 0); p.setParam ("st_on", 0); p.setParam ("eq_on", 0);
        impulseDelay ("tous modules coupés");
        p.setParam ("lim_on", 1);
        for (int o = 0; o < 6; ++o) { p.setSubParam (p.lim, "os", (float) o); impulseDelay ((String ("limiteur seul, os ") + String (o)).toRawUTF8()); }
        p.setSubParam (p.lim, "os", 3.0f); p.setParam ("lim_on", 0);
        p.setParam ("con_on", 1); impulseDelay ("console seule"); p.setParam ("con_on", 0);
        p.setParam ("comp_on", 1); impulseDelay ("compresseur seul"); p.setParam ("comp_on", 0);
        p.setParam ("sat_on", 1); impulseDelay ("bande seule"); p.setParam ("sat_on", 0);
        p.setParam ("eq_on", 1); impulseDelay ("EQ seul (phase linéaire)");
        p.eq.phaseMode = qmix::zeroLatency; impulseDelay ("EQ seul (phase minimale)"); p.eq.phaseMode = qmix::linearPhase;
        p.setParam ("lim_on", 1); impulseDelay ("EQ + limiteur");
        p.setParam ("mb_on", 1); impulseDelay ("EQ + limiteur + multibande");
        p.setParam ("con_on", 1); p.setParam ("comp_on", 1); impulseDelay ("tout");
    }

    //------------------------------------------------------------------ 1 bis. qualité des étages MasterMix (sinus, 4x suréchantillonné = 192 kHz)
    {
        auto thd = [] (std::function<void (float*, float*, int)> proc, double f0, double ampDb, double fsx)
        {
            const int N = 1 << 16, warm = 48000; std::vector<float> l ((size_t) (N + warm)), r ((size_t) (N + warm));
            for (int i = 0; i < N + warm; ++i) l[(size_t) i] = r[(size_t) i] = (float) (mm::dbToGain (ampDb) * std::sin (2 * MathConstants<double>::pi * f0 * i / fsx));
            proc (l.data(), r.data(), N + warm);
            dsp::FFT fft (16); std::vector<float> b ((size_t) N * 2);
            for (int n = 0; n < N; ++n) b[(size_t) n] = l[(size_t) (warm + n)] * (float) (0.35875 - 0.48829 * std::cos (2 * MathConstants<double>::pi * n / N) + 0.14128 * std::cos (4 * MathConstants<double>::pi * n / N) - 0.01168 * std::cos (6 * MathConstants<double>::pi * n / N));
            fft.performFrequencyOnlyForwardTransform (b.data());
            const double bin = fsx / N; const int k0 = (int) std::round (f0 / bin);
            double sig = 0, h2 = 0, h3 = 0, rest = 0;
            for (int k = 2; k < (int) (20000 / bin); ++k)
            {
                const double pw = (double) b[(size_t) k] * b[(size_t) k];
                if (std::abs (k - k0) <= 6) sig += pw; else { rest += pw; if (std::abs (k - 2 * k0) <= 6) h2 += pw; if (std::abs (k - 3 * k0) <= 6) h3 += pw; }
            }
            double outRms = 0; for (int n = 0; n < N; ++n) outRms += (double) l[(size_t) (warm + n)] * l[(size_t) (warm + n)];
            std::printf ("THD+N %6.1f dB  H2 %6.1f  H3 %6.1f  gain %+5.2f dB", 10 * std::log10 (rest / sig + 1e-30), 10 * std::log10 (h2 / sig + 1e-30), 10 * std::log10 (h3 / sig + 1e-30),
                         10 * std::log10 (outRms / N / (0.5 * std::pow (mm::dbToGain (ampDb), 2))));
        };
        const double fx = 192000.0;
        std::printf ("QUALITÉ DES ÉTAGES\n");
        for (int t = 1; t <= 3; ++t)
            for (double f : { 60.0, 1000.0 })
            {
                mm::Transformer x; x.prepare (fx);
                std::printf ("  transfo %-6s %5.0f Hz -6 dBFS drive 50 %% : ", mm::Transformer::name (t), f);
                thd ([&] (float* l, float* r, int n) { x.process (l, r, n, t, 0.5); }, f, -6.0, fx); std::printf ("\n");
            }
        for (int sp = 0; sp < 2; ++sp)
            for (double d : { 0.0, 6.0, 12.0 })
            {
                mm::Tape tp; tp.prepare (fx);
                std::printf ("  bande %s drive %+4.0f dB 1 kHz -12 dBFS : ", sp ? "30 ips" : "15 ips", d);
                thd ([&] (float* l, float* r, int n) { tp.process (l, r, n, sp, d, 1.0); }, 1000.0, -12.0, fx); std::printf ("\n");
            }
        // repliement de la bande : sinus 7 kHz -3 dBFS, drive +12 dB, traité suréchantillonné 2x puis 4x, mesuré à 48 kHz
        for (int fac : { 1, 2 })
        {
            const double f0 = 7000.0, fsb = 48000.0; const int N = 1 << 16, warm = 24000;
            dsp::Oversampling<float> os (2, (size_t) fac, dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
            os.initProcessing (512);
            mm::Tape tp; tp.prepare (fsb * (1 << fac));
            AudioBuffer<float> b (2, 512); std::vector<float> y;
            for (int pos = 0; pos < N + warm; pos += 512)
            {
                for (int i = 0; i < 512; ++i) { const float v = (float) (mm::dbToGain (-3.0) * std::sin (2 * MathConstants<double>::pi * f0 * (pos + i) / fsb)); b.setSample (0, i, v); b.setSample (1, i, v); }
                dsp::AudioBlock<float> blk (b);
                auto up = os.processSamplesUp (blk);
                tp.process (up.getChannelPointer (0), up.getChannelPointer (1), (int) up.getNumSamples(), 1, 12.0, 1.0);
                os.processSamplesDown (blk);
                for (int i = 0; i < 512; ++i) y.push_back (b.getSample (0, i));
            }
            dsp::FFT fft (16); std::vector<float> w ((size_t) N * 2);
            for (int n = 0; n < N; ++n) w[(size_t) n] = y[(size_t) (warm + n)] * (float) (0.35875 - 0.48829 * std::cos (2 * MathConstants<double>::pi * n / N) + 0.14128 * std::cos (4 * MathConstants<double>::pi * n / N) - 0.01168 * std::cos (6 * MathConstants<double>::pi * n / N));
            fft.performFrequencyOnlyForwardTransform (w.data());
            const double bin = fsb / N; double sig = 0, al = 0;
            for (int k = 2; k < (int) (20000 / bin); ++k)
            {
                const double pw = (double) w[(size_t) k] * w[(size_t) k], f = k * bin;
                if (std::abs (f - f0) < 8 * bin) sig += pw; else if (std::abs (f - 3 * f0) < 8 * bin) {} else al += pw;
            }
            std::printf ("  bande 7 kHz -3 dBFS drive +12, suréchantillonnage %dx : repliement %6.1f dB\n", 1 << fac, 10 * std::log10 (al / sig + 1e-30));
        }
        std::printf ("  Vari-Mu (seuil -20) GR selon le niveau :");
        for (double lv : { -30.0, -20.0, -15.0, -10.0, -5.0, 0.0 })
        {
            mm::VariMu v; v.prepare (fx);
            std::vector<float> l (96000), r (96000);
            for (int i = 0; i < 96000; ++i) l[(size_t) i] = r[(size_t) i] = (float) (mm::dbToGain (lv) * std::sin (2 * MathConstants<double>::pi * 1000.0 * i / fx));
            v.process (l.data(), r.data(), 96000, -20.0, 5, 2, false, 0.0, 1.0, false);
            std::printf ("  %+.0f dB -> %.1f", lv, v.gr);
        }
        std::printf ("\n  VCA (seuil -20, 4:1) GR selon le niveau :");
        for (double lv : { -30.0, -20.0, -15.0, -10.0, -5.0, 0.0 })
        {
            mm::VcaComp v; v.prepare (fx);
            std::vector<float> l (96000), r (96000);
            for (int i = 0; i < 96000; ++i) l[(size_t) i] = r[(size_t) i] = (float) (mm::dbToGain (lv) * std::sin (2 * MathConstants<double>::pi * 1000.0 * i / fx));
            v.process (l.data(), r.data(), 96000, -20.0, 4, 2, 2, 0.0, 1.0, false);
            std::printf ("  %+.0f dB -> %.1f", lv, v.gr);
        }
        std::printf ("\n");
    }

    //------------------------------------------------------------------ 2. analyse du mix + suggestions
    p.loadFactoryPreset (0);
    TestMix tm (fs);
    p.startAnalysis (false);
    run (p, tm, 25.0);
    p.finishAnalysis();
    waitAnalysis (p);
    std::printf ("ANALYSE DU MIX\n"); printSuggestions (p);
    p.applyAll();
    MessageManager::getInstance()->runDispatchLoopUntil (300);
    std::printf ("BANDES D'EQ APRÈS APPLICATION (eq_on %.0f)\n", p.pv ("eq_on"));
    for (int b = 0; b < qmix::kNumBands; ++b)
    {
        const auto v = p.eq.bandValues (b);
        if (v.used) std::printf ("  bande %d type %d  %.0f Hz  %+.1f dB  Q %.2f  place %d  dyn %d  on %d\n", b, v.type, v.freq, v.gain, v.q, v.place, (int) v.dyn, (int) v.on);
    }
    { const auto& ir = p.analyzer.inputReport; std::printf ("  ltas entrée :"); for (int b = 0; b < mm::MixReport::kBands; b += 3) if (mm::MixReport::bandHz (b) < 400) std::printf (" %.0f:%.1f", mm::MixReport::bandHz (b), ir.ltas[(size_t) b]); std::printf ("\n"); }
    run (p, tm, 5.0);
    p.resetMeters = true;
    p.startAnalysis (true);
    std::vector<float> outL;
    run (p, tm, 20.0, 512, &outL);
    p.finishAnalysis();
    waitAnalysis (p);
    std::printf ("CONTRÔLE DU MASTER\n"); printSuggestions (p);
    { const auto& orr = p.analyzer.report; std::printf ("  ltas sortie :"); for (int b = 0; b < mm::MixReport::kBands; b += 3) if (mm::MixReport::bandHz (b) < 400) std::printf (" %.0f:%.1f", mm::MixReport::bandHz (b), orr.ltas[(size_t) b]); std::printf ("\n"); }
    {
        uint32_t h[lmix::Loudness::kBins]; lmix::Loudness::snapshot (p.loudOut.hist, h);
        float mx = 0; for (auto v : outL) mx = jmax (mx, std::abs (v));
        std::printf ("sortie : I %.1f LUFS, crête échantillon %.2f dBFS, TP %.2f dBTP, GR limiteur %.1f dB\n", lmix::Loudness::integrated (h), mm::gainToDb (mx), mm::gainToDb (p.truePeakMax.load()), p.lim.grNow.load());
    }

    //------------------------------------------------------------------ 2 bis. outils de séance
    {
        auto procOnce = [&] (double sec) { run (p, tm, sec); MessageManager::getInstance()->runDispatchLoopUntil (50); };
        // annulation
        std::printf ("OUTILS DE SÉANCE\n");
        const float g0 = p.pv ("lim_gain");
        int bands0 = 0; for (int b = 0; b < qmix::kNumBands; ++b) bands0 += p.eq.bandValues (b).used ? 1 : 0;
        const auto hist0 = p.history.size();
        p.setParam ("lim_gain", g0 + 5.0f);
        p.pushHistory ("test");
        p.setParam ("lim_gain", g0 + 9.0f);
        const bool u = p.undo();
        std::printf ("  annulation : %s, gain du limiteur %.1f -> %.1f (attendu %.1f), historique %d états\n", u ? "OK" : "ÉCHEC", g0 + 9.0f, p.pv ("lim_gain"), g0 + 5.0f, (int) hist0);
        p.setParam ("lim_gain", g0);
        { int b1 = 0; for (int b = 0; b < qmix::kNumBands; ++b) b1 += p.eq.bandValues (b).used ? 1 : 0; std::printf ("  bandes d'EQ conservées : %d / %d\n", b1, bands0); }
        // module seul : la latence ne bouge pas, les autres modules passent en bypass
        const int lat0 = p.getLatencySamples();
        p.soloModule = MasterMixProcessor::mEq; procOnce (0.5);
        std::printf ("  EQ seul : latence %d (avant %d), limiteur actif %d, console active %d, EQ actif %d\n", p.getLatencySamples(), lat0,
                     (int) p.moduleActive (MasterMixProcessor::mLimit), (int) p.moduleActive (MasterMixProcessor::mConsole), (int) p.moduleActive (MasterMixProcessor::mEq));
        p.soloModule = -1;
        // bande seule : énergie dans la bande, rien ailleurs
        {
            int b = -1; for (int k = 0; k < qmix::kNumBands; ++k) if (p.eq.bandValues (k).used && p.eq.bandValues (k).type == qmix::bell) { b = k; break; }
            if (b >= 0)
            {
                p.soloBand = b; std::vector<float> y; run (p, tm, 2.0, 512, &y);
                double e = 0; for (size_t i = y.size() / 2; i < y.size(); ++i) e += (double) y[i] * y[i];
                std::printf ("  bande %d seule (%.0f Hz, place %d) : niveau %.1f dBFS RMS\n", b + 1, p.eq.bandValues (b).freq, p.eq.bandValues (b).place, 10.0 * std::log10 (e / (y.size() / 2) + 1e-20));
                p.soloBand = -1; procOnce (0.3);
            }
        }
        // codec
        for (int cm : { 1, 2 })
        {
            p.codecMode = cm; p.resetMeters = true; procOnce (6.0);
            std::printf ("  codec %s : true peak master %.2f dBTP, après codec %.2f dBTP\n", MasterMixProcessor::codecName (cm), mm::gainToDb (p.truePeakMax.load()), p.codecTp.load());
        }
        p.codecMode = 0; procOnce (0.2);
        // référence : le même mix, plus brillant et plus large, exporté en WAV puis chargé
        {
            File wav ("/tmp/mm_reference.wav"); wav.deleteFile();
            {
                TestMix tr (fs); mm::Biquad hs[2]; for (auto& h : hs) h.highShelf (3000.0, 0.7, 5.0, fs);
                WavAudioFormat fmt;
                std::unique_ptr<AudioFormatWriter> w (fmt.createWriterFor (new FileOutputStream (wav), fs, 2, 24, {}, 0));
                AudioBuffer<float> b (2, 4800);
                for (int k = 0; k < 300; ++k)
                {
                    for (int i = 0; i < 4800; ++i)
                    {
                        float l, r; tr.next (l, r);
                        const float m = 0.5f * (l + r), sd = 0.5f * (l - r) * 1.8f;
                        b.setSample (0, i, (float) hs[0].tick ((m + sd) * 1.4)); b.setSample (1, i, (float) hs[1].tick ((m - sd) * 1.4));
                    }
                    w->writeFromAudioSampleBuffer (b, 0, 4800);
                }
            }
            String err;
            const bool ok = p.loadReference (wav, err);
            for (int i = 0; i < 600 && ! p.refAnalysed.load(); ++i) MessageManager::getInstance()->runDispatchLoopUntil (20);
            std::printf ("  référence chargée %d, analysée %d : I %.1f LUFS, pente %.1f dB/oct, side %.1f dB\n", (int) ok, (int) p.refAnalysed.load(), p.refReport.integrated, p.refReport.slope, p.refReport.sideDb);
            for (auto& x : p.referenceAdvice()) std::printf ("   [%d] %s\n       %s\n", x.severity, x.title.toRawUTF8(), x.detail.toRawUTF8());
        }
        // album
        {
            p.albumName = "Test MasterMix"; p.albumFile().deleteFile(); p.trackName = "Titre 1 (ce master)";
            String why; const bool ok = p.addToAlbum (why);
            auto v = JSON::parse (p.albumFile());
            if (auto* arr = v["tracks"].getArray())
                for (int k = 0; k < 3; ++k)
                {
                    auto* o = new DynamicObject(); o->setProperty ("id", "autre" + String (k)); o->setProperty ("name", "Titre " + String (k + 2));
                    o->setProperty ("lufs", -9.6 - 0.3 * k); o->setProperty ("plr", 8.5); o->setProperty ("lra", 4.0); o->setProperty ("tp", -1.0); o->setProperty ("slope", -4.2);
                    Array<var> z; for (int i = 0; i < 7; ++i) z.add (i == 1 ? -4.0 : 0.0); o->setProperty ("zones", z); o->setProperty ("when", (int64) 0);
                    arr->add (var (o));
                }
            p.albumFile().replaceWithText (JSON::toString (v));
            std::printf ("  album : ajout %d (%s), %d titres lus\n", (int) ok, why.toRawUTF8(), (int) p.readAlbum().size());
            for (auto& x : p.albumAdvice (p.readAlbum())) std::printf ("   [%d] %s\n       %s\n", x.severity, x.title.toRawUTF8(), x.detail.toRawUTF8());
        }
        // rapport
        {
            // rapport PDF avec la sauvegarde du mastering, puis rechargement partiel et complet
            p.trackName = "Titre 1 (ce master)";
            p.info.artist = "Les Ondes Basses"; p.info.label = "Label Exemple"; p.info.engineer = "Marc Durand";
            const auto pdf = p.buildReportPdf (p.reportTitle());
            const File f = File (outDir).getChildFile ("rapport.pdf");
            f.replaceWithData (pdf.getData(), pdf.getSize());
            std::printf ("  rapport PDF : %d octets (suggestions du mix gardées : %d, liste du master : %d)\n", (int) pdf.getSize(), (int) p.mixSuggestions.size(), (int) p.suggestionsAreMaster);
            String err;
            const auto save = MasterMixProcessor::readSaveFromPdf (f, err);
            const float gLim = p.pv ("lim_gain"), air = p.pv ("tone_air");
            p.setParam ("lim_gain", gLim - 6.0f); p.setParam ("tone_air", air + 2.0f);
            p.applySave (save, 1 << 7, "rapport");          // limiteur seulement
            std::printf ("  rechargement du limiteur seul : gain %.1f (attendu %.1f), air %.1f (inchangé, attendu %.1f) %s\n", p.pv ("lim_gain"), gLim, p.pv ("tone_air"), air + 2.0f, err.toRawUTF8());
            p.applySave (save, (1 << 12) - 1, "rapport");   // tout
            std::printf ("  rechargement complet : air %.1f (attendu %.1f)\n", p.pv ("tone_air"), air);
            // données brutes pour les maquettes de rapport
            auto rep = [] (const mm::MixReport& r)
            {
                auto* o = new DynamicObject();
                o->setProperty ("valid", r.valid); o->setProperty ("I", r.integrated); o->setProperty ("tp", r.tp); o->setProperty ("plr", r.plr); o->setProperty ("lra", r.lra);
                o->setProperty ("slope", r.slope); o->setProperty ("trans", r.transient); o->setProperty ("corr", r.corr); o->setProperty ("lowCorr", r.lowCorr); o->setProperty ("side", r.sideDb);
                o->setProperty ("limAvg", r.limGrAvg); o->setProperty ("limMax", r.limGrMax);
                Array<var> lt, hz, z; for (int b = 0; b < mm::MixReport::kBands; ++b) { lt.add ((double) r.ltas[(size_t) b]); hz.add (mm::MixReport::bandHz (b)); }
                for (auto v : r.zoneDev) z.add ((double) v);
                o->setProperty ("ltas", lt); o->setProperty ("hz", hz); o->setProperty ("zones", z);
                return var (o);
            };
            auto* root = new DynamicObject();
            root->setProperty ("in", rep (p.analyzer.inputReport)); root->setProperty ("out", rep (p.outputReport)); root->setProperty ("ref", rep (p.refReport));
            Array<var> sg; for (auto& x : p.suggestions) { auto* o = new DynamicObject(); o->setProperty ("t", x.title); o->setProperty ("d", x.detail); o->setProperty ("a", x.applied); o->setProperty ("s", x.severity); sg.add (var (o)); }
            root->setProperty ("sugg", sg);
            Array<var> bands;
            for (int b = 0; b < qmix::kNumBands; ++b) { const auto v = p.eq.bandValues (b); if (! v.used) continue; auto* o = new DynamicObject(); o->setProperty ("type", v.type); o->setProperty ("f", v.freq); o->setProperty ("g", v.gain); o->setProperty ("q", v.q); o->setProperty ("place", v.place); o->setProperty ("dyn", v.dyn); o->setProperty ("thr", v.thresh); o->setProperty ("rng", v.range); bands.add (var (o)); }
            root->setProperty ("bands", bands);
            Array<var> prm;
            for (auto* q : p.getParameters()) if (auto* rp = dynamic_cast<RangedAudioParameter*> (q)) { if (rp->paramID.startsWith ("mon_")) continue; auto* o = new DynamicObject(); o->setProperty ("id", rp->paramID); o->setProperty ("n", rp->getName (64)); o->setProperty ("v", rp->getCurrentValueAsText() + " " + rp->getLabel()); prm.add (var (o)); }
            root->setProperty ("params", prm);
            root->setProperty ("log", p.appliedLog.joinIntoString ("\n"));
            File (outDir).getChildFile ("report_data.json").replaceWithText (JSON::toString (var (root)));
        }
    }

    //------------------------------------------------------------------ 3. captures de l'interface
    {
        std::unique_ptr<MasterMixEditor> ed (dynamic_cast<MasterMixEditor*> (p.createEditor()));
        for (int size : { 1600, 960 })
        {
            ed->setSize (size, size * 9 / 16);
            for (int m : { (int) MasterMixEditor::kAnalysis, (int) MasterMixProcessor::mEq, (int) MasterMixProcessor::mComp, (int) MasterMixProcessor::mLimit,
                           (int) MasterMixProcessor::mConsole, (int) MasterMixProcessor::mMulti, (int) MasterMixProcessor::mStereo, (int) MasterMixProcessor::mSat,
                           (int) MasterMixProcessor::mIn, (int) MasterMixProcessor::mOut })
            {
                ed->selectModule (m);
                if (m == MasterMixProcessor::mEq) { for (int b = 0; b < qmix::kNumBands; ++b) if (p.eq.bandValues (b).used && qmix::hasGain (p.eq.bandValues (b).type)) { p.selectedBand = b; break; } }
                for (int k = 0; k < 40; ++k)
                {
                    run (p, tm, 0.05);
                    ed->timerCallback();
                }
                auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
                File f (outDir + "/mm_" + String (size) + "_" + String (m) + ".png");
                if (m == (int) MasterMixEditor::kAnalysis && size == 1600)
                {
                    // assistant avec la référence superposée et les pistes vers la référence, puis la vue album
                    auto ref = p.referenceAdvice();
                    p.suggestions.insert (p.suggestions.begin(), ref.begin(), ref.end());
                    for (int k = 0; k < 4; ++k) ed->timerCallback();
                    auto im1 = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
                    { File fr (outDir + "/mm_1600_ref.png"); fr.deleteFile(); FileOutputStream os (fr); PNGImageFormat().writeImageToStream (im1, os); }
                    p.uiAlbum = true; p.soloModule = MasterMixProcessor::mEq; p.codecMode = 1;
                    for (int k = 0; k < 40; ++k) { run (p, tm, 0.05); ed->timerCallback(); }
                    auto im2 = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
                    { File fa (outDir + "/mm_1600_album.png"); fa.deleteFile(); FileOutputStream os (fa); PNGImageFormat().writeImageToStream (im2, os); }
                    p.uiAlbum = false; p.soloModule = -1; p.codecMode = 0;
                    p.suggestions.erase (p.suggestions.begin(), p.suggestions.begin() + (long) ref.size());
                }
                f.deleteFile();
                FileOutputStream os (f);
                PNGImageFormat().writeImageToStream (img, os);
                if (size == 960) break;
            }
        }
    }
    // fenêtre « Charger un master » ouverte sur le PDF produit plus haut
    {
        std::unique_ptr<MasterMixEditor> ed (dynamic_cast<MasterMixEditor*> (p.createEditor()));
        ed->setSize (1600, 900);
        ed->openLoadDialog (File (outDir).getChildFile ("rapport.pdf"));
        for (int k = 0; k < 4; ++k) ed->timerCallback();
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        File fl (outDir + "/mm_1600_load.png"); fl.deleteFile(); FileOutputStream os (fl); PNGImageFormat().writeImageToStream (img, os);
    }
    // fenêtre « Fiche de master » avant l'enregistrement du PDF
    {
        p.info.artist = "Les Ondes Basses"; p.info.label = "Label Exemple"; p.info.engineer = "Marc Durand";
        std::unique_ptr<MasterMixEditor> ed (dynamic_cast<MasterMixEditor*> (p.createEditor()));
        ed->setSize (1600, 900);
        ed->openInfoDialog();
        for (int k = 0; k < 4; ++k) ed->timerCallback();
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        File fl (outDir + "/mm_1600_info.png"); fl.deleteFile(); FileOutputStream os (fl); PNGImageFormat().writeImageToStream (img, os);
    }
    // saisie d'une valeur au clavier sur un potard (plafond) : la valeur tapée est bien appliquée
    {
        std::unique_ptr<MasterMixEditor> ed (dynamic_cast<MasterMixEditor*> (p.createEditor()));
        ed->setSize (1600, 900);
        auto* cp = p.apvts.getParameter ("lim_ceiling");
        ed->beginValueEntry (cp, { 1380, 690, 100, 100 });
        for (int k = 0; k < 4; ++k) ed->timerCallback();
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        File fl (outDir + "/mm_1600_value.png"); fl.deleteFile(); FileOutputStream os (fl); PNGImageFormat().writeImageToStream (img, os);
        ed->valueBox->setText ("-0,3", false); ed->valueBox->onReturnKey();
        MessageManager::getInstance()->runDispatchLoopUntil (100);
        std::printf ("saisie au clavier « -0,3 » sur le plafond : %.2f dB (attendu -0.30), boite fermee %d\n", p.pv ("lim_ceiling"), ed->valueBox == nullptr ? 1 : 0);
        p.setParam ("lim_ceiling", -1.0f);
    }
    // page EQ avec une bande dynamique sélectionnée (seuil automatique, bouton Seuil Auto, mode Phase Naturelle)
    {
        int db = -1; for (int k = 0; k < qmix::kNumBands; ++k) { const auto v = p.eq.bandValues (k); if (v.used && qmix::dynActive (v.dyn, v.type, v.range)) db = k; }
        if (db < 0) { db = p.eq.createBand (3000.0f, 0.0f, qmix::bell); p.eq.setBandParam (db, "dyn", 1.0f); p.eq.setBandParam (db, "range", -6.0f); }
        MessageManager::getInstance()->runDispatchLoopUntil (200);
        p.selectedBand = db;
        std::unique_ptr<MasterMixEditor> ed (dynamic_cast<MasterMixEditor*> (p.createEditor()));
        ed->setSize (1600, 900); ed->selectModule ((int) MasterMixProcessor::mEq + 1 > 0 ? p.selectedModule.load() : 0);
        for (int m = 0; m < 12; ++m) { ed->selectModule (m); for (int k = 0; k < 3; ++k) ed->timerCallback(); if (auto img = ed->createComponentSnapshot ({ 0, 180, 1600, 450 }, true, 1.0f); true) { File fl (outDir + "/eq_page_" + String (m) + ".png"); fl.deleteFile(); FileOutputStream os (fl); PNGImageFormat().writeImageToStream (img, os); } }
        const auto v = p.eq.bandValues (db);
        std::printf ("bande dynamique %d : seuil auto %d, plage %.1f dB\n", db + 1, (int) v.threshAuto, (double) v.range);
    }
    // plein écran : l'interface au plus grand, centrée, sans toucher à la taille de la fenêtre du DAW
    {
        for (auto sz : { juce::Rectangle<int> (0, 0, 1920, 1080), juce::Rectangle<int> (0, 0, 2560, 1440), juce::Rectangle<int> (0, 0, 1920, 1200), juce::Rectangle<int> (1920, 0, 3440, 1440), juce::Rectangle<int> (0, 0, 1280, 1024) })
        {
            const auto r = MasterMixEditor::fitCentred (sz);
            std::printf ("plein ecran %d x %d en (%d, %d) : interface %d x %d en (%d, %d), marges %d / %d et %d / %d\n", sz.getWidth(), sz.getHeight(), sz.getX(), sz.getY(), r.getWidth(), r.getHeight(), r.getX(), r.getY(),
                         r.getX() - sz.getX(), sz.getRight() - r.getRight(), r.getY() - sz.getY(), sz.getBottom() - r.getBottom());
        }
        const int ownBefore = p.ownSize.size();
        std::unique_ptr<MasterMixEditor> host (dynamic_cast<MasterMixEditor*> (p.createEditor()));
        const int hw = host->getWidth(), hh = host->getHeight();
        {
            MasterMixEditor fs (p, true);
            fs.setBounds (MasterMixEditor::fitCentred ({ 0, 0, 1920, 1200 }));
            for (int k = 0; k < 6; ++k) fs.timerCallback();
            juce::Image img (juce::Image::RGB, 1920, 1200, true);
            { juce::Graphics g (img); g.fillAll (juce::Colours::black); g.drawImageAt (fs.createComponentSnapshot (fs.getLocalBounds(), true, 1.0f), fs.getX(), fs.getY()); }
            File fl (outDir + "/plein_ecran.png"); fl.deleteFile(); FileOutputStream os (fl); PNGImageFormat().writeImageToStream (img, os);
        }
        std::printf ("fenetre du DAW avant / apres le plein ecran : %d x %d / %d x %d ; taille propre a l'instance %d / %d\n", hw, hh, host->getWidth(), host->getHeight(), ownBefore, p.ownSize.size());
    }
    std::printf ("ok\n");
    return 0;
}
