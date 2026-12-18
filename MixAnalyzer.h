#pragma once
#include <functional>
#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <array>
#include <atomic>
#include "MasterDsp.h"
#include "engines/lmix/LimiterDsp.h"

//==============================================================================
//  MasterMix : analyse du mix et suggestions d'ingénieur de mastering
//
//  Pas de courbe cible de genre ni de preset : chaque constat est tiré du mix lui-même.
//   - Équilibre tonal : spectre moyen à long terme (Mid + Side) en 1/6 d'octave, comparé à sa propre
//     tendance (droite de régression en dB par octave). Une zone qui dépasse sa tendance s'entend
//     comme une bosse (grave bourdonnant, bas médium boueux, médium « carton », présence agressive),
//     une zone en creux comme un manque. La pente globale dit si le mix est sombre ou brillant.
//   - Résonances : pics étroits et persistants au-dessus du spectre lissé à 1/2 octave.
//   - Dynamique : PLR (crête true peak - sonie intégrée), LRA, écart de niveau par bande (centiles 95 - 10),
//     indice de transitoires (crête 1 ms / niveau 300 ms), sibilances (5 - 9 kHz qui ressortent par moments).
//   - Stéréo : corrélation et rapport Side / Mid dans le grave (< 120 Hz) et sur tout le spectre.
//   - Santé du fichier : écrêtage déjà présent, marge, composante continue, infra-grave.
//   - Plan de volume : le niveau final se déduit de la densité du mix (un mix déjà dense supporte moins
//     de limitation avant de saturer) ; le travail est réparti entre compression lente, limiteur et écrêteur.
//
//  Deux passes : « Analyser le mix » (entrée de MasterMix, avant traitement) puis « Contrôler le master »
//  (sortie, après traitement) qui vérifie la réduction de gain, la sonie, la perte de grave et les crêtes.
//==============================================================================
namespace mm
{
    struct MixReport
    {
        bool valid = false, isOutput = false;
        double seconds = 0, sr = 48000;
        double integrated = -200, lra = 0, tp = 0, plr = 0, peakSample = 0;
        double slope = 0;                               // dB / octave (100 Hz - 10 kHz)
        static constexpr int kBands = 60;               // 1/6 d'octave de 20 Hz à ~20 kHz
        std::array<float, kBands> ltas {}, trend {}, sideLtas {};
        static double bandHz (int b) { return 20.0 * std::pow (2.0, (b + 0.5) / 6.0); }
        // zones : 0 sub 20-45, 1 grave 45-120, 2 bas médium 120-500, 3 médium 500-2k, 4 présence 2-5k, 5 sibilances 5-10k, 6 air 10-20k
        static constexpr int kZones = 7;
        std::array<float, kZones> zoneDev {}, zoneSpread {};
        std::array<float, kZones> zonePeakHz {};
        float lowCorr = 1, lowSideDb = -60, corr = 1, sideDb = -20, transient = 0, sibilance = 0, dc = 0;
        float balanceDb = 0;                             // niveau du canal droit par rapport au gauche (dB) : > 0 = le mix penche à droite
        float monoLossDb = 0;                            // niveau perdu quand on écoute en mono (dB) : 0 = identique, 3 = L et R sans rapport
        int clipped = 0;
        struct Res { float hz, db; };
        std::vector<Res> resonances;
        // contrôle du master
        float limGrAvg = 0, limGrMax = 0, compGrAvg = 0;
        float lowLossDb = 0;                             // perte de grave relative entrée -> sortie
        float transientLoss = 0;                         // attaques perdues entrée -> sortie (dB)

