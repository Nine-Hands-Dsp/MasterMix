// Copie importée par tools/import_engines.py (moteur seul, sans interface) : ne pas modifier ici
#include "PluginProcessor.h"
#include "PluginProcessor.h"

using namespace juce;

//==============================================================================

static const double kOldSlopes[9] = { 6, 12, 18, 24, 30, 36, 48, 72, 96 };   // anciens crans de pente (formats 1 et 2)

//------------------------------------------------------------------ textes des réglages (mêmes formats que l'affichage du plugin)
static String qmix_slopeText (float pos)
{
    const double db = qmix::slopeDbFromPos (pos);
    if (qmix::isBrickwall (db)) return "Brickwall";
    const double r = std::round (db);
    if (std::abs (db - r) < 0.05 && ((int) r % 6) == 0) return String ((int) r) + " dB/oct";
    return String (db, 1) + " dB/oct";
}
static float qmix_slopeFromText (const String& t)
{
    if (t.trim().startsWithIgnoreCase ("brick")) return 1.0f;
    return (float) qmix::slopePosFromDb (t.getDoubleValue());
}
static String qmix_threshText (float pos)
{
    if (qmix::threshIsAuto (pos)) return "Auto";
    return String (qmix::threshDbFromPos (pos), 1) + " dB";
}
static float qmix_threshFromText (const String& t)
{
    if (t.trim().startsWithIgnoreCase ("auto")) return 1.0f;
    return (float) qmix::threshPosFromDb (t.getDoubleValue());
}
static String qmix_pctText (float v)
{
    const double p = v * 100.0;
    if (p >= 99.995) return "100%";
    return String (p, p < 10.0 ? 2 : 1) + "%";
}

static NormalisableRange<float> logRange (float lo, float hi)
{
    return NormalisableRange<float> (lo, hi,
        [] (float a, float b, float v) { return a * std::pow (b / a, v); },
        [] (float a, float b, float x) { return std::log (x / a) / std::log (b / a); });
}

static String hzText (float v, int)
{
    if (v >= 1000.0f) return String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz";
    return String (v, v < 100.0f ? 2 : 1) + " Hz";
}

static String qText (float v, int) { return String (v, 3); }

AudioProcessorValueTreeState::ParameterLayout QmixProcessor::createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    StringArray types, slopes, places;
    for (int t = 0; t < qmix::numTypes; ++t) types.add (qmix::typeName (t));
    for (int p = 0; p < qmix::numPlacements; ++p) places.add (qmix::placementName (p));
    const auto dB = AudioParameterFloatAttributes().withLabel ("dB");

    l.add (std::make_unique<AudioParameterBool> (ParameterID { "power", 1 }, "Power", true));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "output", 1 }, "Output", NormalisableRange<float> (-36.0f, 36.0f, 0.01f), 0.0f, dB));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "color", 1 }, "Console Color", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f,
                                                  AudioParameterFloatAttributes().withLabel ("%")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "scale", 1 }, "Gain Scale", NormalisableRange<float> (0.0f, 200.0f, 0.1f), 100.0f,
                                                  AudioParameterFloatAttributes().withLabel ("%")));
    for (int b = 0; b < qmix::kNumBands; ++b)
    {
        const String n = "Band " + String (b + 1) + " ";
        auto grp = std::make_unique<AudioProcessorParameterGroup> ("band" + String (b + 1), "Band " + String (b + 1), "|");
        grp->addChild (std::make_unique<AudioParameterBool> (ParameterID { bandId (b, "used"), 1 }, n + "Used", false));
        grp->addChild (std::make_unique<AudioParameterBool> (ParameterID { bandId (b, "on"), 1 }, n + "Enabled", true));
        grp->addChild (std::make_unique<AudioParameterChoice> (ParameterID { bandId (b, "type"), 1 }, n + "Shape", types, 0));
        grp->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "freq"), 1 }, n + "Frequency", logRange (10.0f, 30000.0f), 1000.0f,
                                                              AudioParameterFloatAttributes().withStringFromValueFunction (hzText)));
        grp->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "gain"), 1 }, n + "Gain", NormalisableRange<float> (-30.0f, 30.0f, 0.01f), 0.0f, dB));
        grp->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "q"), 1 }, n + "Q", logRange (0.025f, 40.0f), 1.0f,
                                                              AudioParameterFloatAttributes().withStringFromValueFunction (qText)));
        grp->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "slope"), 1 }, n + "Slope", NormalisableRange<float> (0.0f, 1.0f), 0.2f,
                                                              AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return qmix_slopeText (v); })
                                                                                             .withValueFromStringFunction ([] (const String& t) { return qmix_slopeFromText (t); })));
        grp->addChild (std::make_unique<AudioParameterChoice> (ParameterID { bandId (b, "place"), 1 }, n + "Stereo Placement", places, 0));
        grp->addChild (std::make_unique<AudioParameterBool> (ParameterID { bandId (b, "dyn"), 1 }, n + "Dynamic", true));
        grp->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "thresh"), 1 }, n + "Threshold", NormalisableRange<float> (0.0f, 1.0f), 0.6666667f,
                                                              AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return qmix_threshText (v); })
                                                                                             .withValueFromStringFunction ([] (const String& t) { return qmix_threshFromText (t); })));
        grp->addChild (std::make_unique<AudioParameterChoice> (ParameterID { bandId (b, "dynauto"), 1 }, n + "Dynamics Auto", StringArray { "Dynamics Auto", "Dynamics Manual" }, 0));
        grp->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "attack"), 1 }, n + "Attack", NormalisableRange<float> (0.0f, 1.0f), 0.5f,
                                                              AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return qmix_pctText (v); })));
        grp->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "release"), 1 }, n + "Release", NormalisableRange<float> (0.0f, 1.0f), 0.5f,
                                                              AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return qmix_pctText (v); })));
        grp->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "range"), 1 }, n + "Dynamic Range", NormalisableRange<float> (-30.0f, 30.0f, 0.01f), 0.0f, dB));
        l.add (std::move (grp));
    }
    // mode de traitement : en fin de liste (les réglages existants gardent leur numéro), visible de l'hôte mais non automatisable (la latence change)
    StringArray modes, res;
    for (int m = 0; m < qmix::numModes; ++m) modes.add (qmix::modeName (m));
    for (int q = 0; q < qmix::numLinearQualities; ++q) res.add (qmix::linearQualityName (q));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "procmode", 1 }, "Processing Mode", modes, (int) qmix::analog, AudioParameterChoiceAttributes().withAutomatable (false)));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "procres", 1 }, "Processing Resolution", res, (int) qmix::lpMedium, AudioParameterChoiceAttributes().withAutomatable (false)));
    // 1.7.0 : à la suite, pour que les réglages existants gardent leur numéro
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "character", 1 }, "Character", StringArray { "Clean", "Subtle", "Warm" }, 0));
    StringArray speakers;
    for (int i = 0; i < qmix::kNumSpeakerChoices; ++i) speakers.add (qmix::speakerChoice (i).name);
    const auto pct = AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return qmix_pctText (v); });
    const auto hz = AudioParameterFloatAttributes().withStringFromValueFunction (hzText);
    for (int b = 0; b < qmix::kNumBands; ++b)
    {
        const String n = "Band " + String (b + 1) + " ";
        auto grp = std::make_unique<AudioProcessorParameterGroup> ("bandx" + String (b + 1), "Band " + String (b + 1) + " Side Chain / Spectral", "|");
        grp->addChild (std::make_unique<AudioParameterChoice> (ParameterID { bandId (b, "spk"), 1 }, n + "Speakers", speakers, 0));
        grp->addChild (std::make_unique<AudioParameterBool>  (ParameterID { bandId (b, "scext"), 1 }, n + "External Side Chain", false));
        grp->addChild (std::make_unique<AudioParameterBool>  (ParameterID { bandId (b, "scfilt"), 1 }, n + "Side Chain Filtering", false));
        grp->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "sclow"), 1 }, n + "Side Chain Low Frequency", logRange (10.0f, 20000.0f), 10.0f, hz));
        grp->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "schigh"), 1 }, n + "Side Chain High Frequency", logRange (10.0f, 20000.0f), 20000.0f, hz));
        grp->addChild (std::make_unique<AudioParameterBool>  (ParameterID { bandId (b, "scaud"), 1 }, n + "Side Chain Audition", false));
        grp->addChild (std::make_unique<AudioParameterBool>  (ParameterID { bandId (b, "spec"), 1 }, n + "Spectral Enabled", false));
        grp->addChild (std::make_unique<AudioParameterFloat> (ParameterID { bandId (b, "specdens"), 1 }, n + "Spectral Density", NormalisableRange<float> (0.0f, 1.0f), 0.5f, pct));
        grp->addChild (std::make_unique<AudioParameterBool>  (ParameterID { bandId (b, "spectilt"), 1 }, n + "Spectral Tilt", true));
        l.add (std::move (grp));
    }
    return l;
}

//==============================================================================
//  Phase linéaire : filtres fixes calculés sur un fil d'arrière-plan, moteur neuf quand la résolution change
//==============================================================================
class QmixProcessor::FirDesigner : public Thread
{
public:
    explicit FirDesigner (QmixProcessor& p) : Thread ("Qmix FIR designer"), proc (p) {}
    ~FirDesigner() override { stopThread (4000); }

    CriticalSection lock;                             // fil d'arrière-plan <-> prepareToPlay (jamais le fil audio)
    std::atomic<uint64> built { 0 };

    void run() override
    {
        while (! threadShouldExit())
        {
            {
                const ScopedLock sl (lock);
                collect();
                if (proc.prepared.load())
                {
                    if (proc.engineQuality() >= 0) update();
                    else if (auto* e = proc.newEngine.exchange (nullptr)) remove (e);        // mode quitté avant que le moteur serve
                }
            }
            wait (10);
        }
    }

    // réglages des filtres fixes (les bandes dynamiques n'y comptent que par leur présence)
    uint64 signature() const
    {
        uint64 h = 1469598103934665603ull;
        auto add = [&h] (double v) { uint64 u; std::memcpy (&u, &v, 8); h = (h ^ u) * 1099511628211ull; h ^= h >> 29; };
        const int quality = proc.engineQuality();
        const bool split = proc.phaseMode.load() != qmix::linearPhase;                 // seules les bandes spectrales passent par ici
        add (quality); add (split); add (proc.currentRate.load()); add (proc.scaleParam->load()); add (proc.chans.channels);
        for (int b = 0; b < qmix::kNumBands; ++b)
        {
            const auto v = proc.bandValues (b);
            if (! v.used || ! v.on || (split && ! proc.spectralBand (b))) continue;
            add (b + 1);
            if (qmix::linearDynamics (quality) && qmix::dynActive (v.dyn, v.type, v.range)) continue;
            add (v.type); add (v.freq); add (v.gain); add (v.q); add (v.slope); add (v.place); add (v.speakers);
        }
        return h;
    }

