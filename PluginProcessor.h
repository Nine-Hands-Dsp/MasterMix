#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include "MasterDsp.h"
#include "MixAdvisor.h"
#include "engines/qmix/PluginProcessor.h"
#include "engines/lmix/PluginProcessor.h"
#include "engines/compmix/PluginProcessor.h"
#include "engines/premix/PluginProcessor.h"
#include "TruePeakGuard.h"
#include "NineHandsSize.h"

//==============================================================================
//  MasterMix (NINE HANDS | DSP) : suite de mastering en un seul plugin
//  ENTRÉE -> [CONSOLE (PreMix) · EQ (QMix + tonalité Baxandall) · COMP (CompMix opto -> VCA -> transfo)
//             · MULTI (CompMix multibande) · STÉRÉO (imageur) · SAT (bande)]  (ordre réglable)
//          -> LIMIT (LMix, true peak, dither) -> écoute (gain match, delta, mono / M / S, référence)
//==============================================================================
class MasterMixProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    MasterMixProcessor();
    ~MasterMixProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return juce::jmax (0, currentPreset.load()); }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //------------------------------------------------------------------ moteurs d'origine (même code audio que les plugins seuls)
    QmixProcessor eq;
    LmixProcessor lim;
    CompMixProcessor comp, multi;
    PreMixProcessor console;

    //------------------------------------------------------------------ paramètres de MasterMix (automatisables)
    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float pv (const char* id) const { return apvts.getRawParameterValue (id)->load (std::memory_order_relaxed); }
    void setParam (const juce::String& id, float realValue);                 // thread de messages
    static void setSubParam (juce::AudioProcessor& p, const juce::String& id, float realValue);

    //------------------------------------------------------------------ modules et ordre de la chaîne
    enum Module { mIn = 0, mConsole, mEq, mComp, mMulti, mStereo, mSat, mLimit, mOut, numModules };
    static constexpr int kMovable = 6;                       // CONSOLE .. SAT (l'entrée reste en tête, le limiteur et la sortie en fin)
    std::array<std::atomic<int>, kMovable> order;            // modules mConsole..mSat
    juce::String orderString() const;
    void setOrderFromString (const juce::String&);
    void moveModule (int fromSlot, int toSlot);              // thread de messages
    static const char* moduleOnParam (int m);
    bool moduleOn (int m) const;

    //------------------------------------------------------------------ mesures (thread audio -> interface, sans verrou)
    struct HistPoint { float inDb, outDb, grComp, grVca, grMb, grLim; };
    static constexpr int kHistRate = 100, kHistFifo = 4096;
    juce::AbstractFifo histFifo { kHistFifo };
    std::array<HistPoint, kHistFifo> histData {};
    int pullHistory (HistPoint* dst, int maxN);

    static constexpr int kScopeFifo = 8192;
    juce::AbstractFifo scopeFifo { kScopeFifo };
    std::array<std::pair<float, float>, kScopeFifo> scopeData {};
    int pullScope (std::pair<float, float>* dst, int maxN);

    std::atomic<float> inPeak[2], outPeak[2];
    std::atomic<float> vcaGr { 0.0f }, muGr { 0.0f }, corr { 1.0f }, sideRatio { 0.0f };
    lmix::Loudness loudOut, loudIn;
    std::atomic<float> momentary { -200.0f }, shortTerm { -200.0f }, truePeakMax { 0.0f }, matchDb { 0.0f };
    std::atomic<bool> resetMeters { false };
    // garde de crête vraie (après le limiteur) et dither de sortie (après la garde)
    mm::TruePeakGuard tpGuard;
    lmix::Dither outDither;
    std::atomic<float> guardGr { 0.0f };
    // mesures remises à zéro au démarrage de la lecture ; écoute au niveau de lecture des plateformes (cible choisie)
    std::atomic<bool> resetOnPlay { true }, normListen { false };
    std::atomic<float> normDb { 0.0f };
    bool wasPlaying = false; double normSm = 1.0; int normCount = 0;
    std::atomic<double> currentRate { 48000.0 };
    std::atomic<int> latencyNow { 0 };

    //------------------------------------------------------------------ morceau de référence (A/B à volume égal)
    bool loadReference (const juce::File& f, juce::String& error);           // thread de messages ; lecture et analyse en arrière-plan
    void clearReference();
    juce::String referenceName() const { const juce::SpinLock::ScopedLockType l (refLock); return refName; }
    bool hasReference() const { return refReady.load() || refLoading.load(); }
    std::atomic<float> refLufs { -200.0f };

    //------------------------------------------------------------------ analyse du mix et suggestions
    mm::MixAnalyzer analyzer;
    std::vector<mm::Suggestion> suggestions;               // thread de messages
    void startAnalysis (bool outputCheck);
    void finishAnalysis();
    bool pollAnalysis();                                     // thread de messages : true quand de nouvelles suggestions sont prêtes
    void applySuggestion (int index, bool record = true);
    void applyAll();
    // sonie ajoutée / retirée par la chaîne réglée à cet instant avant le limiteur (dB) ; perBlock : son gain bloc par bloc
    // (blocs de 2,5 ms du mix analysé), pour rejouer le limiteur derrière elle
    double chainGains (std::vector<float>* perBlock) const;
    double predictChainDb() const { return chainGains (nullptr); }
    static constexpr int kAnalogOs = 2;                     // étages VCA / Vari-Mu / transfo / bande : 2^2 = 4x
    int  analysisGeneration = 0;
    float targetLufs = -200.0f;                              // sonie visée par la dernière analyse du mix

    //------------------------------------------------------------------ annulation et historique des réglages (thread de messages)
    struct Snapshot { juce::String label; juce::Time when; juce::ValueTree state; std::vector<bool> applied; };
    std::vector<Snapshot> history;                           // le plus récent en dernier
    void pushHistory (const juce::String& label);            // mémorise l'état actuel avant un changement
    bool undo();                                             // revient à l'état d'avant la dernière action mémorisée
    void restoreHistory (int index);                         // revient à un état de l'historique
    juce::String undoLabel() const { return history.empty() ? juce::String() : history.back().label; }

    //------------------------------------------------------------------ avant / après : compare les réglages actuels à ceux d'avant la dernière action
    bool toggleCompare();                                    // false : rien à comparer (historique vide)
    void endCompare();                                       // revient aux réglages actuels (fait avant toute modification mémorisée)
    std::atomic<bool> comparing { false };

    //------------------------------------------------------------------ livraison (Streaming, CD, Vinyle) et contrôle qualité
    std::atomic<int> destination { 0 };
    mm::Delivery delivery() const { return mm::Delivery::get (destination.load()); }
    void applyDestination (int d);                           // plafond, true peak, dither, grave mono (vinyle)
    struct QcItem { juce::String name, value, advice; int state = 0; };   // 0 conforme, 1 à vérifier, 2 à corriger
    std::vector<QcItem> qualityCheck() const;                // d'après le dernier contrôle du master
    std::vector<mm::Suggestion> qualityAdvice() const;       // les points à revoir, en suggestions

    //------------------------------------------------------------------ référence : courbe de correspondance
    double referenceDistance() const;                        // écart moyen des spectres (dB), -1 si pas de comparaison possible

    //------------------------------------------------------------------ gain match par module : un module coupé garde le niveau qu'il donnait
    std::array<std::atomic<float>, numModules> moduleGainDb;

    //------------------------------------------------------------------ écoute : module seul, bande d'EQ seule, codec
    std::atomic<int> soloModule { -1 };                      // module écouté seul (les autres en bypass, latence conservée)
    std::atomic<int> soloBand { -1 };                        // bande d'EQ écoutée seule (filtre passe-bande à sa place M / S / L / R)
    std::atomic<int> codecMode { 0 };                        // 0 coupé, 1 MP3 128 kb/s, 2 AAC 256 kb/s (simulation)
    static const char* codecName (int m);
    std::atomic<float> codecTp { -200.0f };                  // true peak maximal après codec (dBTP)
    bool moduleActive (int m) const;                         // interrupteur du module et solo
    // Sécurité à l'export : pendant un rendu hors temps réel du DAW, les écoutes de contrôle (niveau égal, delta,
    // référence, mono / side, codec, module ou bande seule) sont ignorées : elles ne peuvent pas abîmer un export.
    std::atomic<bool> offlineNow { false };

    //------------------------------------------------------------------ référence analysée (comparaison sur l'écran de l'assistant)
    mm::MixReport refReport;                                 // valide quand refAnalysed
    std::atomic<bool> refAnalysed { false };
    std::atomic<float> refProgress { 0.0f };                 // -1 : référence trop courte
    std::atomic<bool> uiRefOverlay { true }, uiAlbum { false };   // affichage de l'assistant
    std::vector<mm::Suggestion> referenceAdvice() const;     // pistes pour se rapprocher de la référence

    //------------------------------------------------------------------ mode album (fichier partagé par les instances de chaque titre)
    struct AlbumTrack { juce::String id, name; double lufs = -200, plr = 0, lra = 0, tp = -200, slope = 0; std::array<float, mm::MixReport::kZones> zones {}; juce::Time when; };
    juce::String albumName { juce::String::fromUTF8 ("Album") }, trackId, trackName;
    static juce::File albumFolder();
    juce::File albumFile() const { return albumFolder().getChildFile (juce::File::createLegalFileName (albumName) + ".json"); }
    std::vector<AlbumTrack> readAlbum() const;
    bool addToAlbum (juce::String& why);                     // le dernier contrôle du master de ce titre
    std::vector<mm::Suggestion> albumAdvice (const std::vector<AlbumTrack>& tracks) const;
    void updateTrackProperties (const TrackProperties& p) override { if (p.name.has_value()) trackName = *p.name; }
    mm::MixReport outputReport;                              // dernier contrôle du master

    //------------------------------------------------------------------ rapport de séance (PDF) et sauvegarde du mastering cachée dans le PDF
    juce::MemoryBlock buildReportPdf (const juce::String& title);   // Report.cpp
    juce::String reportTitle() const { return info.title.isNotEmpty() ? info.title : trackName.isNotEmpty() ? trackName : presetName; }
    // informations de la fiche de master, saisies avant l'enregistrement du PDF
    struct ReportInfo { juce::String number, title, artist, album, label, engineer; };
    ReportInfo info;                                                  // titre, artiste, label : par instance (projet)
    static juce::String savedEngineer();                              // nom de l'ingénieur : mémorisé pour toutes les séances
    static void setSavedEngineer (const juce::String&);
    juce::StringArray appliedLog;                            // suggestions appliquées pendant la séance (heure, titre)
    std::vector<mm::Suggestion> mixSuggestions;              // suggestions de l'analyse du mix, gardées après « Contrôler le master »
    bool suggestionsAreMaster = false;
    // dosage des corrections de l'analyse du mix (50 à 125 %) : force des EQ, de la glue, de la couleur, de la largeur
    std::atomic<int> dosage { 100 };
    // bilan du contrôle du master : chaque correction appliquée, sa mesure avant et après
    struct BilanLine { juce::String title, before, after; int verdict = 0; };
    std::vector<BilanLine> bilan;
    std::atomic<float> codecTpLast { -200.0f };              // dernière mesure après codec (pour le rapport)
    std::atomic<int> codecLast { 0 };
    juce::String refPath;                                    // fichier de la référence chargée
    juce::String makeSaveXml();
    static juce::ValueTree readSaveFromPdf (const juce::File& f, juce::String& error);
    static constexpr int kNumLoadGroups = 12;                // 0..7 modules, 8 ordre, 9 A et B, 10 référence, 11 album
    static const char* loadGroupName (int bit);
    void applySave (const juce::ValueTree& save, int mask, const juce::String& fileName);
    static float subValue (juce::AudioProcessor& p, const juce::String& id);
    static juce::String paramLabelFr (const juce::String& id, const juce::String& fallback);

    //------------------------------------------------------------------ comparaisons A / B (réglages complets)
    std::atomic<int> abSlot { 0 };
    void switchAB (int slot);                                // thread de messages

    //------------------------------------------------------------------ réglages de l'interface (enregistrés avec le projet)
    NineHandsSize::OwnSize ownSize;          // taille choisie pour cette fenêtre, enregistrée avec le projet
    std::atomic<int> glowIdx { 2 };          // 25 / 50 / 75 / 100 %
    std::atomic<int> targetIdx { 0 };
    std::atomic<int> selectedModule { mEq };
    std::atomic<int> selectedBand { -1 };
    std::atomic<int> newBandPlace { 0 };     // placement des nouvelles bandes d'EQ (stéréo / mid / side)
    std::atomic<int> currentPreset { 0 };
    std::atomic<bool> presetDirty { false };
    std::atomic<int> presetSerial { 0 };     // +1 à chaque preset chargé : son nom tout de suite, ni ligne d'état ni étoile
    juce::String presetName { "Neutre" };

    //------------------------------------------------------------------ presets
    // un seul réglage d'usine, « Neutre » : MasterMix part du mix analysé, pas de presets
    void loadFactoryPreset (int index);
    juce::ValueTree saveFullTree() const;
    // keepListening : annulation, A / B, rechargement d'un PDF : Power et les écoutes (niveau égal, delta, mono, référence)
    // restent comme ils sont ; à l'ouverture d'un projet, tout est remis comme enregistré
    void loadFullTree (const juce::ValueTree& t, bool keepListening);

    //------------------------------------------------------------------ MIDI Learn (aucun CC par défaut)
    static constexpr int kMaxParams = 96;
    std::atomic<int> learnParam { -1 };
    std::atomic<int> ccMap[128];
    std::atomic<int> lastLearnedCc { -1 };
    int  paramIndexOf (const juce::String& id) const;
    int  ccForParam (int paramIndex) const;
    void clearMidiFor (int paramIndex);
    std::atomic<int> midiActivity { 0 };