        //---------------------------------------------------------------- simulation du limiteur
        // Enveloppe du morceau entier par blocs de 2,5 ms : crête (dB) et puissance pondérée K (BS.1770).
        // simulate() rejoue un limiteur à anticipation (attaque avant la crête, retour exponentiel) sur ces blocs
        // et mesure la sonie intégrée obtenue (avec les portes de la BS.1770) et le travail du limiteur.
        static constexpr double kBlkSec = 0.0025;
        std::vector<float> blkPk, blkMs;
        // niveau vu par les compresseurs, mêmes blocs : puissance L + R sans pondération (blkRaw) et après le filtre
        // de sidechain (passe-haut 95 Hz, blkSc). Sert à prévoir le travail du Vari-Mu et du VCA (predictChainDb).
        std::vector<float> blkRaw, blkSc;
        float tpOffset = 0;                              // écart true peak / crête échantillon du morceau
        struct Sim { double lufs = -200, grAvg = 0, grP99 = 0, grMax = 0; };
        // Modèle du limiteur LMix : une enveloppe lente (nivellement) prend une part de la réduction, une enveloppe rapide
        // le reste, chacune avec son retour (valeurs du style choisi, RELEASE à 100 ms). L'ancien modèle à un seul retour
        // de 120 ms annonçait environ 1 dB de sonie en moins que le vrai limiteur.
        struct LimModel
        {
            double slowAmt = 0.6, slowAtkMs = 20.0, slowRelMs = 350.0, fastRelMs = 15.0;
            static LimModel forStyle (int style, double releaseMs = 100.0)
            {
                const auto& st = lmix::styleSpec (style);
                return { st.slowAmt, st.slowAtkMs, releaseMs * st.slowRelMul, std::max (1.0, releaseMs * st.fastRelMul) };
            }
        };
        // chain : gain de la chaîne réglée, bloc par bloc (EQ, couleur, compresseurs), ajouté avant le limiteur
        Sim simulate (double gainDb, double ceilingDb, double clipDb = 0.0, const LimModel* model = nullptr, const std::vector<float>* chain = nullptr) const
        {
            const LimModel lm = model != nullptr ? *model : LimModel();
            Sim out;
            const int N = (int) blkPk.size();
            if (N < 200 || (int) blkMs.size() != N) return out;
            if (chain != nullptr && (int) chain->size() != N) chain = nullptr;
            auto cg = [chain] (int i) { return chain != nullptr ? (double) (*chain)[(size_t) i] : 0.0; };
            auto co = [] (double ms) { return 1.0 - std::exp (-kBlkSec * 1000.0 / std::max (0.1, ms)); };
            const double aSA = co (lm.slowAtkMs), aSR = co (lm.slowRelMs), aFR = co (lm.fastRelMs), aAtk = co (1.5);
            std::vector<float> env ((size_t) N);
            double e = 0, sl = 0, fa = 0;
            for (int i = 0; i < N; ++i)
            {
                const double req = std::min (0.0, ceilingDb + clipDb - (blkPk[(size_t) i] + tpOffset + gainDb + cg (i)));
                const double st = lm.slowAmt * req;
                sl += (st - sl) * (st < sl ? aSA : aSR);                 // nivellement lent
                const double fr = std::min (0.0, req - sl);              // ce qui reste à l'enveloppe rapide
                fa = fr < fa ? fr : fa + (0.0 - fa) * aFR;
                env[(size_t) i] = (float) (sl + fa);
            }
            for (int i = N - 1; i >= 0; --i)        // anticipation : le gain descend juste avant la crête
            {
                const double v = env[(size_t) i];
                e = v < e ? v : e + (0.0 - e) * aAtk;
                env[(size_t) i] = (float) std::min (v, e);
            }
            std::vector<double> pw ((size_t) N), S ((size_t) N + 1, 0.0);
            double wsum = 0, grsum = 0;
            for (int i = 0; i < N; ++i)
            {
                pw[(size_t) i] = blkMs[(size_t) i] * std::pow (10.0, (gainDb + cg (i) + env[(size_t) i]) / 10.0);
                S[(size_t) i + 1] = S[(size_t) i] + pw[(size_t) i];
                wsum += pw[(size_t) i]; grsum += pw[(size_t) i] * -env[(size_t) i];
                out.grMax = std::max (out.grMax, (double) -env[(size_t) i]);
            }
            // sonie intégrée : fenêtres de 400 ms, pas de 100 ms, porte absolue -70 LUFS puis relative -10 LU
            const int W = (int) std::lround (0.4 / kBlkSec), H = (int) std::lround (0.1 / kBlkSec);
            std::vector<double> z;
            for (int j = 0; j + W <= N; j += H) z.push_back ((S[(size_t) (j + W)] - S[(size_t) j]) / W);
            auto lufsOf = [] (double v) { return -0.691 + 10.0 * std::log10 (v + 1e-30); };
            double m1 = 0; int c1 = 0;
            for (auto v : z) if (lufsOf (v) > -70.0) { m1 += v; ++c1; }
            if (c1 == 0) return out;
            const double gate = std::max (-70.0, lufsOf (m1 / c1) - 10.0);
            double m2 = 0; int c2 = 0;
            for (auto v : z) if (lufsOf (v) > gate) { m2 += v; ++c2; }
            out.lufs = c2 ? lufsOf (m2 / c2) : -200.0;
            out.grAvg = wsum > 0 ? grsum / wsum : 0.0;
            // travail sur les passages forts seulement (au-dessus de la porte relative)
            const double thr = std::pow (10.0, (gate + 0.691) / 10.0);
            std::vector<float> g; g.reserve ((size_t) N);
            for (int i = 0; i < N; ++i) if (pw[(size_t) i] > thr) g.push_back (-env[(size_t) i]);
            if (! g.empty())
            {
                const size_t k = (size_t) ((g.size() - 1) * 0.99);
                std::nth_element (g.begin(), g.begin() + (long) k, g.end());
                out.grP99 = g[k];
            }
            return out;
        }
    };