    // moteur neuf avec son premier filtre : confié au fil audio, ou posé directement quand l'audio est arrêté
    void rebuild (bool direct)
    {
        const uint64 sig = signature();
        const int quality = jmax (0, proc.engineQuality());
        auto bank = std::make_unique<qmix::LinearBank>();
        for (int g = 0; g < proc.chans.groups; ++g)
        {
            bank->e.push_back (std::make_unique<qmix::LinearEngine> (quality, proc.currentRate.load(), proc.chans.g[g].pair() ? 2 : 1));
            auto& e = *bank->e.back();
            if (builder == nullptr || builder->N != e.N) builder = std::make_unique<qmix::LinearEngine::Builder> (e);
            auto* s = e.takeFree();
            if (! design (e, *s, g)) return;
            e.setInitial (s);
        }
        const int side = proc.getBusCount (true) > 1 ? proc.getChannelCountOfBus (true, 1) : 0;
        bank->prepareSpectral (jmax (proc.chans.channels, side));
        bank->dry.prepare (proc.chans.channels * 2 + side, bank->latency(), proc.maxBlock * 2);
        eng = bank.release();
        built = sig;
        if (direct) proc.engine = eng;
        else if (auto* old = proc.newEngine.exchange (eng)) delete old;
    }

    // audio arrêté : tout est libéré
    void dropAll()
    {
        collect();
        delete proc.newEngine.exchange (nullptr);
        delete std::exchange (proc.engine, nullptr);
        eng = nullptr; builder.reset(); built = 0; for (auto& t : taken) t = nullptr;
    }

private:
    QmixProcessor& proc;
    qmix::LinearBank* eng = nullptr;                  // dernier moteur créé (supprimé seulement ici)
    std::unique_ptr<qmix::LinearEngine::Builder> builder;
    qmix::LinearKernels* taken[qmix::kMaxChannels] = {};
    std::vector<double> H[4];

    void remove (qmix::LinearBank* e) { if (e == eng) { eng = nullptr; builder.reset(); built = 0; for (auto& t : taken) t = nullptr; } delete e; }
    void collect() { for (auto& r : proc.retired) if (auto* e = r.exchange (nullptr)) remove (e); }

    void update()
    {
        if (eng == nullptr || (*eng)[0].quality != jmax (0, proc.engineQuality()) || (*eng)[0].fs != proc.currentRate.load() || eng->size() != proc.chans.groups) { rebuild (false); return; }
        const uint64 sig = signature();
        if (sig == built.load()) return;
        bool all = true;
        for (int g = 0; g < eng->size(); ++g) { if (taken[g] == nullptr) taken[g] = (*eng)[g].takeFree(); all = all && taken[g] != nullptr; }
        if (! all) return;                            // les trois jeux servent encore : au prochain tour
        for (int g = 0; g < eng->size(); ++g) design ((*eng)[g], *taken[g], g);
        for (int g = 0; g < eng->size(); ++g) (*eng)[g].publish (std::exchange (taken[g], nullptr));
        built = sig;
    }

    bool design (const qmix::LinearEngine& e, qmix::LinearKernels& s, int group)
    {
        const int n = e.N / 2 + 1;
        const double scale = proc.scaleParam->load() * 0.01, df = e.fs / e.N;
        for (auto& h : H) h.assign ((size_t) n, 1.0);
        s.ms = s.lr = false; s.dynMask = 0;
        const bool split = proc.phaseMode.load() != qmix::linearPhase;
        for (int b = 0; b < qmix::kNumBands; ++b)
        {
            const auto v = proc.bandValues (b);
            if (! v.used || ! v.on || (split && ! proc.spectralBand (b)) || ! qmix::actsOn (proc.chans.g[group], v.speakers, v.place)) continue;
            if (qmix::linearDynamics (e.quality) && qmix::dynActive (v.dyn, v.type, v.range)) { s.dynMask |= 1u << b; continue; }
            const auto d = qmix::designAnalog (v.type, v.freq, v.gain * scale, v.q, v.slope);
            const int place = e.channels > 1 ? v.place : (int) qmix::stereo;
            if (place == qmix::mid || place == qmix::side) s.ms = true;
            if (place == qmix::left || place == qmix::right) s.lr = true;
            if (place == qmix::stereo || place == qmix::left)  qmix::multiplyAnalogMag (d, df, H[0].data(), n);
            if (place == qmix::stereo || place == qmix::right) qmix::multiplyAnalogMag (d, df, H[1].data(), n);
            if (place == qmix::mid)  qmix::multiplyAnalogMag (d, df, H[2].data(), n);
            if (place == qmix::side) qmix::multiplyAnalogMag (d, df, H[3].data(), n);
            if (threadShouldExit() && isThreadRunning()) return false;
        }
        const float* m[4];
        for (int j = 0; j < 4; ++j) { for (int k = 0; k < n; ++k) s.mag[j][(size_t) k] = (float) H[j][(size_t) k]; m[j] = s.mag[j].data(); }
        builder->makeSet (m, s, e.channels > 1);
        return true;
    }
};

//==============================================================================
QmixProcessor::QmixProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                                       .withInput ("Side Chain", AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "QMIX", createLayout())
{
    phaseMode.param = apvts.getParameter ("procmode"); phaseMode.raw = apvts.getRawParameterValue ("procmode");
    lpQuality.param = apvts.getParameter ("procres");  lpQuality.raw = apvts.getRawParameterValue ("procres");
    for (auto& r : retired) r = nullptr;
    for (int b = 0; b < qmix::kNumBands; ++b)
    {
        auto& p = bandParam[b];
        p.used   = apvts.getRawParameterValue (bandId (b, "used"));
        p.on     = apvts.getRawParameterValue (bandId (b, "on"));
        p.type   = apvts.getRawParameterValue (bandId (b, "type"));
        p.freq   = apvts.getRawParameterValue (bandId (b, "freq"));
        p.gain   = apvts.getRawParameterValue (bandId (b, "gain"));
        p.q      = apvts.getRawParameterValue (bandId (b, "q"));
        p.slope  = apvts.getRawParameterValue (bandId (b, "slope"));
        p.place  = apvts.getRawParameterValue (bandId (b, "place"));
        p.dyn    = apvts.getRawParameterValue (bandId (b, "dyn"));
        p.thresh = apvts.getRawParameterValue (bandId (b, "thresh"));
        p.range  = apvts.getRawParameterValue (bandId (b, "range"));
        p.dynauto = apvts.getRawParameterValue (bandId (b, "dynauto"));
        p.attack  = apvts.getRawParameterValue (bandId (b, "attack"));
        p.release = apvts.getRawParameterValue (bandId (b, "release"));
        p.speakers = apvts.getRawParameterValue (bandId (b, "spk"));
        p.scExt  = apvts.getRawParameterValue (bandId (b, "scext"));
        p.scFilt = apvts.getRawParameterValue (bandId (b, "scfilt"));
        p.scLow  = apvts.getRawParameterValue (bandId (b, "sclow"));
        p.scHigh = apvts.getRawParameterValue (bandId (b, "schigh"));
        p.scAud  = apvts.getRawParameterValue (bandId (b, "scaud"));
        p.spec   = apvts.getRawParameterValue (bandId (b, "spec"));
        p.dens   = apvts.getRawParameterValue (bandId (b, "specdens"));
        p.tilt   = apvts.getRawParameterValue (bandId (b, "spectilt"));
        dynDb[b] = 0.0f;
    }
    outParam   = apvts.getRawParameterValue ("output");
    powerParam = apvts.getRawParameterValue ("power");
    scaleParam = apvts.getRawParameterValue ("scale");
    colorParam = apvts.getRawParameterValue ("color");
    characterParam = apvts.getRawParameterValue ("character");

    for (int i = 0; i < 128; ++i) { ccMap[i] = -1; ccMin[i] = 127; ccMax[i] = 0; }
    for (int i = 0; i < kMaxParams; ++i) { pendingValue[i] = 0.0f; pendingSet[i] = false; }
    jassert (getParameters().size() <= kMaxParams);
    designer = std::make_unique<FirDesigner> (*this);
    designer->startThread (Thread::Priority::low);
    startTimerHz (60);
}

QmixProcessor::~QmixProcessor()
{
    stopTimer();
    designer->stopThread (4000);
    designer->dropAll();
    designer.reset();
}

bool QmixProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    // du mono au 9.1.6, même format en entrée et en sortie ; side chain : absent, mono, stéréo ou au format de la piste
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (in != out || out.isDisabled() || out.size() > qmix::kMaxChannels || out.getAmbisonicOrder() >= 0) return false;
    const auto sc = l.getChannelSet (true, 1);
    return sc.isDisabled() || sc == AudioChannelSet::mono() || sc == AudioChannelSet::stereo() || sc == out;
}

double QmixProcessor::getTailLengthSeconds() const
{
    const int q = engineQuality();
    return ((q >= 0 ? (double) qmix::linearLength (q, jmax (1.0, sr)) : 0.0) + (phaseMode.load() == qmix::naturalPhase ? (double) qmix::kNaturalTaps : 0.0)) / jmax (1.0, sr);
}

bool QmixProcessor::spectralWanted() const
{
    for (const auto& p : bandParam)
        if (p.used->load() > 0.5f && p.spec->load() > 0.5f && p.dyn->load() > 0.5f && qmix::hasSpectral ((int) p.type->load())) return true;
    return false;
}

bool QmixProcessor::spectralBand (int b) const
{
    const auto& p = bandParam[b];
    return p.used->load() > 0.5f && p.on->load() > 0.5f && p.spec->load() > 0.5f && p.dyn->load() > 0.5f && qmix::hasSpectral ((int) p.type->load());
}

int QmixProcessor::shortLatency() const
{
    const int mode = phaseMode.load();
    return (mode == qmix::naturalPhase ? qmix::kNaturalLatency : 0) + qmix::CharacterStage::latencyFor ((int) characterParam->load(), mode == qmix::linearPhase);
}

int QmixProcessor::currentLatency() const
{
    const int q = engineQuality();
    return (q >= 0 ? qmix::linearLatency (q, jmax (1.0, currentRate.load())) : 0) + shortLatency();
}

void QmixProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const ScopedLock sl (designer->lock);
    prepared = false;
    sr = sampleRate;
    maxBlock = jmax (64, samplesPerBlock);
    currentRate = sampleRate;
    chans.set (getChannelLayoutOfBus (false, 0));
    dryBuf.setSize (qmix::kMaxChannels, maxBlock * 2);
    monoTmp.assign ((size_t) maxBlock * 2, 0.0f);
    for (int c = 0; c < qmix::kMaxChannels; ++c) for (auto* v : { &work[c], &trig[c], &ext[c], &late[c], &lateExt[c], &listen[c] }) v->assign ((size_t) maxBlock * 2, 0.0);
    for (int b = 0; b < qmix::kNumBands; ++b) { dsp[b].stop(); dsp[b].tType = dsp[b].fType = -1; dynDb[b] = 0.0f; }
    sScale = scaleParam->load() * 0.01;
    outSmooth = Decibels::decibelsToGain ((double) outParam->load());
    colour.prepare (sampleRate);
    colour.setMixTime (0.02);
    colorSmooth = colorParam->load() * 0.01;
    powerSmooth = powerParam->load() > 0.5f ? 1.0 : 0.0;
    fadeIn = 0; fresh = true;                                              // premier bloc : réglages en place tout de suite, sans fondu
    activeMode = phaseMode.load(); activeEngine = engineQuality(); activeCharacter = (int) characterParam->load();
    character.prepare (sampleRate);
    for (auto& f : corrector) f.prepare();
    for (auto& b : natural) b.used = false;
    for (auto& k : naturalKey) k = 0xffffffffu;
    naturalAge = 0;
    dryShort.prepare (chans.channels, qmix::kNaturalLatency + 32, maxBlock * 2);
    listenShort.prepare (chans.channels, qmix::kNaturalLatency + 32, maxBlock * 2);
    listenBand = -1; listenMix = 0.0;
    designer->dropAll();
    if (activeEngine >= 0) designer->rebuild (true);                        // filtres prêts dès le premier bloc
    setLatencySamples (currentLatency());
    prepared = true;
}

//==============================================================================
QmixProcessor::BandValues QmixProcessor::bandValues (int b) const
{
    const auto& p = bandParam[b];
    BandValues v;
    v.used = p.used->load() > 0.5f; v.on = p.on->load() > 0.5f; v.dyn = p.dyn->load() > 0.5f;
    v.type = (int) p.type->load(); v.slopePos = p.slope->load(); v.slope = (float) qmix::slopeDbFromPos (v.slopePos); v.place = (int) p.place->load();
    v.freq = p.freq->load(); v.gain = p.gain->load(); v.q = p.q->load();
    v.threshPos = p.thresh->load(); v.thresh = (float) qmix::threshDbFromPos (v.threshPos); v.range = p.range->load();
    v.threshAuto = qmix::threshIsAuto (v.threshPos) || p.dynauto->load() < 0.5f;
    v.attack = p.attack->load(); v.release = p.release->load();
    v.speakers = speakersOf (b);
    v.spectral = p.spec->load() > 0.5f && qmix::hasSpectral (v.type);
    return v;
}

void QmixProcessor::setBandParam (int band, const char* what, float realValue)
{
    if (auto* p = apvts.getParameter (bandId (band, what)))
        p->setValueNotifyingHost (p->convertTo0to1 (realValue));
    presetDirty = true;
}

// side chain et spectral d'une bande : valeurs d'usine
void QmixProcessor::resetExtras (int band)
{
    static const char* ids[] = { "spk", "scext", "scfilt", "sclow", "schigh", "scaud", "spec", "specdens", "spectilt" };
    for (auto* id : ids) if (auto* p = apvts.getParameter (bandId (band, id))) p->setValueNotifyingHost (p->getDefaultValue());
}

int QmixProcessor::createBand (float freq, float gain, int type)
{
    static const char* ids[] = { "type", "freq", "gain", "q", "slope", "place", "on", "dyn", "thresh", "range", "dynauto", "attack", "release",
                                 "spk", "scext", "scfilt", "sclow", "schigh", "scaud", "spec", "specdens", "spectilt" };
    for (int b = 0; b < qmix::kNumBands; ++b)
        if (bandParam[b].used->load() < 0.5f)
        {
            for (auto* id : ids) if (auto* p = apvts.getParameter (bandId (b, id))) p->beginChangeGesture();
            setBandParam (b, "type", (float) type);
            setBandParam (b, "freq", freq);
            setBandParam (b, "gain", qmix::hasGain (type) ? gain : 0.0f);
            setBandParam (b, "q", 1.0f);                       // Q = 1 : cloche d'une octave, coupe Butterworth
            setBandParam (b, "slope", 0.2f);                   // 12 dB/oct
            setBandParam (b, "place", 0.0f);
            setBandParam (b, "on", 1.0f);
            setBandParam (b, "dyn", 1.0f);                     // dynamique prête, sans effet tant que RANGE = 0
            setBandParam (b, "thresh", 0.6666667f);            // -20 dB
            setBandParam (b, "range", 0.0f);
            setBandParam (b, "dynauto", 0.0f);                 // seuil automatique
            setBandParam (b, "attack", 0.5f);
            setBandParam (b, "release", 0.5f);
            resetExtras (b);
            setBandParam (b, "used", 1.0f);
            for (auto* id : ids) if (auto* p = apvts.getParameter (bandId (b, id))) p->endChangeGesture();
            return b;
        }
    return -1;
}

void QmixProcessor::deleteBand (int band)
{
    if (band < 0 || band >= qmix::kNumBands) return;
    setBandParam (band, "used", 0.0f);
}

//==============================================================================
void QmixProcessor::Fifo::push (const float* x, int n)
{
    int s1, n1, s2, n2;
    fifo.prepareToWrite (n, s1, n1, s2, n2);
    if (n1 > 0) std::copy (x, x + n1, data.begin() + s1);
    if (n2 > 0) std::copy (x + n1, x + n1 + n2, data.begin() + s2);
    fifo.finishedWrite (n1 + n2);
}

int QmixProcessor::Fifo::pull (float* dst, int n)
{
    int s1, n1, s2, n2;
    fifo.prepareToRead (jmin (n, fifo.getNumReady()), s1, n1, s2, n2);
    if (n1 > 0) std::copy (data.begin() + s1, data.begin() + s1 + n1, dst);
    if (n2 > 0) std::copy (data.begin() + s2, data.begin() + s2 + n2, dst + n1);
    fifo.finishedRead (n1 + n2);
    return n1 + n2;
}

//==============================================================================
//  Bandes IIR (Zero Latency / Analog)
//  Tout le trajet est en double précision. Chaque bande est traitée par blocs de 64 échantillons,
//  section par section (boucles serrées), et ses coefficients sont interpolés échantillon par
//  échantillon quand un réglage bouge : aucun bruit de zipper, même en automation rapide.
//==============================================================================
// rampe entre deux jeux de coefficients : on interpole g et k (fréquence et amortissement du filtre à
// variables d'état), jamais directement a1 / a2 / a3, pour que chaque échantillon soit un vrai filtre stable
static inline qmix::SectionCoeffs lerpCoeffs (const qmix::SectionCoeffs& a, const qmix::SectionCoeffs& b, double t) noexcept
{
    qmix::SectionCoeffs c = b;
    const double g = a.g + t * (b.g - a.g), k = a.k + t * (b.k - a.k);
    c.a1 = 1.0 / (1.0 + g * (g + k)); c.a2 = g * c.a1; c.a3 = g * c.a2;
    c.m0 = a.m0 + t * (b.m0 - a.m0); c.m1 = a.m1 + t * (b.m1 - a.m1); c.m2 = a.m2 + t * (b.m2 - a.m2);
    return c;
}

// une section sur un bloc, coefficients fixes ou interpolés (rampe linéaire de c0 vers c1)
static inline void runSection (double* y, int len, const qmix::SectionCoeffs& c0, const qmix::SectionCoeffs& c1, bool ramp, qmix::SvfState& st) noexcept
{
    double ic1 = st.ic1, ic2 = st.ic2;
    const double inv = 1.0 / len;
    if (c1.firstOrder)
    {
        for (int i = 0; i < len; ++i)
        {
            const double t = (i + 1) * inv;
            const double gg = ramp ? c0.g + t * (c1.g - c0.g) : c1.g;
            const double G = gg / (1.0 + gg);
            const double m0 = ramp ? c0.m0 + t * (c1.m0 - c0.m0) : c1.m0;
            const double m2 = ramp ? c0.m2 + t * (c1.m2 - c0.m2) : c1.m2;
            const double x = y[i];
            const double v = (x - ic1) * G;
            const double lp = v + ic1;
            ic1 = lp + v;
            y[i] = m0 * x + m2 * lp;
        }
    }
    else if (! ramp)
    {
        const double a1 = c1.a1, a2 = c1.a2, a3 = c1.a3, m0 = c1.m0, m1 = c1.m1, m2 = c1.m2;
        for (int i = 0; i < len; ++i)
        {
            const double x = y[i];
            const double v3 = x - ic2;
            const double v1 = a1 * ic1 + a2 * v3;
            const double v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;
            y[i] = m0 * x + m1 * v1 + m2 * v2;
        }
    }
    else
    {
        for (int i = 0; i < len; ++i)
        {
            const auto c = lerpCoeffs (c0, c1, (i + 1) * inv);
            const double x = y[i];
            const double v3 = x - ic2;
            const double v1 = c.a1 * ic1 + c.a2 * v3;
            const double v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;
            y[i] = c.m0 * x + c.m1 * v1 + c.m2 * v2;
        }
    }
    st.ic1 = ic1; st.ic2 = ic2;
}

