// Copie importée par tools/import_engines.py (moteur seul, sans interface) : ne pas modifier ici
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include "EqMath.h"
#include "ChannelGroups.h"
#include "ConsoleColour.h"
#include "DynModel.h"
#include "LinearBank.h"
#include "NaturalPhase.h"
#include "CharacterStage.h"
#include "../../NineHandsSize.h"

//==============================================================================
//  QMix (NINE HANDS | DSP) : égaliseur paramétrique 24 bandes
//  Zero Latency / Analog / Linear Phase, bandes dynamiques
//==============================================================================
class QmixProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    QmixProcessor();
    ~QmixProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;   // contournement par l'hôte : latence compensée

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return false; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override { return juce::jmax (0, currentPreset.load()); }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //------------------------------------------------------------------ paramètres
    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static juce::String bandId (int band, const char* what) { return "b" + juce::String (band + 1) + "_" + what; }

    struct BandParams
    {
        std::atomic<float>* used = nullptr, *on = nullptr, *type = nullptr, *freq = nullptr, *gain = nullptr,
                          *q = nullptr, *slope = nullptr, *place = nullptr, *dyn = nullptr, *thresh = nullptr, *range = nullptr,
                          *dynauto = nullptr, *attack = nullptr, *release = nullptr,
                          *speakers = nullptr, *scExt = nullptr, *scFilt = nullptr, *scLow = nullptr, *scHigh = nullptr, *scAud = nullptr,
                          *spec = nullptr, *dens = nullptr, *tilt = nullptr;
    };
    BandParams bandParam[qmix::kNumBands];
    std::atomic<float>* outParam = nullptr, *powerParam = nullptr, *scaleParam = nullptr, *colorParam = nullptr, *characterParam = nullptr;
    bool colourActive() const { return phaseMode.load() == qmix::analog && analogFlavour.load() != qmix::flavourClean && colorParam->load() > 0.05f; }

    // valeur réelle d'une bande (lue par l'interface)
    struct BandValues
    {
        bool used = false, on = true, dyn = false, threshAuto = false; int type = 0, place = 0;
        float slope = 12, slopePos = 0.2f;                // pente en dB/oct (position 0..1 du réglage)
        float freq = 1000, gain = 0, q = 1, thresh = -20, threshPos = 0.6666667f, range = 0, attack = 0.5f, release = 0.5f;
        unsigned speakers = qmix::spkAll;
        bool spectral = false;                            // agit zone par zone (Spectral) au lieu d'un seul bloc
    };
    BandValues bandValues (int b) const;
    // enceintes choisies pour la bande ; en mono et en stéréo le réglage Speakers est sans effet
    unsigned speakersOf (int b) const { return chans.channels > 2 ? qmix::speakerMask ((int) bandParam[b].speakers->load()) : (unsigned) qmix::spkAll; }
    int channelCount() const { return chans.channels; }
    unsigned speakersPresent() const { return chans.present; }
    void setBandParam (int band, const char* what, float realValue);       // thread de messages uniquement
    int  createBand (float freq, float gain, int type);                     // renvoie l'index de la bande, -1 si plus de place
    void deleteBand (int band);
    void resetExtras (int band);                                            // side chain et spectral d'une bande : valeurs d'usine

    //------------------------------------------------------------------ mode de traitement (paramètres de l'hôte, non automatisables)
    // se lit et s'écrit comme un entier atomique ; l'écriture passe par le paramètre (thread de messages)
    struct ChoiceSetting
    {
        juce::RangedAudioParameter* param = nullptr;
        std::atomic<float>* raw = nullptr;
        int load() const { return (int) std::lround (raw->load()); }
        void operator= (int v) { param->setValueNotifyingHost (param->convertTo0to1 ((float) v)); }
    };
    ChoiceSetting phaseMode;                         // Zero Latency / Analog / Linear Phase
    ChoiceSetting lpQuality;                         // Low / Medium / High / Very High / Maximum
    std::atomic<int> analogFlavour { qmix::flavourClean };   // caractère du mode Analog : Clean / Crisp / Vintage
    // une bande spectrale demande le moteur Linear Phase (résolution Medium) ; hors du mode Linear Phase, elle seule y passe
    bool spectralWanted() const;
    bool spectralBand (int band) const;
    // résolution du moteur Linear Phase en service, -1 s'il ne sert pas
    int engineQuality() const { return phaseMode.load() == qmix::linearPhase ? lpQuality.load() : spectralWanted() ? (int) qmix::lpMedium : -1; }
    int currentLatency() const;                      // latence annoncée à l'hôte (échantillons)
    int shortLatency() const;                        // sa part hors du moteur Linear Phase
    // la bande agit-elle vraiment en dynamique dans le mode en cours ? (Linear Phase : jusqu'à High)
    bool dynamicsAvailable() const { const int q = engineQuality(); return q < 0 || qmix::linearDynamics (q); }

    //------------------------------------------------------------------ bandes dynamiques : gain dynamique actuel (dB), lu par l'interface
    std::atomic<float> dynDb[qmix::kNumBands];

    // bandes spectrales : gain de chaque zone (amplitude), pour dessiner la courbe en direct ; count = 0 : rien à montrer
    struct ZoneView { std::atomic<int> count { 0 }, serial { 0 }; std::atomic<float> low { 20.0f }, high { 20000.0f }, gain[qmix::SpectralBand::kMaxZones]; };
    ZoneView zoneView[qmix::kNumBands];

    //------------------------------------------------------------------ analyseur (thread audio -> interface, sans verrou)
    static constexpr int kFifoSize = 1 << 15;
    struct Fifo
    {
        juce::AbstractFifo fifo { kFifoSize };
        std::vector<float> data = std::vector<float> ((size_t) kFifoSize, 0.0f);
        void push (const float* x, int n);
        int  pull (float* dst, int n);
    };
    Fifo preFifo, postFifo;
    std::atomic<double> currentRate { 48000.0 };
    std::atomic<bool> prepared { false };

    //------------------------------------------------------------------ réglages de l'interface (enregistrés avec le projet)
    NineHandsSize::OwnSize ownSize;          // taille choisie pour cette fenêtre, le temps de la session
    std::atomic<int> analyzerMode { 1 };    // 0 off, 1 post, 2 pre + post
    std::atomic<int> rangeIdx { 1 };        // ±6 / ±12 / ±24 / ±30 dB
    std::atomic<int> glowIdx { 2 };         // 25 / 50 / 75 / 100 %
    std::atomic<int> currentPreset { 0 };
    std::atomic<bool> presetDirty { false };
    std::atomic<int> presetSerial { 0 };     // +1 à chaque preset ou projet chargé : son nom tout de suite, ni ligne d'état ni étoile
    juce::String presetName { "Flat" };

    //------------------------------------------------------------------ presets
    struct FactoryBand { int type; float freq, gain, q; int slope = 3; int place = 0; bool dyn = false; float thresh = -24.0f, range = -6.0f; };
    struct FactoryPreset { const char* name; std::vector<FactoryBand> bands; float out = 0.0f; };
    static const std::vector<FactoryPreset>& factoryPresets();
    void loadFactoryPreset (int index);
    juce::ValueTree savePresetTree() const;
    void loadPresetTree (const juce::ValueTree& t, const juce::String& name);
    void migrateOldState (juce::ValueTree& t, int fmt);
    void migrateOldPreset (juce::ValueTree& t, int fmt);

    //------------------------------------------------------------------ MIDI Learn (aucun CC par défaut)
    static constexpr int kMaxParams = 800;
    std::atomic<int> learnParam { -1 };
    std::atomic<int> ccMap[128];
    std::atomic<int> lastLearnedCc { -1 };
    int  paramIndexOf (const juce::String& id) const;
    int  ccForParam (int paramIndex) const;
    void clearMidiFor (int paramIndex);
    std::atomic<int> midiActivity { 0 };