    class MixAnalyzer : private juce::Thread
    {
    public:
        MixAnalyzer() : juce::Thread ("MasterMix analysis") {}
        ~MixAnalyzer() override { stopThread (2000); }

        static constexpr int kFifo = 1 << 18;
        enum State { idle = 0, capturing, computing, done };
        std::atomic<int> state { idle };
        std::atomic<bool> outputMode { false };
        std::atomic<double> secondsCaptured { 0.0 };

        void start (double fs, bool output)
        {
            state = idle;                       // le thread audio cesse d'écrire avant la remise à zéro
            stopThread (2000);
            juce::Thread::sleep (30);
            sr = fs; outputMode = output;
            fifo.reset(); secondsCaptured = 0;
            resetAccumulators();
            state = capturing;
            startThread();
        }
        void finish() { if (state.load() == capturing) state = computing; }
        void cancel() { stopThread (2000); state = idle; }

        // thread audio
        void push (const float* L, const float* R, int n, float limGr, float compGr)
        {
            if (state.load (std::memory_order_relaxed) != capturing) return;
            int s1, z1, s2, z2;
            fifo.prepareToWrite (n, s1, z1, s2, z2);
            for (int i = 0; i < z1; ++i) { bufL[(size_t) (s1 + i)] = L[i]; bufR[(size_t) (s1 + i)] = R[i]; }
            for (int i = 0; i < z2; ++i) { bufL[(size_t) (s2 + i)] = L[z1 + i]; bufR[(size_t) (s2 + i)] = R[z1 + i]; }
            fifo.finishedWrite (z1 + z2);
            grLim.store (std::max (grLim.load (std::memory_order_relaxed), limGr), std::memory_order_relaxed);
            grComp.store (std::max (grComp.load (std::memory_order_relaxed), compGr), std::memory_order_relaxed);
        }

        // analyse hors temps réel (référence, export du projet) : attend qu'il y ait de la place dans la file
        // au lieu de perdre du son (un export va plus vite que l'analyse) ; maxWaitMs borne l'attente
        void pushWaiting (const float* L, const float* R, int n, const std::function<bool()>& stop, float limGr = 0.0f, float compGr = 0.0f, int maxWaitMs = 4000)
        {
            for (int w = 0; fifo.getFreeSpace() < n && state.load (std::memory_order_relaxed) == capturing; w += 2)
            {
                if (stop() || w >= maxWaitMs) return;
                juce::Thread::sleep (2);
            }
            push (L, R, n, limGr, compGr);
        }

        MixReport report;                 // lu par le thread de messages quand state == done
        MixReport inputReport;            // dernière analyse de l'entrée (sert au contrôle du master) : écrite par le thread de
                                          // messages seulement (pollAnalysis), jamais pendant que l'interface la lit

    private:
        juce::AbstractFifo fifo { kFifo };
        std::vector<float> bufL = std::vector<float> ((size_t) kFifo), bufR = std::vector<float> ((size_t) kFifo);
        std::atomic<float> grLim { 0 }, grComp { 0 };
        double sr = 48000;