// conception d'un filtre de bande, seulement si un réglage a bougé
void QmixProcessor::designFilter (BandFilter& f, int type, double freq, double gain, double q, double slopeDb, int designMode, int flavour, bool freshStart)
{
    f.ramp = false;
    ++f.sinceSelect;
    if (f.dFreq >= 0 && freq == f.dFreq && std::abs (gain - f.dGain) <= 0.002 && q == f.dQ && std::abs (slopeDb - f.dSlope) <= 1.0e-4) return;
    // Analog : le choix de la meilleure façon d'apparier chaque section (coûteux) n'est refait que si la
    // bande a nettement bougé, et au plus toutes les 20 ms ; entre deux, la même façon est réutilisée.
    const bool moved = f.kFreq < 0 || std::abs (std::log (freq / f.kFreq)) > 0.12 || std::abs (gain - f.kGain) > 1.5 || std::abs (std::log (q / f.kQ)) > 0.15;
    const bool reselect = f.kFreq < 0 || (moved && f.sinceSelect >= jmax (1, (int) (0.02 * sr / 64)));
    if (reselect) { f.kFreq = freq; f.kGain = gain; f.kQ = q; f.sinceSelect = 0; }
    const auto des = qmix::design (type, freq, gain, q, slopeDb, sr, designMode, f.kinds, ! reselect, flavour);
    f.ramp = ! freshStart && f.n == des.n && f.dFreq >= 0;
    for (int s = 0; s < des.n; ++s) { f.cPrev[s] = f.c[s]; f.c[s].from (des.s[s]); }
    f.n = des.n;
    f.dFreq = freq; f.dGain = gain; f.dQ = q; f.dSlope = slopeDb;
}

// réglages du détecteur d'une bande dynamique (recalculés seulement s'ils ont bougé)
void QmixProcessor::updateDetector (int b, int type, double freq, double q, double range)
{
    auto& p = bandParam[b];
    auto& d = dsp[b];
    if (! qmix::hasQ (type)) q = 1.0;
    const double thrPos = p.thresh->load();
    const bool automatic = p.dynauto->load() < 0.5f;                    // Dynamics Auto : seuil, attaque et retour automatiques
    const double atk = automatic ? 0.5 : p.attack->load(), rel = automatic ? 0.5 : p.release->load();
    const bool freeFilter = p.scFilt->load() > 0.5f && ! automatic;     // filtre du side chain : celui de la bande, ou libre entre deux fréquences (seuil manuel)
    const double low = freeFilter ? (double) p.scLow->load() : 0.0, high = freeFilter ? (double) p.scHigh->load() : 0.0;
    if (type != d.fType || freq != d.fFreq || q != d.fQ || low != d.fLow || high != d.fHigh)
    {
        if (type != d.fType || (d.fLow > 0.0) != freeFilter) d.det.resetFilter();
        if (freeFilter) d.ds.filter.setFree (low, high, sr); else d.ds.filter.setBand (type, freq, q, sr);
        d.fType = type; d.fFreq = freq; d.fQ = q; d.fLow = low; d.fHigh = high;
    }
    const auto span = qmix::dynSpan (type, freq, q);                       // les temps restent ceux de la bande, même avec le filtre libre
    if (type != d.tType || freq != d.tFreq || q != d.tQ || atk != d.tAtk || rel != d.tRel)
    {
        d.ds.setTimes (qmix::dynTimes (span, atk, rel), sr);
        d.tType = type; d.tFreq = freq; d.tQ = q; d.tAtk = atk; d.tRel = rel;
    }
    d.ds.autoThresh = automatic || qmix::threshIsAuto (thrPos);
    d.ds.thresh = jmax (-72.0, qmix::threshDbFromPos (thrPos));                            // plancher réel du détecteur
    d.ds.range = std::abs (range);
    d.ds.knee = qmix::dynKnee (span, range);
}

// une bande écoute l'entrée du plugin (ou le side chain externe) à son emplacement ; le canal le plus fort commande tous les autres
int QmixProcessor::gather (int b, int place, unsigned speakers, const Io& io, int start, int n, const double** x, double (*t)[64]) const
{
    int count = 0;
    jassert (n <= 64);
    auto add = [&] (const double* l, const double* r)
    {
        switch (r != nullptr ? place : (int) qmix::stereo)
        {
            case qmix::left:  x[count++] = l; break;
            case qmix::right: x[count++] = r; break;
            case qmix::mid:   for (int i = 0; i < n; ++i) t[count][i] = 0.5 * (l[i] + r[i]); x[count] = t[count]; ++count; break;
            case qmix::side:  for (int i = 0; i < n; ++i) t[count][i] = 0.5 * (l[i] - r[i]); x[count] = t[count]; ++count; break;
            default:          x[count++] = l; if (r != nullptr) x[count++] = r; break;
        }
    };
    if (bandParam[b].scExt->load() > 0.5f)
    {
        for (int c = 0; c < io.extChannels; c += 2) add (io.ext[c] + start, c + 1 < io.extChannels ? io.ext[c + 1] + start : nullptr);
    }
    else
        for (int k = 0; k < chans.groups; ++k)
            if (const auto& gr = chans.g[k]; qmix::actsOn (gr, speakers, place)) add (io.in[gr.a] + start, gr.pair() ? io.in[gr.b] + start : nullptr);
    return count;
}

void QmixProcessor::detect (int b, int place, unsigned speakers, const Io& io, int start, int n, double* g)
{
    double t[qmix::kMaxChannels][64];
    const double* x[qmix::kMaxChannels];
    const int count = gather (b, place, speakers, io, start, n, x, t);
    dsp[b].det.process (x, count, n, dsp[b].ds, g);
}

void QmixProcessor::runBands (const Io& io, int n, int mode, bool split)
{
    const double scale = scaleParam->load() * 0.01;
    constexpr int kSub = 64;
    const double aSm  = 1.0 - std::exp (-(double) kSub / (0.025 * sr));   // ~25 ms
    const double aAmt = 1.0 - std::exp (-(double) kSub / (0.012 * sr));   // ~12 ms
    const int designMode = mode == qmix::zeroLatency ? qmix::zeroLatency : qmix::analog;
    const int flavour = mode == qmix::analog ? analogFlavour.load() : (int) qmix::flavourClean;
    const int modeKey = designMode * 10 + flavour;        // un changement de caractère = fondu court, comme un changement de forme
    auto smoothScale = [&] (double& s) { s += (scale - s) * aSm; if (std::abs (s - scale) < 1.0e-5) s = scale; };

    double x0[kSub], x1[kSub], y0[kSub], y1[kSub], f0[kSub], g[kSub], w[kSub];

    for (int b = 0; b < qmix::kNumBands; ++b)
    {
        auto& p = bandParam[b];
        auto& d = dsp[b];
        const int type  = (int) p.type->load();
        const double rng = (double) p.range->load();
        const bool isDyn = qmix::dynActive (p.dyn->load() > 0.5f, type, rng);
        const bool away = split && spectralBand (b);                           // cette bande est dans le moteur Linear Phase
        const bool active = p.used->load() > 0.5f && p.on->load() > 0.5f && ! away;
        const double slopeDb = qmix::slopeDbFromPos (p.slope->load());
        const int slope = qmix::slopeKey (type, slopeDb);
        const int place = (int) p.place->load();
        const unsigned speakers = speakersOf (b);
        const double tf = (double) p.freq->load(), tg = (double) p.gain->load(), tq = (double) p.q->load();

        if (! active && d.amt < 1.0e-5)
        {
            if (d.primed) d.stop();
            if (! away) dynDb[b] = 0.0f;
            continue;
        }
        if (! d.primed) { d.stop(); d.sFreq = tf; d.sGain = tg; d.sQ = tq; d.sRange = rng; d.primed = true; d.lastType = type; d.lastSlope = slope; d.lastMode = modeKey; d.dynMix = isDyn ? 1.0 : 0.0; if (fresh && active) d.amt = 1.0; }

        const bool shapeChange = type != d.lastType || slope != d.lastSlope || modeKey != d.lastMode;
        const double targetAmt = (active && ! shapeChange) ? 1.0 : 0.0;
        bool pending = shapeChange;                                // tant que le fondu n'est pas fini, l'ancienne structure (forme et pente) reste en place
        double sc = sScale;

        for (int start = 0; start < n; start += kSub)
        {
            const int len = jmin (kSub, n - start);
            const double amtPrev = d.amt;
            d.amt += (targetAmt - d.amt) * aAmt;
            bool justReset = false;
            if (shapeChange && d.amt < 1.0e-3) { d.lastType = type; d.lastSlope = slope; d.lastMode = modeKey; d.base.restart(); d.full.restart(); d.amt = 0.0; justReset = true; pending = false; }
            d.sFreq *= std::pow (tf / d.sFreq, aSm);
            d.sQ    *= std::pow (tq / d.sQ, aSm);
            d.sGain += (tg - d.sGain) * aSm;
            if (std::abs (d.sFreq / tf - 1.0) < 1.0e-5) d.sFreq = tf;             // arrivée exacte : plus aucun recalcul
            if (std::abs (d.sQ / tq - 1.0) < 1.0e-5) d.sQ = tq;
            if (std::abs (d.sGain - tg) < 1.0e-4) d.sGain = tg;
            smoothScale (sc);
            const double slopeNow = pending && d.base.dFreq >= 0 ? d.base.dSlope : slopeDb;
            const bool gainType = qmix::hasGain (d.lastType);

            // bande dynamique : deux filtres fixes (à GAIN et à GAIN + RANGE), le détecteur dose le passage de l'un à l'autre
            const double mixPrev = d.dynMix;
            const double mixTarget = isDyn && gainType ? 1.0 : 0.0;
            d.dynMix += (mixTarget - d.dynMix) * aAmt;
            if (std::abs (d.dynMix - mixTarget) < 1.0e-4) d.dynMix = mixTarget;
            const bool dynNow = gainType && (d.dynMix > 0.0 || mixPrev > 0.0);
            double span = 0.0;                                                     // écart de gain entre les deux filtres (dB)
            if (dynNow)
            {
                if (isDyn) { d.sRange += (rng - d.sRange) * aSm; if (std::abs (d.sRange - rng) < 1.0e-4) d.sRange = rng; }
                updateDetector (b, d.lastType, d.sFreq, d.sQ, d.sRange);
                detect (b, place, speakers, io, start, len, g);
                const double lim = jlimit (-30.0, 30.0, d.sGain + d.sRange) - d.sGain, maxDyn = std::abs (lim);   // gain total limité à ±30 dB
                span = lim * sc * d.amt;
                if (std::abs (span) > 1.0e-6)
                {
                    const double c = std::log (10.0) / 20.0 * span / maxDyn, inv = 1.0 / (std::exp (c * maxDyn) - 1.0);
                    for (int i = 0; i < len; ++i)
                    {
                        const double mix = mixPrev + (d.dynMix - mixPrev) * (i + 1) / len;
                        w[i] = g[i] <= 1.0e-7 ? 0.0 : mix * (std::exp (c * jmin (g[i], maxDyn)) - 1.0) * inv;
                    }
                }
                else std::fill (w, w + len, 0.0);
                d.action = w[len - 1];
                if (! away) dynDb[b] = (float) ((lim < 0 ? -1.0 : 1.0) * jmin (g[len - 1], maxDyn) * sc * d.dynMix);
            }
            else if ((! away && dynDb[b].load() != 0.0f) || d.det.peak != 0.0 || d.full.n > 0) { d.det.reset(); d.full.restart(); if (! away) dynDb[b] = 0.0f; d.action = 0.0; }

            //---------------------------------------------------------- coefficients (seulement si un réglage a bougé)
            const double gNow = gainType ? d.sGain * sc * d.amt : 0.0;
            designFilter (d.base, d.lastType, d.sFreq, gNow, d.sQ, slopeNow, designMode, flavour, justReset);
            if (dynNow) designFilter (d.full, d.lastType, d.sFreq, gNow + span, d.sQ, slopeNow, designMode, flavour, justReset);
            const double wet0 = gainType ? 1.0 : (justReset ? 0.0 : amtPrev), wet1 = gainType ? 1.0 : d.amt;

            //---------------------------------------------------------- filtrage
            auto runFilter = [len] (BandFilter& f, double* y, int ch)
            {
                for (int s = 0; s < f.n; ++s) runSection (y, len, f.ramp ? f.cPrev[s] : f.c[s], f.c[s], f.ramp, f.st[ch][s]);
            };
            auto runChannel = [&] (const double* xin, double* yout, int ch)
            {
                std::copy (xin, xin + len, yout);
                runFilter (d.base, yout, ch);
                if (dynNow)
                {
                    std::copy (xin, xin + len, f0);
                    runFilter (d.full, f0, ch);
                    for (int i = 0; i < len; ++i) yout[i] += w[i] * (f0[i] - yout[i]);
                }
                if (wet0 != 1.0 || wet1 != 1.0)
                    for (int i = 0; i < len; ++i)
                    {
                        const double wt = wet0 + (wet1 - wet0) * (i + 1) / len;
                        yout[i] = xin[i] + wt * (yout[i] - xin[i]);
                    }
            };
            for (int k = 0; k < chans.groups; ++k)
            {
                const auto& gr = chans.g[k];
                if (! qmix::actsOn (gr, speakers, place)) continue;
                double* l = io.x[gr.a] + start;
                double* r = gr.pair() ? io.x[gr.b] + start : nullptr;
                switch (r != nullptr ? place : (int) qmix::stereo)
                {
                    case qmix::left:  runChannel (l, y0, gr.a); std::copy (y0, y0 + len, l); break;
                    case qmix::right: runChannel (r, y1, gr.b); std::copy (y1, y1 + len, r); break;
                    case qmix::mid:
                    case qmix::side:
                    {
                        for (int i = 0; i < len; ++i) { x0[i] = 0.5 * (l[i] + r[i]); x1[i] = 0.5 * (l[i] - r[i]); }
                        if (place == qmix::mid) { runChannel (x0, y0, gr.a); std::copy (y0, y0 + len, x0); }
                        else                    { runChannel (x1, y1, gr.b); std::copy (y1, y1 + len, x1); }
                        for (int i = 0; i < len; ++i) { l[i] = x0[i] + x1[i]; r[i] = x0[i] - x1[i]; }
                        break;
                    }
                    default:
                        runChannel (l, y0, gr.a); std::copy (y0, y0 + len, l);
                        if (r != nullptr) { runChannel (r, y1, gr.b); std::copy (y1, y1 + len, r); }
                        break;
                }
            }
        }
    }
    for (int start = 0; start < n; start += kSub) smoothScale (sScale);
    fresh = false;
}