private:
    void timerCallback() override;          // file MIDI -> setValueNotifyingHost ; latence (thread de messages)
    std::atomic<float> pendingValue[kMaxParams];
    std::atomic<bool>  pendingSet[kMaxParams];
    std::atomic<int>   ccMin[128], ccMax[128];

    //------------------------------------------------------------------ moteur IIR (Zero Latency / Analog)
    // un filtre de bande : sections, états, et valeurs de la dernière conception
    struct BandFilter
    {
        qmix::SectionCoeffs c[qmix::kMaxSections], cPrev[qmix::kMaxSections];
        qmix::SvfState st[qmix::kMaxChannels][qmix::kMaxSections];
        int n = 0, sinceSelect = 0;
        double dFreq = -1, dGain = 0, dQ = 0, dSlope = -1;
        int kinds[qmix::kMaxSections];                     // Analog : façon d'apparier chaque section (choix réutilisé)
        double kFreq = -1, kGain = 0, kQ = 0;              // valeurs du dernier choix
        bool ramp = false;
        void reset() { for (auto& ch : st) for (auto& s : ch) s.reset(); }
        void restart() { reset(); dFreq = -1; kFreq = -1; n = 0; }
    };
    struct BandDsp
    {
        BandFilter base, full;                             // bande à son gain ; bande dynamique au bout de sa plage (GAIN + RANGE)
        int lastType = -1, lastSlope = -1, lastMode = -1;
        double sFreq = 1000, sGain = 0, sQ = 1, sRange = 0, amt = 0;   // valeurs lissées
        bool primed = false;
        // bande dynamique
        qmix::DynDetector det;
        qmix::DynSettings ds;
        double dynMix = 0.0;                               // 0 = statique, 1 = dynamique (fondu à l'activation)
        double tFreq = -1, tQ = -1, tAtk = -1, tRel = -1, fFreq = -1, fQ = -1, fLow = -1, fHigh = -1; int tType = -1, fType = -1;   // derniers calculs du détecteur
        double action = 0.0;                               // passage moyen vers « full » dans le bloc (Natural Phase)
        void reset() { base.reset(); full.reset(); }
        void stop() { base.restart(); full.restart(); det.reset(); primed = false; amt = dynMix = 0.0; lastType = -1; }
    };
    BandDsp dsp[qmix::kNumBands];
    // un bloc : canaux du trajet audio, entrée du plugin (écoutée par les bandes dynamiques), side chain externe (nul si absent)
    struct Io { double* const* x; const double* const* in; const double* const* ext; int extChannels; };
    void runBands (const Io& io, int n, int mode, bool split);          // split : les bandes spectrales sont dans le moteur Linear Phase
    void designFilter (BandFilter& f, int type, double freq, double gain, double q, double slopeDb, int designMode, int flavour, bool freshStart);
    void updateDetector (int band, int type, double freq, double q, double range);
    void detect (int band, int place, unsigned speakers, const Io& io, int start, int n, double* g);
    // signaux écoutés par une bande, selon son emplacement, ses enceintes et le side chain ; x : canaux, t : place pour Mid / Side
    int gather (int band, int place, unsigned speakers, const Io& io, int start, int n, const double** x, double (*t)[64]) const;
    std::vector<double> work[qmix::kMaxChannels], trig[qmix::kMaxChannels], ext[qmix::kMaxChannels], late[qmix::kMaxChannels], lateExt[qmix::kMaxChannels];   // trajet audio en double précision ; entrée ; side chain
    qmix::ChannelLayout chans;                             // canaux en service, rangés par paires
    double sScale = 1.0;
    bool fresh = true;

    //------------------------------------------------------------------ phase linéaire
    class FirDesigner;
    std::unique_ptr<FirDesigner> designer;
    qmix::LinearBank* engine = nullptr;                               // utilisé par le fil audio
    std::atomic<qmix::LinearBank*> newEngine { nullptr }, retired[4];  // échange avec le fil d'arrière-plan
    void retireEngine();
    void runLinear (const Io& io, int n, bool split);
    float hopGain[qmix::kNumBands] = {};                 // action des bandes dynamiques au début du pas en cours
    int activeMode = -1, activeEngine = -1, activeCharacter = 0, fadeIn = 0;

    //------------------------------------------------------------------ Natural Phase, Character, écoute du side chain
    void runNatural (int n);
    qmix::NaturalBand natural[qmix::kNumBands];
    qmix::NaturalCorrector corrector[qmix::kMaxChannels];
    int naturalAge = 0;
    juce::uint32 naturalKey[qmix::kMaxChannels] = {};
    qmix::CharacterStage character;
    qmix::DelayLines dryShort, listenShort;              // retard du chemin sec et de l'écoute hors du moteur Linear Phase
    int  auditionBand() const;                           // bande dont on écoute le side chain, -1 si aucune
    void audition (int band, const Io& io, int numCh, int n);
    std::vector<double> listen[qmix::kMaxChannels];
    qmix::DetectorFilter listenFilter;
    qmix::SvfState listenState[qmix::kMaxChannels][2];
    int listenBand = -1; double listenMix = 0.0;

    qmix::ConsoleColour colour;
    double colorSmooth = 0.5;
    juce::AudioBuffer<float> dryBuf;
    double outSmooth = 1.0, powerSmooth = 1.0;
    double sr = 48000.0;
    int maxBlock = 512;
    std::vector<float> monoTmp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (QmixProcessor)
};