        // Trames de ~170 ms quelle que soit la fréquence d'échantillonnage (8192 points à 44,1 / 48 kHz, 16384 à 88,2 / 96,
        // 32768 à 176,4 / 192) : la résolution reste de ~6 Hz. Avec une taille fixe, le grave et l'infra-grave étaient
        // jugés sur des raies de 12 ou 23 Hz dans les projets en haute résolution.
        int kN = 8192, kHop = 4096;
        std::unique_ptr<juce::dsp::FFT> fft;
        std::vector<float> frL, frR, win, fM, fS;
        std::vector<double> accM, accS;
        int frPos = 0, frames = 0;
        std::vector<std::array<float, MixReport::kZones>> zoneFrames;
        std::vector<float> sibFrames;
        lmix::Loudness loud;
        double peak = 0, dcSum[2] {}; int64_t count = 0; int clipRun = 0, clipEvents = 0;
        Biquad lpL, lpR;
        double cLR = 0, cLL = 0, cRR = 0, lLR = 0, lLL = 0, lRR = 0;
        double envF = 0, envS = 0, trAcc = 0; int64_t trN = 0; double trWinMax = 0; int trWinCnt = 0;
        std::vector<float> limGrHist; double limGrSum = 0, compGrSum = 0; int grN = 0, grTick = 0;
        Biquad kS[2], kH[2], scH[2];               // pondération K et filtre de sidechain pour les blocs de la simulation
        std::vector<float> blkPk, blkMs, blkRaw, blkSc; double blkPkNow = 0, blkMsNow = 0, blkRawNow = 0, blkScNow = 0; int blkCnt = 0, blkLen = 120;

        // puissance du spectre accumulé entre lo et hi (Hz) : chaque raie couvre [k - 1/2, k + 1/2] x binHz et compte au
        // prorata de son recouvrement. Avant, une bande plus étroite qu'une raie (sous 50 Hz) recevait la raie entière :
        // l'infra-grave était surestimé de 2 à 4 dB.
        static double bandPower (const std::vector<double>& acc, double lo, double hi, double binHz, int nyq)
        {
            double p = 0;
            const int k0 = std::max (1, (int) std::floor (lo / binHz + 0.5)), k1 = std::min (nyq, (int) std::floor (hi / binHz + 0.5));
            for (int k = k0; k <= k1; ++k)
            {
                const double a = std::max (lo, (k - 0.5) * binHz), b = std::min (hi, (k + 0.5) * binHz);
                if (b > a) p += acc[(size_t) k] * (b - a) / binHz;
            }
            return p;
        }

        void resetAccumulators()
        {
            const int order = sr > 100000.0 ? 15 : sr > 50000.0 ? 14 : 13;
            if (fft == nullptr || fft->getSize() != (1 << order)) fft = std::make_unique<juce::dsp::FFT> (order);
            kN = 1 << order; kHop = kN / 2;
            frL.assign ((size_t) kN, 0.0f); frR.assign ((size_t) kN, 0.0f); win.assign ((size_t) kN, 0.0f);
            fM.assign ((size_t) kN * 2, 0.0f); fS.assign ((size_t) kN * 2, 0.0f);
            accM.assign ((size_t) kN / 2 + 1, 0.0); accS.assign ((size_t) kN / 2 + 1, 0.0);
            for (int i = 0; i < kN; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / (kN - 1)));
            frPos = 0; frames = 0; zoneFrames.clear(); sibFrames.clear();
            zoneFrames.reserve (20000); sibFrames.reserve (20000);
            loud.prepare (sr); peak = 0; dcSum[0] = dcSum[1] = 0; count = 0; clipRun = 0; clipEvents = 0;
            lpL.lowPass (120.0, 0.7071, sr); lpR.lowPass (120.0, 0.7071, sr); lpL.reset(); lpR.reset();
            cLR = cLL = cRR = lLR = lLL = lRR = 0;
            envF = envS = trAcc = 0; trN = 0; trWinMax = 0; trWinCnt = 0;
            limGrSum = compGrSum = 0; grN = 0; grTick = 0; grLim = 0; grComp = 0;
            for (int c = 0; c < 2; ++c) { kS[c].kShelf (sr); kH[c].kHighPass (sr); scH[c].highPass (95.0, 0.7071, sr); kS[c].reset(); kH[c].reset(); scH[c].reset(); }
            for (auto* v : { &blkPk, &blkMs, &blkRaw, &blkSc }) { v->clear(); v->reserve (200000); }
            blkPkNow = blkMsNow = blkRawNow = blkScNow = 0; blkCnt = 0; blkLen = std::max (1, (int) std::lround (sr * MixReport::kBlkSec));
        }