//==============================================================================
//  Linear Phase : tout passe par le RIF ; les bandes dynamiques y entrent avec leur gain du moment
//==============================================================================
void QmixProcessor::retireEngine()
{
    if (engine == nullptr) return;
    for (auto& r : retired) { qmix::LinearBank* none = nullptr; if (r.compare_exchange_strong (none, engine)) { engine = nullptr; return; } }
}

void QmixProcessor::runLinear (const Io& io, int n, bool split)
{
    double g[64], t[qmix::kMaxChannels][64];
    const double* x[qmix::kMaxChannels];
    float shown[qmix::kNumBands] = {};
    const double scale = scaleParam->load() * 0.01;
    auto& bank = *engine;
    auto spectralOn = [&] (int b) { return ! bank.spectral.empty() && bandParam[b].spec->load() > 0.5f && qmix::hasSpectral ((int) bandParam[b].type->load()); };
    // plage réellement disponible : le gain total d'une bande reste entre -30 et +30 dB
    auto rangeOf = [&] (int b) { auto& p = bandParam[b]; const double gn = p.gain->load(); return p.dyn->load() > 0.5f ? jlimit (-30.0, 30.0, gn + p.range->load()) - gn : 0.0; };
    auto makeNode = [&] (int b, double action)
    {
        auto& p = bandParam[b];
        const bool sp = spectralOn (b);
        if (split && ! sp) return qmix::LinearEngine::Node { b, (int) qmix::bell, (int) qmix::stereo, 1000.0, 0.0, 1.0, 12.0 };   // bande déjà repartie : neutre
        const double gain = jlimit (-30.0, 30.0, (double) p.gain->load() + (sp ? 0.0 : action)) * scale;
        qmix::LinearEngine::Node node { b, (int) p.type->load(), (int) p.place->load(), (double) p.freq->load(), gain, (double) p.q->load(), qmix::slopeDbFromPos (p.slope->load()) };
        if (sp && bank.serial[b] != 0) { node.curve = bank.spectral[(size_t) b]->data(); node.serial = bank.serial[b]; }
        return node;
    };
    auto& first = bank[0];
    for (int pos = 0; pos < n;)
    {
        const int len = jmin (64, n - pos, first.spaceInHop());
        const uint32 mask = bank.dynMask();
        const bool hopStart = first.spaceInHop() == first.H;
        for (int b = 0; b < qmix::kNumBands; ++b)
        {
            const bool in = (mask & (1u << b)) != 0, sp = in && spectralOn (b);
            if (! sp && ! bank.spectral.empty() && bank.spectral[(size_t) b]->active()) { bank.spectral[(size_t) b]->reset(); bank.serial[b] = 0; zoneView[b].count = 0; }
            if (! in || (split && ! sp)) { hopGain[b] = 0.0f; if (! split && dsp[b].primed) { dsp[b].stop(); dynDb[b] = 0.0f; } continue; }
            auto& p = bandParam[b];
            if (sp)
            {
                if (! split && dsp[b].primed) dsp[b].stop();
                hopGain[b] = 0.0f;
                bank.spectral[(size_t) b]->push (x, gather (b, (int) p.place->load(), speakersOf (b), io, pos, len, x, t), len);
                continue;
            }
            const double rng = p.dyn->load() > 0.5f ? (double) p.range->load() : 0.0;
            dsp[b].primed = true;
            updateDetector (b, (int) p.type->load(), p.freq->load(), p.q->load(), rng);
            detect (b, (int) p.place->load(), speakersOf (b), io, pos, len, g);
            if (hopStart) hopGain[b] = (float) ((rng < 0 ? -1.0 : 1.0) * jmin (g[0], std::abs (rng)));
        }
        bool full = false;
        for (int k = 0; k < bank.size(); ++k) full = bank[k].push (io.x[chans.g[k].a] + pos, chans.g[k].pair() ? io.x[chans.g[k].b] + pos : nullptr, len);
        if (full)
        {
            for (int b = 0; b < qmix::kNumBands; ++b)
            {
                if (! (mask & (1u << b)) || ! spectralOn (b)) continue;
                auto& p = bandParam[b]; auto& s = *bank.spectral[(size_t) b];
                qmix::SpectralBand::Settings q;
                q.type = (int) p.type->load(); q.freq = p.freq->load(); q.q = qmix::hasQ (q.type) ? (double) p.q->load() : 1.0; q.slope = qmix::slopeDbFromPos (p.slope->load());
                q.range = rangeOf (b); q.gain = p.gain->load(); q.density = p.dens->load(); q.tilt = p.tilt->load() > 0.5f;
                const bool automatic = p.dynauto->load() < 0.5f;
                q.autoThresh = automatic || qmix::threshIsAuto (p.thresh->load()); q.thresh = qmix::threshDbFromPos (p.thresh->load());
                q.attack = automatic ? 0.5 : p.attack->load(); q.release = automatic ? 0.5 : p.release->load();
                s.analyse (q);
                const bool acts = s.makeCurve (scale);
                bank.serial[b] = acts ? jmax (1u, bank.serial[b] + 1) : 0u;
                dynDb[b] = s.deepestAction();
                auto& view = zoneView[b]; float low = 0, high = 0;
                if (acts || view.count.load() != 0) { const int zones = s.copyZones (view.gain, low, high); view.low = low; view.high = high; view.count = acts ? zones : 0; view.serial.fetch_add (1); }
            }
            for (int k = 0; k < bank.size(); ++k) bank[k].endHop (hopGain, shown, makeNode);
            if (! split) for (int b = 0; b < qmix::kNumBands; ++b) if ((mask & (1u << b)) && ! spectralOn (b)) dynDb[b] = (float) (shown[b] * scale);
        }
        pos += len;
    }
}

//==============================================================================
//  Natural Phase : le RIF correcteur de chaque groupe de canaux, refait dès qu'une bande bouge
//==============================================================================
void QmixProcessor::runNatural (int n)
{
    constexpr int kStep = 256;
    for (int pos = 0; pos < n;)
    {
        const int len = jmin (n - pos, kStep - naturalAge);
        if (naturalAge == 0)
        {
            uint32 changed = 0;
            for (int b = 0; b < qmix::kNumBands; ++b)
            {
                auto& d = dsp[b]; auto& f = d.base;
                const bool acts = d.primed && f.n > 0 && f.dFreq >= 0;
                const bool moved = acts ? natural[b].set (d.lastType, f, d.full, d.full.n > 0 ? d.action : 0.0, sr) : natural[b].clear();
                if (moved) changed |= 1u << b;
            }
            for (int k = 0; k < chans.groups; ++k)
            {
                uint32 key = 0;
                for (int b = 0; b < qmix::kNumBands; ++b) if (natural[b].used && qmix::actsOn (chans.g[k], speakersOf (b), (int) bandParam[b].place->load())) key |= 1u << b;
                if (corrector[k].busy() || (key == naturalKey[k] && (changed & key) == 0)) continue;
                static thread_local std::complex<double> p[4][qmix::kNaturalBins];
                bool ms = false, lr = false;
                for (auto& row : p) std::fill (row, row + qmix::kNaturalBins, std::complex<double> (1.0));
                for (int b = 0; b < qmix::kNumBands; ++b)
                {
                    if (! (key & (1u << b))) continue;
                    const int place = chans.g[k].pair() ? (int) bandParam[b].place->load() : (int) qmix::stereo;
                    auto by = [&] (int row) { for (int i = 0; i < qmix::kNaturalBins; ++i) p[row][i] *= natural[b].c[i]; };
                    if (place == qmix::stereo || place == qmix::left)  by (0);
                    if (place == qmix::stereo || place == qmix::right) by (1);
                    if (place == qmix::mid)  { by (2); ms = true; }
                    if (place == qmix::side) { by (3); ms = true; }
                    if (place == qmix::left || place == qmix::right) lr = true;
                }
                corrector[k].design (p, ms, lr, chans.g[k].pair());
                naturalKey[k] = key;
            }
        }
        for (int k = 0; k < chans.groups; ++k)
            corrector[k].process (work[chans.g[k].a].data() + pos, chans.g[k].pair() ? work[chans.g[k].b].data() + pos : nullptr, len);
        naturalAge = (naturalAge + len) % kStep;
        pos += len;
    }
}