private:
    void timerCallback() override;
    std::atomic<float> pendingValue[kMaxParams];
    std::atomic<bool>  pendingSet[kMaxParams];
    std::atomic<int>   ccMin[128], ccMax[128];

    // liens paramètre MasterMix <-> paramètre d'un moteur (même plage : valeurs normalisées identiques)
    struct Link
    {
        juce::RangedAudioParameter* m = nullptr; juce::RangedAudioParameter* s = nullptr;
        std::atomic<float> lastM { -1.0f }, lastS { -1.0f };
    };
    std::vector<std::unique_ptr<Link>> links;
    void addLink (const char* masterId, juce::AudioProcessor& p, const char* subId);
    void syncLinksAudio();
    void syncLinksMessage();
    void forceMasterToSubs();
    // interrupteurs des modules -> « power » des moteurs
    void applyPowers();
    float lastPow[5] { -1, -1, -1, -1, -1 };

    int totalLatency() const;
    juce::MidiBuffer noMidi;

    double sr = 48000.0, osRate = 192000.0;                // osRate : étages analogiques suréchantillonnés (4x)
    int maxBlock = 512;
    mm::InputStage input;
    mm::ToneStage tone;
    mm::VcaComp vca;
    mm::VariMu varimu;
    mm::Transformer xfmr;
    mm::Tape tape;
    mm::Imager imager;
    std::unique_ptr<juce::dsp::Oversampling<float>> satOs, compOs;
    int satLatency = 0, compLatency = 0;
    // étages coupés remplacés par un retard exact : suréchantillonnage des étages analogiques et de la bande,
    // moteurs de la console, de l'opto et de la multibande (l'EQ et le limiteur restent calculés : analyseur, mesures)
    mm::StageGate gateCompOs, gateSatOs, gateConsole, gateOpto, gateMulti;

    // chemin sec retardé (bypass global, delta, gain match)
    juce::AudioBuffer<float> dry;
    int dryPos = 0;
    double powerSm = 1.0, matchSm = 1.0, deltaSm = 0.0;
    double eIn = 0.0, eOut = 0.0;                          // énergies à long terme (niveau égal, référence)
    double corrLR = 0, corrLL = 1e-9, corrRR = 1e-9, msM = 1e-9, msS = 0;
    int histCount = 0;
    float histIn = -120, histOut = -120;
    int scopeDecim = 0;

    // référence
    mutable juce::SpinLock refLock;
    juce::AudioBuffer<float> refBuf;
    juce::String refName;
    std::atomic<bool> refReady { false }, refLoading { false }, refReload { false };
    double refRate = 0.0;                                  // fréquence d'échantillonnage à laquelle la référence a été convertie
    int refPos = 0;
    double refSm = 0.0;

    // A / B, avant / après
    juce::ValueTree abState[2], compareState;

    // gain match par module : sonie (pondération K) avant et après chaque module, moyennée sur quelques secondes
    struct KPoint
    {
        mm::Biquad s[2], h[2];
        void prepare (double fs) { for (int c = 0; c < 2; ++c) { s[c].kShelf (fs); h[c].kHighPass (fs); s[c].reset(); h[c].reset(); } }
        double measure (const float* L, const float* R, int n)
        {
            double e = 0;
            for (int i = 0; i < n; ++i) { const double l = h[0].tick (s[0].tick (L[i])), r = h[1].tick (s[1].tick (R[i])); e += l * l + r * r; }
            return e / juce::jmax (1, n);
        }
    };
    KPoint modK[kMovable + 1];
    double modIn[numModules] {}, modOut[numModules] {}, modComp[numModules] {};
    bool modMatchWas = false;

    // écoute codec (simulation de la bande passante de l'encodeur) et bande d'EQ seule
    mm::CodecSim codecSim;
    lmix::Loudness loudCodec;
    int lastCodec = 0;
    juce::AudioBuffer<float> preEq;
    mm::Biquad bandBp[2];
    double bandF = -1, bandQ = -1; int bandPlace = -1;

    // analyse hors temps réel de la référence
    std::unique_ptr<juce::Thread> refJob;
    mm::MixAnalyzer refAnalyzer;
    void startReferenceJob (const juce::File& f);
    void bandSolo (float* L, float* R, int n, int band);   // thread audio

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterMixProcessor)
};