        void run() override
        {
            std::vector<float> tl (8192), tr (8192);
            const double aF = coefMs (1.0, sr), rF = coefMs (10.0, sr), aSl = coefMs (300.0, sr);
            const int trWin = (int) (sr * 0.05);
            const int grStep = (int) (sr * 0.05);
            while (! threadShouldExit())
            {
                int s1, z1, s2, z2;
                fifo.prepareToRead (8192, s1, z1, s2, z2);
                const int got = z1 + z2;
                for (int i = 0; i < z1; ++i) { tl[(size_t) i] = bufL[(size_t) (s1 + i)]; tr[(size_t) i] = bufR[(size_t) (s1 + i)]; }
                for (int i = 0; i < z2; ++i) { tl[(size_t) (z1 + i)] = bufL[(size_t) (s2 + i)]; tr[(size_t) (z1 + i)] = bufR[(size_t) (s2 + i)]; }
                fifo.finishedRead (got);
                for (int i = 0; i < got; ++i)
                {
                    const double l = tl[(size_t) i], r = tr[(size_t) i];
                    loud.process (l, r);
                    const double a = std::max (std::abs (l), std::abs (r));
                    peak = std::max (peak, a);
                    if (a >= 0.9995) { if (++clipRun == 3) ++clipEvents; } else clipRun = 0;
                    dcSum[0] += l; dcSum[1] += r; ++count;
                    cLR += l * r; cLL += l * l; cRR += r * r;
                    const double ll = lpL.tick (l), lr = lpR.tick (r);
                    lLR += ll * lr; lLL += ll * ll; lRR += lr * lr;
                    envF += (a - envF) * (a > envF ? aF : rF);
                    envS += (a - envS) * aSl;
                    trWinMax = std::max (trWinMax, envF / (envS + 1e-9));
                    if (++trWinCnt >= trWin) { if (envS > 1e-4) { trAcc += gainToDb (std::max (1.0, trWinMax)); ++trN; } trWinMax = 0; trWinCnt = 0; }
                    frL[(size_t) frPos] = (float) l; frR[(size_t) frPos] = (float) r;
                    if (++frPos == kN) { analyseFrame(); std::copy (frL.begin() + kHop, frL.end(), frL.begin()); std::copy (frR.begin() + kHop, frR.end(), frR.begin()); frPos = kN - kHop; }
                    {
                        const double kl = kH[0].tick (kS[0].tick (l)), kr = kH[1].tick (kS[1].tick (r));
                        const double hl = scH[0].tick (l), hr = scH[1].tick (r);
                        blkMsNow += kl * kl + kr * kr; blkPkNow = std::max (blkPkNow, a);
                        blkRawNow += l * l + r * r; blkScNow += hl * hl + hr * hr;
                        if (++blkCnt >= blkLen)
                        {
                            if (blkPk.size() < 400000)
                            {
                                blkPk.push_back ((float) gainToDb (blkPkNow + 1e-9)); blkMs.push_back ((float) (blkMsNow / blkCnt));
                                blkRaw.push_back ((float) (blkRawNow / blkCnt)); blkSc.push_back ((float) (blkScNow / blkCnt));
                            }
                            blkPkNow = blkMsNow = blkRawNow = blkScNow = 0; blkCnt = 0;
                        }
                    }
                    if (++grTick >= grStep) { grTick = 0; limGrSum += grLim.exchange (0.0f); compGrSum += grComp.exchange (0.0f); ++grN; }
                }
                secondsCaptured = (double) count / sr;
                if (got == 0)
                {
                    if (state.load() == computing) { compute(); state = done; return; }
                    wait (20);
                }
            }
        }