//==============================================================================
//  Écoute du side chain : ce que le détecteur d'une bande entend, à la place du son
//==============================================================================
int QmixProcessor::auditionBand() const
{
    for (int b = 0; b < qmix::kNumBands; ++b)
        if (bandParam[b].scAud->load() > 0.5f && bandParam[b].used->load() > 0.5f && bandParam[b].dynauto->load() > 0.5f && qmix::canBeDynamic ((int) bandParam[b].type->load())) return b;
    return -1;
}

void QmixProcessor::audition (int b, const Io& io, int numCh, int n)
{
    auto& p = bandParam[b];
    const int type = (int) p.type->load(), place = (int) p.place->load();
    if (p.scFilt->load() > 0.5f && ! (p.spec->load() > 0.5f && qmix::hasSpectral (type))) listenFilter.setFree (p.scLow->load(), p.scHigh->load(), sr);
    else listenFilter.setBand (type, p.freq->load(), qmix::hasQ (type) ? (double) p.q->load() : 1.0, sr);
    if (b != listenBand) { for (auto& c : listenState) for (auto& s : c) s.reset(); listenBand = b; }
    const bool outside = p.scExt->load() > 0.5f;
    for (int c = 0; c < numCh; ++c)
    {
        double* y = listen[c].data();
        const double* x = outside ? (io.extChannels == 0 ? nullptr : io.ext[jmin (c, io.extChannels - 1)]) : io.in[c];
        if (x == nullptr) std::fill (y, y + n, 0.0); else std::copy (x, x + n, y);
    }
    for (int k = 0; k < chans.groups; ++k)
    {
        const auto& g = chans.g[k];
        if (! g.pair() || g.b >= numCh || place == qmix::stereo) continue;
        double* l = listen[g.a].data(); double* r = listen[g.b].data();
        for (int i = 0; i < n; ++i)
        {
            const double v = place == qmix::left ? l[i] : place == qmix::right ? r[i] : 0.5 * (l[i] + (place == qmix::mid ? r[i] : -r[i]));
            l[i] = r[i] = v;
        }
    }
    for (int c = 0; c < numCh; ++c) { double* y = listen[c].data(); for (int i = 0; i < n; ++i) y[i] = listenFilter.tick (y[i], listenState[c]); }
}

//==============================================================================
void QmixProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int numCh = jmin (chans.channels, buffer.getNumChannels());
    const int n = buffer.getNumSamples();
    if (n == 0 || numCh == 0) return;
    if (n > maxBlock * 2)                                       // bloc plus grand qu'annoncé : découpé, jamais d'allocation
    {
        for (int s0 = 0; s0 < n; s0 += maxBlock)
        {
            AudioBuffer<float> part (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), s0, jmin (maxBlock, n - s0));
            processBlock (part, midi);
        }
        return;
    }

    //-------------------------------------------------------------- MIDI : Learn + CC appris (file vers le thread de messages)
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (! m.isController()) continue;
        const int cc = m.getControllerNumber(), v = m.getControllerValue();
        const int lp = learnParam.load();
        if (lp >= 0)
        {
            for (auto& x : ccMap) if (x.load() == lp) x = -1;
            ccMap[cc] = lp; learnParam = -1; lastLearnedCc = cc;
            ccMin[cc] = v; ccMax[cc] = v;
        }
        const int pi = ccMap[cc].load();
        if (pi < 0 || pi >= kMaxParams) continue;
        if (v < ccMin[cc].load()) ccMin[cc] = v;
        if (v > ccMax[cc].load()) ccMax[cc] = v;
        const int lo = ccMin[cc].load(), hi = ccMax[cc].load();
        float x = (float) v / 127.0f;
        if (hi - lo >= 64) x = jlimit (0.0f, 1.0f, ((float) (v - lo) - 1.0f) / jmax (1.0f, (float) (hi - lo) - 2.0f));
        pendingValue[pi] = x;
        pendingSet[pi] = true;
        midiActivity.fetch_add (1);
    }
    midi.clear();

    float* L = buffer.getWritePointer (0);
    float* R = numCh > 1 ? buffer.getWritePointer (1) : nullptr;
    double* w[qmix::kMaxChannels]; const double* in[qmix::kMaxChannels]; const double* side[qmix::kMaxChannels];
    for (int c = 0; c < qmix::kMaxChannels; ++c) { w[c] = work[c].data(); in[c] = trig[c].data(); side[c] = ext[c].data(); }
    int sideCh = 0;                                                      // side chain externe : lu avant que la sortie s'écrive
    if (getBusCount (true) > 1 && getChannelCountOfBus (true, 1) > 0 && buffer.getNumChannels() >= getTotalNumInputChannels())
    {
        const auto sc = getBusBuffer (buffer, true, 1);
        sideCh = jmin (qmix::kMaxChannels, sc.getNumChannels());
        for (int c = 0; c < sideCh; ++c) { const float* x = sc.getReadPointer (c); double* y = ext[c].data(); for (int i = 0; i < n; ++i) y[i] = x[i]; }
    }

    //-------------------------------------------------------------- analyseur : entrée
    const int am = analyzerMode.load();
    if (am == 2)
    {
        for (int i = 0; i < n; ++i) monoTmp[(size_t) i] = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
        preFifo.push (monoTmp.data(), n);
    }

    const int mode = phaseMode.load();
    const int wanted = engineQuality();                                  // moteur Linear Phase : résolution demandée, -1 sans lui
    const bool engineOn = wanted >= 0, linear = mode == qmix::linearPhase, split = engineOn && ! linear;   // split : seules les bandes spectrales y passent
    const bool naturalMode = mode == qmix::naturalPhase;
    const int charMode = jlimit (0, 2, (int) characterParam->load());
    const int fadeLen = jmax (1, (int) (0.04 * sr));
    if (wanted != activeEngine || mode != activeMode)
    {
        if (engineOn != (activeEngine >= 0) || ! engineOn) { fadeIn = fadeLen; retireEngine(); }   // changement de mode : court fondu d'entrée
        else if (mode != activeMode) fadeIn = fadeLen;
        for (auto& d : dsp) d.stop();
        for (auto& f : corrector) f.reset();
        for (auto& b : natural) b.used = false;
        for (auto& k : naturalKey) k = 0xffffffffu;
        naturalAge = 0; dryShort.clear(); listenShort.clear(); character.reset();
    }
    activeMode = mode; activeEngine = wanted;
    if (charMode != activeCharacter) { activeCharacter = charMode; character.reset(); fadeIn = fadeLen; }
    if (engineOn)
    {
        // rendu hors temps réel (bounce) : on attend les filtres à jour, le fichier ne contient jamais un réglage en retard
        if (isNonRealtime() && designer->built.load() != designer->signature())
        {
            designer->notify();
            for (int k = 0; k < 4000 && designer->built.load() != designer->signature(); ++k) Thread::sleep (1);
        }
        if (newEngine.load() != nullptr)
            if (engine == nullptr || (retireEngine(), engine == nullptr)) { engine = newEngine.exchange (nullptr); fadeIn = fadeLen; }
    }
    const bool ready = ! engineOn || engine != nullptr;                    // sans moteur : silence (sinon un court passage non retardé)
    if (! ready) fadeIn = fadeLen;

    // chemin sec (Power), retardé de la latence
    const int extra = shortLatency();
    for (int c = 0; c < numCh; ++c)
    {
        dryBuf.copyFrom (c, 0, buffer, c, 0, n);
        if (engineOn && ready) engine->dry.run (dryBuf.getWritePointer (c), c, n, engine->latency());
        if (split) { const float* x = dryBuf.getReadPointer (c); double* y = late[c].data(); for (int i = 0; i < n; ++i) y[i] = x[i]; }     // entrée alignée sur la sortie du moteur
        dryShort.run (dryBuf.getWritePointer (c), c, n, extra);
    }
    dryShort.advance (n);

    //-------------------------------------------------------------- égalisation
    for (int c = 0; c < numCh; ++c) { const float* x = buffer.getReadPointer (c); for (int i = 0; i < n; ++i) w[c][i] = x[i]; std::copy_n (w[c], n, trig[c].data()); }
    const Io io { w, in, side, sideCh };
    if (engineOn && ready) runLinear (io, n, split);
    if (! linear && ready)
    {
        // les autres bandes suivent, dans leur mode ; elles écoutent l'entrée retardée d'autant
        const double* in2[qmix::kMaxChannels]; const double* side2[qmix::kMaxChannels];
        for (int c = 0; c < qmix::kMaxChannels; ++c) { in2[c] = late[c].data(); side2[c] = lateExt[c].data(); }
        if (split) for (int c = 0; c < sideCh; ++c) { std::copy_n (side[c], n, lateExt[c].data()); engine->dry.run (lateExt[c].data(), chans.channels * 2 + c, n, engine->latency()); }
        runBands (split ? Io { w, in2, side2, sideCh } : io, n, mode, split);
        if (naturalMode) runNatural (n);
    }

    //-------------------------------------------------------------- couleur de console (Analog CRISP / Vintage), après l'égalisation
    {
        const int fl = analogFlavour.load();
        const bool on = mode == qmix::analog && fl != qmix::flavourClean && colorParam->load() > 0.05f;
        colorSmooth += (colorParam->load() * 0.01 - colorSmooth) * jmin (1.0, (double) n / (0.03 * sr));
        if (on) colour.setup (fl == qmix::flavourCrisp ? qmix::ConsoleColour::crisp : qmix::ConsoleColour::vintage, colorSmooth);
        if (on || colour.mixLevel() > 1.0e-6)
            for (int i = 0; i < n; ++i)
            {
                for (int c = 0; c < numCh; ++c) w[c][i] = colour.process (w[c][i], c, on ? 1.0 : 0.0);
            }
    }

    //-------------------------------------------------------------- Character, puis écoute du side chain
    if (charMode != qmix::CharacterStage::clean)
    {
        float highest = 0.0f;
        for (const auto& p : bandParam)
            if (p.used->load() > 0.5f && p.on->load() > 0.5f && qmix::hasGain ((int) p.type->load())) highest = jmax (highest, p.gain->load());
        const double drive = qmix::CharacterStage::driveFor (highest * scaleParam->load() * 0.01);
        for (int c = 0; c < numCh; ++c) character.process (w[c], c, n, charMode, linear, drive);
    }
    const int aud = auditionBand();
    if (aud >= 0) audition (aud, io, numCh, n); else if (listenMix > 0.0) for (int c = 0; c < numCh; ++c) std::fill_n (listen[c].data(), n, 0.0);
    if (aud >= 0 || listenMix > 0.0)
    {
        const double step = 1.0 / (0.01 * sr), goal = aud >= 0 ? 1.0 : 0.0;
        double m = listenMix;
        for (int c = 0; c < numCh; ++c)
        {
            double* y = listen[c].data();
            if (engineOn && ready) engine->dry.run (y, chans.channels + c, n, engine->latency());
            listenShort.run (y, c, n, extra);
            m = listenMix;
            for (int i = 0; i < n; ++i) { m = goal > m ? jmin (goal, m + step) : jmax (goal, m - step); w[c][i] += m * (y[i] - w[c][i]); }
        }
        listenMix = m;
        listenShort.advance (n);
        if (listenMix <= 0.0) { listenBand = -1; listenShort.clear(); }
    }
    if (engineOn && ready) engine->dry.advance (n);

    //-------------------------------------------------------------- sortie + Power (fondu, sans clic)
    const double outT = Decibels::decibelsToGain ((double) outParam->load());
    const double pT = powerParam->load() > 0.5f ? 1.0 : 0.0;
    const double aO = 1.0 - std::exp (-1.0 / (0.02 * sr));
    for (int i = 0; i < n; ++i)
    {
        outSmooth += (outT - outSmooth) * aO;
        powerSmooth += (pT - powerSmooth) * aO;
        double fade = 1.0;
        if (! ready) fade = 0.0;
        else if (fadeIn > 0) { fade = 1.0 - (double) fadeIn / fadeLen; --fadeIn; }
        for (int c = 0; c < numCh; ++c)
        {
            const double wet = w[c][i];
            const double dryv = (double) dryBuf.getSample (c, i);
            buffer.getWritePointer (c)[i] = (float) (fade * (dryv + powerSmooth * (wet * outSmooth - dryv)));
        }
    }

    //-------------------------------------------------------------- analyseur : sortie
    if (am > 0)
    {
        for (int i = 0; i < n; ++i) monoTmp[(size_t) i] = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
        postFifo.push (monoTmp.data(), n);
    }
}

