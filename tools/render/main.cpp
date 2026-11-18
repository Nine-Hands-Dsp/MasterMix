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

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const String outDir = argc > 1 ? argv[1] : "/tmp/mastermix";
    File (outDir).createDirectory();
    const double fs = 48000.0;
    MasterMixProcessor p;
    p.prepareToPlay (fs, 512);
    MessageManager::getInstance()->runDispatchLoopUntil (200);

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
    std::printf ("ok\n");
    return 0;
}