        void analyseFrame()
        {
            for (int i = 0; i < kN; ++i)
            {
                const float w = win[(size_t) i];
                fM[(size_t) i] = 0.5f * (frL[(size_t) i] + frR[(size_t) i]) * w;
                fS[(size_t) i] = 0.5f * (frL[(size_t) i] - frR[(size_t) i]) * w;
            }
            std::fill (fM.begin() + kN, fM.end(), 0.0f); std::fill (fS.begin() + kN, fS.end(), 0.0f);
            fft->performFrequencyOnlyForwardTransform (fM.data());
            fft->performFrequencyOnlyForwardTransform (fS.data());
            std::array<double, MixReport::kZones> ze {};
            static const double zl[MixReport::kZones + 1] = { 20, 45, 120, 500, 2000, 5000, 10000, 20000 };
            double sib = 0, ref = 0;
            const double binHz = sr / kN;
            for (int k = 1; k <= kN / 2; ++k)
            {
                const double pm = (double) fM[(size_t) k] * fM[(size_t) k], ps = (double) fS[(size_t) k] * fS[(size_t) k];
                accM[(size_t) k] += pm; accS[(size_t) k] += ps;
                const double f = k * binHz, p = pm + ps;
                for (int z = 0; z < MixReport::kZones; ++z) if (f >= zl[z] && f < zl[z + 1]) { ze[(size_t) z] += p; break; }
                if (f >= 5000 && f < 9000) sib += p; else if (f >= 1000 && f < 4000) ref += p;
            }
            // trames silencieuses ignorées pour la dynamique
            double tot = 0; for (auto v : ze) tot += v;
            if (tot > 1e-6 && zoneFrames.size() < 40000)
            {
                std::array<float, MixReport::kZones> zf {};
                for (int z = 0; z < MixReport::kZones; ++z) zf[(size_t) z] = (float) (10.0 * std::log10 (ze[(size_t) z] + 1e-20));
                zoneFrames.push_back (zf);
                sibFrames.push_back ((float) (10.0 * std::log10 ((sib + 1e-20) / (ref + 1e-20))));
            }
            ++frames;
        }

        static float pct (std::vector<float> v, double q)
        {
            if (v.empty()) return 0;
            const size_t k = (size_t) std::clamp ((double) (v.size() - 1) * q, 0.0, (double) (v.size() - 1));
            std::nth_element (v.begin(), v.begin() + (long) k, v.end());
            return v[k];
        }