//==============================================================================
//  Contournement par l'hôte : le son passe tel quel, mais retardé de la latence annoncée
//  (sinon, en Linear Phase, la piste contournée serait en avance sur le reste du mixage).
void QmixProcessor::processBlockBypassed (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int numCh = jmin (chans.channels, buffer.getNumChannels());
    const int n = buffer.getNumSamples(), wanted = engineQuality();
    const bool linear = wanted >= 0 && engine != nullptr;
    const int extra = shortLatency();
    for (int c = 0; c < numCh; ++c)
    {
        if (linear) engine->dry.run (buffer.getWritePointer (c), c, n, engine->latency());
        dryShort.run (buffer.getWritePointer (c), c, n, extra);
    }
    dryShort.advance (n);
    if (linear) { engine->dry.advance (n); engine->clearAudio(); }
    for (auto& f : corrector) f.reset();
    for (auto& b : natural) b.used = false;
    for (auto& k : naturalKey) k = 0xffffffffu;
    naturalAge = 0; character.reset();
    for (auto& d : dsp) if (d.primed) d.stop();                          // reprise propre à la sortie du contournement
}

//==============================================================================
void QmixProcessor::timerCallback()
{
    auto& params = getParameters();
    for (int i = 0; i < params.size() && i < kMaxParams; ++i)
        if (pendingSet[i].exchange (false))
        {
            auto* p = params[i];
            p->beginChangeGesture();
            p->setValueNotifyingHost (pendingValue[i].load());
            p->endChangeGesture();
        }
    // latence annoncée à l'hôte (thread de messages)
    const int lat = currentLatency();
    if (lat != getLatencySamples()) setLatencySamples (lat);
}

int QmixProcessor::paramIndexOf (const String& id) const
{
    auto& params = getParameters();
    for (int i = 0; i < params.size(); ++i)
        if (auto* wp = dynamic_cast<AudioProcessorParameterWithID*> (params[i]))
            if (wp->paramID == id) return i;
    return -1;
}

int QmixProcessor::ccForParam (int pi) const
{
    for (int c = 0; c < 128; ++c) if (ccMap[c].load() == pi) return c;
    return -1;
}

void QmixProcessor::clearMidiFor (int pi)
{
    for (auto& x : ccMap) if (x.load() == pi) x = -1;
    if (learnParam.load() == pi) learnParam = -1;
}

// plateaux, tilt et passe-bande d'avant 1.4.0 (voir plus bas)
static void migrateShape (int type, float& q, float& slopePos)
{
    if (type == qmix::lowShelf || type == qmix::highShelf || type == qmix::tiltShelf)
        q = jlimit (0.025f, 40.0f, (float) std::pow ((double) q, 1.0 / qmix::kShelfQExp));
    if (type == qmix::lowShelf || type == qmix::highShelf || type == qmix::tiltShelf || type == qmix::bandPass) slopePos = 0.2f;
    if (type == qmix::lowCut || type == qmix::highCut) slopePos = jmax (0.1f, slopePos);
}

//==============================================================================
const std::vector<QmixProcessor::FactoryPreset>& QmixProcessor::factoryPresets()
{
    using namespace qmix;
    static const std::vector<FactoryPreset> p = {
        { "Flat", {} },
        { "Vocal Presence",   { { lowCut, 90, 0, 0.7071f, 3 }, { bell, 250, -2.5f, 1.2f }, { bell, 3200, 2.5f, 0.9f }, { highShelf, 11000, 2.0f, 0.7f } } },
        { "Vocal De-Ess",     { { lowCut, 80, 0, 0.7071f, 3 }, { bell, 6500, 0.0f, 3.0f, 3, 0, true, -30.0f, -8.0f }, { highShelf, 10000, 1.5f, 0.7f } } },
        { "Guitar Cab Tamer", { { lowCut, 80, 0, 0.7071f, 3 }, { bell, 420, -2.0f, 1.4f }, { bell, 3800, 0.0f, 2.2f, 3, 0, true, -28.0f, -5.0f }, { highCut, 9500, 0, 0.7071f, 1 } } },
        { "Tight Bass",       { { lowCut, 35, 0, 0.7071f, 3 }, { bell, 90, 2.0f, 1.0f }, { bell, 280, -3.0f, 1.3f }, { bell, 1800, 1.5f, 1.0f } } },
        { "Mud Cut",          { { bell, 300, -4.0f, 1.6f } } },
        { "Air",              { { highShelf, 12000, 3.0f, 0.7f } } },
        { "Telephone",        { { lowCut, 400, 0, 0.7071f, 3 }, { highCut, 3400, 0, 0.7071f, 3 }, { bell, 1500, 4.0f, 1.0f } } },
        { "Mid / Side Wide",  { { lowCut, 120, 0, 0.7071f, 1, side }, { highShelf, 8000, 2.5f, 0.7f, 3, side }, { bell, 3000, -1.0f, 1.0f, 3, mid } } },
        { "Warm Tilt",        { { tiltShelf, 900, -3.0f, 0.7071f } } },
    };
    return p;
}

int QmixProcessor::getNumPrograms() { return (int) factoryPresets().size(); }
const String QmixProcessor::getProgramName (int i) { return isPositiveAndBelow (i, (int) factoryPresets().size()) ? String (factoryPresets()[(size_t) i].name) : String(); }
void QmixProcessor::setCurrentProgram (int i) { if (isPositiveAndBelow (i, getNumPrograms())) loadFactoryPreset (i); }

void QmixProcessor::loadFactoryPreset (int index)
{
    const auto& fp = factoryPresets()[(size_t) jlimit (0, (int) factoryPresets().size() - 1, index)];
    for (int b = 0; b < qmix::kNumBands; ++b) setBandParam (b, "used", 0.0f);
    int b = 0;
    for (const auto& x : fp.bands)
    {
        // valeurs d'usine écrites dans l'ancienne convention de Q (avant 1.3.0) : converties pour garder le même son
        setBandParam (b, "type", (float) x.type); setBandParam (b, "freq", x.freq);
        setBandParam (b, "gain", x.type == qmix::tiltShelf ? x.gain * 0.5f : x.gain);
        float q = jmin (40.0f, x.q * 1.41421356f), slope = (float) qmix::slopePosFromDb (x.type == qmix::bell ? 12.0 : kOldSlopes[jlimit (0, 8, x.slope)]);
        migrateShape (x.type, q, slope);
        setBandParam (b, "q", q); setBandParam (b, "slope", slope);
        setBandParam (b, "place", (float) x.place);
        setBandParam (b, "dyn", 1.0f); setBandParam (b, "thresh", (float) qmix::threshPosFromDb (x.thresh)); setBandParam (b, "range", x.dyn ? x.range : 0.0f);
        setBandParam (b, "dynauto", x.dyn ? 1.0f : 0.0f); setBandParam (b, "attack", 0.5f); setBandParam (b, "release", 0.5f);
        resetExtras (b);
        setBandParam (b, "on", 1.0f); setBandParam (b, "used", 1.0f);
        ++b;
    }
    if (auto* o = apvts.getParameter ("output")) o->setValueNotifyingHost (o->convertTo0to1 (fp.out));
    if (auto* o = apvts.getParameter ("character")) o->setValueNotifyingHost (0.0f);
    currentPreset = index;
    presetName = fp.name;
    presetDirty = false;
    ++presetSerial;
}