        void compute()
        {
            MixReport r;
            r.isOutput = outputMode.load(); r.sr = sr; r.seconds = (double) count / sr;
            r.valid = r.seconds > 8.0 && frames > 4;
            uint32_t h[lmix::Loudness::kBins], hs[lmix::Loudness::kBins];
            lmix::Loudness::snapshot (loud.hist, h); lmix::Loudness::snapshot (loud.histS, hs);
            r.integrated = lmix::Loudness::integrated (h);
            r.lra = lmix::Loudness::range (hs);
            r.tp = gainToDb (loud.tpMax + 1e-12);
            r.peakSample = gainToDb (peak + 1e-12);
            r.plr = r.tp - r.integrated;
            r.clipped = clipEvents;
            r.dc = (float) (std::max (std::abs (dcSum[0]), std::abs (dcSum[1])) / std::max<int64_t> (1, count));
            r.corr = (float) (cLR / std::sqrt (cLL * cRR + 1e-30));
            r.balanceDb = (float) (10.0 * std::log10 ((cRR + 1e-30) / (cLL + 1e-30)));
            r.monoLossDb = (float) -(10.0 * std::log10 (std::max (1e-6, (cLL + cRR + 2.0 * cLR) / (2.0 * (cLL + cRR) + 1e-30))));
            r.lowCorr = (float) (lLR / std::sqrt (lLL * lRR + 1e-30));
            // spectre moyen en 1/6 d'octave (puissance par bande proportionnelle : un bruit rose est plat)
            const double binHz = sr / kN;
            for (int b = 0; b < MixReport::kBands; ++b)
            {
                const double lo = 20.0 * std::pow (2.0, b / 6.0), hi = 20.0 * std::pow (2.0, (b + 1) / 6.0);
                const double pm = bandPower (accM, lo, hi, binHz, kN / 2), ps = bandPower (accS, lo, hi, binHz, kN / 2);
                r.ltas[(size_t) b] = (float) (10.0 * std::log10 ((pm + ps) / std::max (1, frames) + 1e-20));
                r.sideLtas[(size_t) b] = (float) (10.0 * std::log10 (ps / std::max (1, frames) + 1e-20));
            }
            // normalisation : maximum à 0 dB
            float mx = -1e9f; for (auto v : r.ltas) mx = std::max (mx, v);
            for (auto& v : r.ltas) v -= mx;
            for (auto& v : r.sideLtas) v -= mx;
            // tendance (régression linéaire dB / octave sur le cœur du spectre, 200 Hz - 8 kHz). Le grave et l'aigu en
            // étaient exclus : sinon une correction du grave inclinait elle-même la droite de référence et le grave
            // paraissait toujours aussi en retrait après avoir été remonté (le jugement se mordait la queue).
            double sx = 0, sy = 0, sxx = 0, sxy = 0; int nn = 0;
            for (int b = 0; b < MixReport::kBands; ++b)
            {
                const double f = MixReport::bandHz (b);
                if (f < 200 || f > 8000) continue;
                const double x = std::log2 (f / 1000.0), y = r.ltas[(size_t) b];
                sx += x; sy += y; sxx += x * x; sxy += x * y; ++nn;
            }
            const double slope = (nn * sxy - sx * sy) / std::max (1e-9, nn * sxx - sx * sx), icp = (sy - slope * sx) / std::max (1, nn);
            r.slope = slope;
            for (int b = 0; b < MixReport::kBands; ++b) r.trend[(size_t) b] = (float) (icp + slope * std::log2 (MixReport::bandHz (b) / 1000.0));
            // écart des zones à la tendance (moyenne en puissance), fréquence du maximum d'écart
            static const double zl[MixReport::kZones + 1] = { 20, 45, 120, 500, 2000, 5000, 10000, 20000 };
            for (int z = 0; z < MixReport::kZones; ++z)
            {
                double sum = 0; int c = 0; float best = -1e9f, bestHz = 0;
                for (int b = 0; b < MixReport::kBands; ++b)
                {
                    const double f = MixReport::bandHz (b);
                    if (f < zl[z] || f >= zl[z + 1] || f > sr * 0.45) continue;
                    const float d = r.ltas[(size_t) b] - r.trend[(size_t) b];
                    sum += d; ++c;
                    if (d > best) { best = d; bestHz = (float) f; }
                }
                r.zoneDev[(size_t) z] = c ? (float) (sum / c) : 0.0f;
                r.zonePeakHz[(size_t) z] = bestHz;
                std::vector<float> col; col.reserve (zoneFrames.size());
                for (auto& f : zoneFrames) col.push_back (f[(size_t) z]);
                r.zoneSpread[(size_t) z] = pct (col, 0.95) - pct (col, 0.10);
            }
            // résonances : pics étroits (1/12 d'octave autour du pic) au-dessus du spectre lissé à 1/2 octave, 150 Hz - 6 kHz
            {
                constexpr int kFine = 240;                // 1/24 d'octave de 20 Hz à 20 kHz
                std::vector<double> fine ((size_t) kFine, -200.0);
                for (int b = 0; b < kFine; ++b)
                {
                    const double lo = 20.0 * std::pow (2.0, b / 24.0), hi = 20.0 * std::pow (2.0, (b + 1) / 24.0);
                    const double p = bandPower (accM, lo, hi, binHz, kN / 2) + bandPower (accS, lo, hi, binHz, kN / 2);
                    fine[(size_t) b] = 10.0 * std::log10 (p * binHz / (hi - lo) + 1e-30);    // densité moyenne par raie
                }
                for (int b = 6; b < kFine - 6; ++b)
                {
                    const double f = 20.0 * std::pow (2.0, (b + 0.5) / 24.0);
                    if (f < 150 || f > 6000) continue;
                    double sm = 0; for (int k = -6; k <= 6; ++k) sm += fine[(size_t) (b + k)];
                    sm = (sm - fine[(size_t) b]) / 12.0;
                    const double d = fine[(size_t) b] - sm;
                    if (d > 5.0 && fine[(size_t) b] >= fine[(size_t) b - 1] && fine[(size_t) b] >= fine[(size_t) b + 1])
                        r.resonances.push_back ({ (float) f, (float) d });
                }
                std::sort (r.resonances.begin(), r.resonances.end(), [] (auto& a, auto& b) { return a.db > b.db; });
                if (r.resonances.size() > 3) r.resonances.resize (3);
            }
            // Side dans le grave (sous 120 Hz) par rapport au total
            {
                double ps = 0, pt = 0;
                for (int b = 0; b < MixReport::kBands; ++b) if (MixReport::bandHz (b) < 120)
                { ps += std::pow (10.0, r.sideLtas[(size_t) b] / 10.0); pt += std::pow (10.0, r.ltas[(size_t) b] / 10.0); }
                r.lowSideDb = (float) (10.0 * std::log10 (ps / (pt + 1e-30) + 1e-12));
                double ps2 = 0, pt2 = 0;
                for (int b = 0; b < MixReport::kBands; ++b) { ps2 += std::pow (10.0, r.sideLtas[(size_t) b] / 10.0); pt2 += std::pow (10.0, r.ltas[(size_t) b] / 10.0); }
                r.sideDb = (float) (10.0 * std::log10 (ps2 / (pt2 + 1e-30) + 1e-12));
            }
            // extrémités du spectre jugées par rapport à la pente locale du mix (et non à la droite globale,
            // que le grave et l'aigu quittent naturellement) : l'infra-grave prolonge la pente 50 - 250 Hz,
            // l'air prolonge la pente 2,5 - 9 kHz ; au-dessus de 16 kHz, rien n'est jugé (filtres des codecs, micros)
            {
                auto fitDev = [&] (double fitLo, double fitHi, double lo, double hi)
                {
                    double ax = 0, ay = 0, axx = 0, axy = 0; int m = 0;
                    for (int b = 0; b < MixReport::kBands; ++b)
                    {
                        const double f = MixReport::bandHz (b);
                        if (f < fitLo || f > fitHi || f > sr * 0.45) continue;
                        const double x = std::log2 (f), y = r.ltas[(size_t) b];
                        ax += x; ay += y; axx += x * x; axy += x * y; ++m;
                    }
                    if (m < 3) return 0.0f;
                    const double sl = (m * axy - ax * ay) / std::max (1e-9, m * axx - ax * ax), ic = (ay - sl * ax) / m;
                    double d = 0; int c = 0;
                    for (int b = 0; b < MixReport::kBands; ++b)
                    {
                        const double f = MixReport::bandHz (b);
                        if (f < lo || f >= hi || f > sr * 0.45) continue;
                        d += r.ltas[(size_t) b] - (ic + sl * std::log2 (f)); ++c;
                    }
                    return c ? (float) (d / c) : 0.0f;
                };
                r.zoneDev[0] = fitDev (50.0, 250.0, 25.0, 45.0);
                r.zoneDev[6] = fitDev (2500.0, 9000.0, 10000.0, 16000.0);
            }
            r.blkPk = blkPk; r.blkMs = blkMs; r.blkRaw = blkRaw; r.blkSc = blkSc;
            r.tpOffset = (float) std::max (0.0, r.tp - r.peakSample);
            r.transient = trN ? (float) (trAcc / trN) : 0.0f;
            r.sibilance = pct (sibFrames, 0.97) - pct (sibFrames, 0.50);
            r.limGrAvg = grN ? (float) (limGrSum / grN) : 0.0f;
            r.compGrAvg = grN ? (float) (compGrSum / grN) : 0.0f;
            if (r.isOutput && inputReport.valid)
            {
                auto zoneAvg = [] (const MixReport& m, double lo, double hi)
                { double s = 0; int c = 0; for (int b = 0; b < MixReport::kBands; ++b) { const double f = MixReport::bandHz (b); if (f >= lo && f < hi) { s += m.ltas[(size_t) b]; ++c; } } return c ? s / c : 0.0; };
                const double inBal = zoneAvg (inputReport, 30, 120) - zoneAvg (inputReport, 500, 4000);
                const double outBal = zoneAvg (r, 30, 120) - zoneAvg (r, 500, 4000);
                r.lowLossDb = (float) (inBal - outBal);
                r.transientLoss = (float) (inputReport.transient - (trN ? trAcc / trN : 0.0));
            }
            report = r;
        }
    };
}