ValueTree QmixProcessor::savePresetTree() const
{
    ValueTree t ("QMIXPRESET");
    for (auto* p : getParameters())
        if (auto* wp = dynamic_cast<AudioProcessorParameterWithID*> (p))
            if (wp->paramID != "power" && wp->paramID != "procmode" && wp->paramID != "procres")
                t.setProperty (wp->paramID, p->getValue(), nullptr);
    t.setProperty ("mode", phaseMode.load(), nullptr);
    t.setProperty ("flavour", analogFlavour.load(), nullptr);
    t.setProperty ("qfmt", 5, nullptr);
    return t;
}

void QmixProcessor::loadPresetTree (const ValueTree& tIn, const String& name)
{
    auto t = tIn.createCopy();
    if ((int) t.getProperty ("qfmt", 1) < 5) migrateOldPreset (t, (int) t.getProperty ("qfmt", 1));
    for (auto* p : getParameters())
        if (auto* wp = dynamic_cast<AudioProcessorParameterWithID*> (p))
            // réglage absent d'un preset plus ancien : valeur d'usine (sauf Power et le mode, qui n'y sont jamais)
            if (t.hasProperty (wp->paramID)) p->setValueNotifyingHost ((float) t[wp->paramID]);
            else if (wp->paramID != "power" && wp->paramID != "procmode" && wp->paramID != "procres") p->setValueNotifyingHost (p->getDefaultValue());
    if (t.hasProperty ("mode")) phaseMode = jlimit (0, qmix::numModes - 1, (int) t["mode"]);
    if (t.hasProperty ("flavour")) analogFlavour = jlimit (0, qmix::numFlavours - 1, (int) t["flavour"]);
    presetName = name;
    currentPreset = -1;
    presetDirty = false;
    ++presetSerial;
}

//==============================================================================
//  Projets et presets des versions précédentes, convertis à l'ouverture pour garder le même son :
//   - avant 1.3.0 (format 1) : Q affiché = Q classique, tilt à ±gain/2, 8 formes, pente des cloches sans effet ;
//   - avant 1.3.1 (format 2) : pente en 9 crans (index), seuil en dB de −60 à 0 ;
//   - avant 1.4.0 (format 3) : Q des plateaux plus nerveux, pente sans effet sur plateaux et passe-bande, coupes >= 6 dB/oct.
static void migrateBandValues (int fmt, int& type, float& q, float& gain, float& slopeIdx, float& thresh)
{
    if (fmt < 2)
    {
        q = jlimit (0.025f, 40.0f, q * 1.41421356f);
        if (type == qmix::tiltShelf) gain *= 0.5f;
        if (type == qmix::bell) slopeIdx = 1.0f;
    }
    if (fmt < 3)                                                    // index de pente -> position ; seuil en dB -> position
    {
        slopeIdx = (float) qmix::slopePosFromDb (kOldSlopes[jlimit (0, 8, (int) std::round (slopeIdx))]);
        thresh = (float) qmix::threshPosFromDb (thresh);
    }
    if (fmt < 4) migrateShape (type, q, slopeIdx);
}

//   - avant 1.5.0 (format 4) : « Auto » était un seuil fixe à −20,5 dB. Les bandes qui s'en servaient gardent ce seuil, en manuel ;
//     les bandes sans dynamique passent au nouveau réglage d'usine (vrai seuil automatique).
static void migrateDynamics (float range, float& thresh, float& dynauto)
{
    const bool wasAuto = qmix::threshIsAuto (thresh) || dynauto < 0.5f;
    if (std::abs (range) > 0.005f) { dynauto = 1.0f; if (wasAuto) thresh = (float) qmix::threshPosFromDb (-20.5); }
    else if (wasAuto || std::abs (thresh - 0.6666667f) < 1.0e-3f) { dynauto = 0.0f; thresh = 0.6666667f; }
    else dynauto = 1.0f;
}

void QmixProcessor::migrateOldState (ValueTree& t, int fmt)
{
    auto find = [&t] (const String& pid) { for (auto c : t) if (c.hasType ("PARAM") && c["id"].toString() == pid) return c; return ValueTree(); };
    auto get = [&] (const String& pid, float def) { auto c = find (pid); return c.isValid() ? (float) c["value"] : def; };
    auto set = [&] (const String& pid, float v)
    {
        auto c = find (pid);
        if (! c.isValid()) { c = ValueTree ("PARAM"); c.setProperty ("id", pid, nullptr); t.appendChild (c, nullptr); }
        c.setProperty ("value", v, nullptr);
    };
    for (int b = 0; b < qmix::kNumBands; ++b)
    {
        int type = (int) std::round (get (bandId (b, "type"), 0.0f));
        float q = get (bandId (b, "q"), 1.0f), gain = get (bandId (b, "gain"), 0.0f);
        float slope = get (bandId (b, "slope"), fmt < 3 ? 3.0f : 0.2f), thresh = get (bandId (b, "thresh"), fmt < 3 ? -24.0f : 0.6666667f), dynauto = get (bandId (b, "dynauto"), 1.0f);
        migrateBandValues (fmt, type, q, gain, slope, thresh);
        migrateDynamics (get (bandId (b, "range"), 0.0f), thresh, dynauto);
        set (bandId (b, "dynauto"), dynauto);
        set (bandId (b, "q"), q); set (bandId (b, "gain"), gain); set (bandId (b, "slope"), slope); set (bandId (b, "thresh"), thresh);
    }
}

void QmixProcessor::migrateOldPreset (ValueTree& t, int fmt)
{
    // presets utilisateur : valeurs normalisées (0..1)
    auto P = [this] (int b, const char* w) { return apvts.getParameter (bandId (b, w)); };
    for (int b = 0; b < qmix::kNumBands; ++b)
    {
        const auto tid = bandId (b, "type"), qid = bandId (b, "q"), gid = bandId (b, "gain"), sid = bandId (b, "slope"), hid = bandId (b, "thresh");
        if (! t.hasProperty (tid)) continue;
        int type = (int) std::round ((float) t[tid] * (fmt < 2 ? 7.0f : 9.0f));
        float q = P (b, "q")->convertFrom0to1 ((float) t.getProperty (qid, P (b, "q")->convertTo0to1 (1.0f)));
        float gain = P (b, "gain")->convertFrom0to1 ((float) t.getProperty (gid, 0.5f));
        float slope = fmt < 3 ? std::round ((float) t.getProperty (sid, 3.0f / 8.0f) * 8.0f) : (float) t.getProperty (sid, 0.2f);
        float thresh = fmt < 3 ? -60.0f + 60.0f * (float) t.getProperty (hid, 0.6f) : (float) t.getProperty (hid, 0.6666667f);
        migrateBandValues (fmt, type, q, gain, slope, thresh);
        float dynauto = (float) t.getProperty (bandId (b, "dynauto"), 1.0f);
        migrateDynamics (P (b, "range")->convertFrom0to1 ((float) t.getProperty (bandId (b, "range"), 0.5f)), thresh, dynauto);
        t.setProperty (bandId (b, "dynauto"), dynauto, nullptr);
        t.setProperty (tid, P (b, "type")->convertTo0to1 ((float) type), nullptr);
        t.setProperty (qid, P (b, "q")->convertTo0to1 (q), nullptr);
        t.setProperty (gid, P (b, "gain")->convertTo0to1 (gain), nullptr);
        t.setProperty (sid, slope, nullptr);
        t.setProperty (hid, thresh, nullptr);
    }
}

//==============================================================================
void QmixProcessor::getStateInformation (MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("analyzer", analyzerMode.load(), nullptr);
    state.setProperty ("range", rangeIdx.load(), nullptr);
    state.setProperty ("glow", glowIdx.load(), nullptr);
    state.setProperty ("mode", phaseMode.load(), nullptr);
    state.setProperty ("lpQuality", lpQuality.load(), nullptr);
    state.setProperty ("flavour", analogFlavour.load(), nullptr);
    state.setProperty ("preset", currentPreset.load(), nullptr);
    state.setProperty ("presetName", presetName, nullptr);
    state.setProperty ("presetDirty", presetDirty.load(), nullptr);
    String map;
    for (int c = 0; c < 128; ++c)
        if (ccMap[c].load() >= 0)
            if (auto* wp = dynamic_cast<AudioProcessorParameterWithID*> (getParameters()[ccMap[c].load()]))
                map << c << "=" << wp->paramID << ";";
    state.setProperty ("midiMap", map, nullptr);
    state.setProperty ("qfmt", 5, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void QmixProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        auto t = ValueTree::fromXml (*xml);
        if (! t.isValid()) return;
        if ((int) t.getProperty ("qfmt", 1) < 5) migrateOldState (t, (int) t.getProperty ("qfmt", 1));
        // projet d'une version plus ancienne : les réglages qu'il ne connaît pas reprennent leur valeur d'usine
        StringArray known; for (auto c : t) known.add (c["id"].toString());
        known.sort (false);
        for (auto* q : getParameters())
            if (auto* wp = dynamic_cast<AudioProcessorParameterWithID*> (q); wp != nullptr && ! known.contains (wp->paramID) && (wp->paramID == "character" || wp->paramID.startsWithChar ('b')))
                q->setValueNotifyingHost (q->getDefaultValue());
        apvts.replaceState (t);
        analyzerMode = (int) t.getProperty ("analyzer", 1);
        rangeIdx     = (int) t.getProperty ("range", 1);
        glowIdx      = (int) t.getProperty ("glow", 2);
        phaseMode    = jlimit (0, qmix::numModes - 1, (int) t.getProperty ("mode", (int) qmix::analog));
        lpQuality    = jlimit (0, qmix::numLinearQualities - 1, (int) t.getProperty ("lpQuality", 1));
        analogFlavour = jlimit (0, qmix::numFlavours - 1, (int) t.getProperty ("flavour", 0));
        currentPreset = (int) t.getProperty ("preset", 0);
        presetName   = t.getProperty ("presetName", "Flat").toString();
        presetDirty  = (bool) t.getProperty ("presetDirty", false);
        ++presetSerial;
        for (auto& x : ccMap) x = -1;
        for (auto& e : StringArray::fromTokens (t.getProperty ("midiMap").toString(), ";", ""))
        {
            const int c = e.upToFirstOccurrenceOf ("=", false, false).getIntValue();
            const int pi = paramIndexOf (e.fromFirstOccurrenceOf ("=", false, false));
            if (isPositiveAndBelow (c, 128) && pi >= 0) ccMap[c] = pi;
        }
    }
}

AudioProcessorEditor* QmixProcessor::createEditor() { return nullptr; }

