#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

//==============================================================================
namespace
{
    NormalisableRange<float> logRange (float lo, float hi, float step = 0.0f)
    {
        NormalisableRange<float> r (lo, hi,
            [] (float a, float b, float v) { return a * std::pow (b / a, v); },
            [] (float a, float b, float x) { return std::log (x / a) / std::log (b / a); });
        if (step > 0) r.interval = step;
        return r;
    }
    String dbTxt (float v, int) { return (v > 0.04f ? "+" : "") + String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB"; }
    String pcTxt (float v, int) { return String ((int) std::round (v)) + " %"; }
}

AudioProcessorValueTreeState::ParameterLayout MasterMixProcessor::createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    using F = AudioParameterFloat; using B = AudioParameterBool; using C = AudioParameterChoice; using A = AudioParameterFloatAttributes;
    auto f = [&] (const char* id, const char* name, NormalisableRange<float> r, float def, A a = A().withStringFromValueFunction (dbTxt))
             { l.add (std::make_unique<F> (ParameterID { id, 1 }, name, r, def, a)); };
    auto b = [&] (const char* id, const char* name, bool def) { l.add (std::make_unique<B> (ParameterID { id, 1 }, name, def)); };
    auto c = [&] (const char* id, const char* name, StringArray ch, int def) { l.add (std::make_unique<C> (ParameterID { id, 1 }, name, ch, def)); };
    const auto pc = A().withStringFromValueFunction (pcTxt);

    b ("power", "Power", true);
    // entrée
    f ("in_gain", "Input Gain", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f);
    b ("in_invL", "Input Polarity L", false);
    b ("in_invR", "Input Polarity R", false);
    f ("in_bal", "Input Balance", NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f,
       A().withStringFromValueFunction ([] (float v, int) { return std::abs (v) < 0.5f ? String ("C") : (v < 0 ? "L " : "R ") + String ((int) std::round (std::abs (v))); }));
    // console (PreMix)
    b ("con_on", "Console On", true);
    c ("con_model", "Console Model", StringArray { "Tube", "Transistor", "Op-Amp", "Vintage", "Crisp", "Digital" }, 3);
    f ("con_drive", "Console Drive", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f);
    f ("con_out", "Console Output", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f);
    f ("con_mix", "Console Mix", NormalisableRange<float> (0.0f, 100.0f, 0.01f), 100.0f, pc);
    // EQ (QMix) + tonalité Baxandall
    b ("eq_on", "EQ On", true);
    f ("tone_tilt", "Tone Tilt", NormalisableRange<float> (-6.0f, 6.0f, 0.01f), 0.0f);
    f ("tone_air", "Air", NormalisableRange<float> (-3.0f, 6.0f, 0.01f), 0.0f);
    // compression : opto (CompMix) ou Vari-Mu, puis VCA discret, puis transformateur de sortie
    b ("comp_on", "Comp On", true);
    c ("comp_type", "Comp Stage 1", StringArray { "Opto", "Vari-Mu" }, 0);
    f ("comp_peak", "Opto Peak Reduction", NormalisableRange<float> (0.0f, 100.0f, 0.01f), 0.0f, pc);
    f ("comp_gain", "Opto Gain", NormalisableRange<float> (0.0f, 100.0f, 0.01f), 50.0f, pc);
    f ("vmu_thresh", "Vari-Mu Threshold", NormalisableRange<float> (-40.0f, 0.0f, 0.01f), -12.0f);
    c ("vmu_attack", "Vari-Mu Attack", StringArray { "25 ms", "30 ms", "34 ms", "39 ms", "43 ms", "48 ms", "52 ms", "57 ms", "61 ms", "66 ms", "70 ms" }, 5);
    c ("vmu_release", "Vari-Mu Recovery", StringArray { "0.2 s", "0.4 s", "0.6 s", "4 s", "8 s" }, 2);
    b ("vmu_limit", "Vari-Mu Limit", false);
    f ("vmu_makeup", "Vari-Mu Makeup", NormalisableRange<float> (0.0f, 12.0f, 0.01f), 0.0f);
    b ("vca_on", "VCA On", false);
    f ("vca_thresh", "VCA Threshold", NormalisableRange<float> (-40.0f, 0.0f, 0.01f), -10.0f);
    c ("vca_ratio", "VCA Ratio", StringArray { "1.2:1", "1.5:1", "2:1", "3:1", "4:1", "6:1", "10:1", "20:1" }, 2);
    c ("vca_attack", "VCA Attack", StringArray { "0.1 ms", "0.3 ms", "1 ms", "3 ms", "10 ms", "30 ms" }, 5);
    c ("vca_release", "VCA Recovery", StringArray { "0.1 s", "0.25 s", "0.5 s", "0.8 s", "1.2 s", "Dual" }, 5);
    f ("vca_makeup", "VCA Makeup", NormalisableRange<float> (0.0f, 12.0f, 0.01f), 0.0f);
    f ("vca_mix", "VCA Mix", NormalisableRange<float> (0.0f, 100.0f, 0.01f), 100.0f, pc);
    b ("vca_sc", "Sidechain HPF", true);
    c ("xfmr_type", "Output Transformer", StringArray { "Off", "Nickel", "Iron", "Steel" }, 1);
    f ("xfmr_drive", "Transformer Drive", NormalisableRange<float> (0.0f, 100.0f, 0.01f), 25.0f, pc);
    // multibande (CompMix en mode multibande)
    b ("mb_on", "Multiband On", false);
    // stéréo
    b ("st_on", "Stereo On", true);
    f ("st_width", "Width", NormalisableRange<float> (0.0f, 200.0f, 0.1f), 100.0f, pc);
    f ("st_mono", "Mono Bass", logRange (20.0f, 300.0f, 0.1f), 20.0f,
       A().withStringFromValueFunction ([] (float v, int) { return v <= 20.5f ? String ("Off") : String ((int) std::round (v)) + " Hz"; }));
    c ("st_slope", "Mono Bass Slope", StringArray { "12 dB/oct", "24 dB/oct" }, 0);
    // bande
    b ("sat_on", "Tape On", false);
    c ("tape_speed", "Tape Speed", StringArray { "15 ips", "30 ips" }, 1);
    f ("tape_drive", "Tape Drive", NormalisableRange<float> (0.0f, 12.0f, 0.01f), 3.0f);
    f ("tape_mix", "Tape Mix", NormalisableRange<float> (0.0f, 100.0f, 0.01f), 100.0f, pc);
    // limiteur (LMix) : mêmes plages que LMix (valeurs normalisées identiques)
    b ("lim_on", "Limiter On", true);
    f ("lim_gain", "Limiter Gain", NormalisableRange<float> (-12.0f, 30.0f, 0.01f), 0.0f);
    f ("lim_ceiling", "Ceiling", NormalisableRange<float> (-30.0f, 0.0f, 0.01f, 2.2f), -1.0f);
    StringArray styles; for (int s = 0; s < lmix::numStyles; ++s) styles.add (lmix::styleName (s));
    c ("lim_style", "Limiter Style", styles, (int) lmix::modern);
    f ("lim_transient", "Limiter Transient", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, pc);
    b ("lim_tp", "True Peak", true);
    c ("lim_dither", "Dither", StringArray { "Off", "16 bit", "24 bit" }, 0);
    // écoute
    b ("mon_match", "Gain Match", false);
    b ("mon_delta", "Delta", false);
    c ("mon_listen", "Listen", StringArray { "Stereo", "Mono", "Side", "Left", "Right" }, 0);
    b ("mon_ref", "Reference", false);
    return l;
}

//==============================================================================
MasterMixProcessor::MasterMixProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MASTERMIX", createLayout())
{
    for (auto& x : ccMap) x = -1;
    for (auto& x : ccMin) x = 0;
    for (auto& x : ccMax) x = 127;
    for (int i = 0; i < kMaxParams; ++i) { pendingValue[i] = 0.0f; pendingSet[i] = false; }
    for (auto& p : inPeak) p = 0.0f;
    for (auto& p : outPeak) p = 0.0f;
    for (int i = 0; i < kMovable; ++i) order[(size_t) i] = mConsole + i;
    for (auto& g : moduleGainDb) g = 0.0f;
    trackId = Uuid().toString();

    // réglages de départ des moteurs pour le mastering
    setSubParam (multi, "multi", 1.0f);
    setSubParam (multi, "phase", 1.0f);      // filtres de séparation à phase linéaire : aucune rotation de phase aux coupures
    setSubParam (console, "autogain", 1.0f);
    eq.phaseMode = qmix::linearPhase;
    eq.lpQuality = 1;

    addLink ("con_model", console, "model");
    addLink ("con_drive", console, "input");
    addLink ("con_out", console, "output");
    addLink ("con_mix", console, "mix");
    addLink ("comp_peak", comp, "peak");
    addLink ("comp_gain", comp, "gain");
    addLink ("lim_gain", lim, "gain");
    addLink ("lim_ceiling", lim, "ceiling");
    addLink ("lim_style", lim, "style");
    addLink ("lim_transient", lim, "transient");
    addLink ("lim_tp", lim, "truePeak");
    forceMasterToSubs();
    startTimerHz (30);
}

MasterMixProcessor::~MasterMixProcessor() { stopTimer(); if (refJob != nullptr) refJob->stopThread (4000); }

bool MasterMixProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == AudioChannelSet::stereo() && l.getMainInputChannelSet() == AudioChannelSet::stereo();
}

//------------------------------------------------------------------ liens MasterMix <-> moteurs
void MasterMixProcessor::addLink (const char* masterId, AudioProcessor& p, const char* subId)
{
    auto k = std::make_unique<Link>();
    k->m = apvts.getParameter (masterId);
    for (auto* q : p.getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (q))
            if (rp->paramID == subId) k->s = rp;
    jassert (k->m != nullptr && k->s != nullptr);
    if (k->m != nullptr && k->s != nullptr) links.push_back (std::move (k));
}

void MasterMixProcessor::syncLinksAudio()
{
    for (auto& k : links)
    {
        const float vm = k->m->getValue();
        if (vm != k->lastM.load (std::memory_order_relaxed))
        {
            k->lastM = vm; k->lastS = vm;
            if (k->s->getValue() != vm) k->s->setValueNotifyingHost (vm);
        }
    }
}

void MasterMixProcessor::syncLinksMessage()
{
    for (auto& k : links)
    {
        const float vs = k->s->getValue();
        if (vs != k->lastS.load (std::memory_order_relaxed))
        {
            k->lastS = vs; k->lastM = vs;
            if (k->m->getValue() != vs) k->m->setValueNotifyingHost (vs);
        }
    }
}

void MasterMixProcessor::forceMasterToSubs()
{
    for (auto& k : links) { const float vm = k->m->getValue(); k->lastM = vm; k->lastS = vm; k->s->setValueNotifyingHost (vm); }
    for (auto& v : lastPow) v = -1.0f;
    setSubParam (lim, "dither", 0.0f);          // le dither est fait par MasterMix, après la garde de crête vraie
}

void MasterMixProcessor::setSubParam (AudioProcessor& p, const String& id, float realValue)
{
    for (auto* q : p.getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (q))
            if (rp->paramID == id) { rp->setValueNotifyingHost (rp->convertTo0to1 (realValue)); return; }
}

void MasterMixProcessor::applyPowers()
{
    const float want[5] = {
        moduleActive (mConsole) ? 1.0f : 0.0f,
        moduleActive (mEq) ? 1.0f : 0.0f,
        (moduleActive (mComp) && pv ("comp_type") < 0.5f) ? 1.0f : 0.0f,
        moduleActive (mMulti) ? 1.0f : 0.0f,
        moduleActive (mLimit) ? 1.0f : 0.0f };
    AudioProcessor* procs[5] = { &console, &eq, &comp, &multi, &lim };
    for (int i = 0; i < 5; ++i)
        if (want[i] != lastPow[i])
        {
            lastPow[i] = want[i];
            for (auto* q : procs[i]->getParameters())
                if (auto* rp = dynamic_cast<RangedAudioParameter*> (q))
                    if (rp->paramID == "power") { rp->setValueNotifyingHost (want[i]); break; }
        }
}

void MasterMixProcessor::setParam (const String& id, float realValue)
{
    if (auto* p = apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (realValue));
}

//------------------------------------------------------------------ ordre des modules
const char* MasterMixProcessor::moduleOnParam (int m)
{
    switch (m)
    {
        case mConsole: return "con_on";
        case mEq:      return "eq_on";
        case mComp:    return "comp_on";
        case mMulti:   return "mb_on";
        case mStereo:  return "st_on";
        case mSat:     return "sat_on";
        case mLimit:   return "lim_on";
        default:       return nullptr;
    }
}

bool MasterMixProcessor::moduleOn (int m) const
{
    if (auto* id = moduleOnParam (m)) return pv (id) > 0.5f;
    return true;
}

// écoute d'un module seul : les autres passent en bypass (leur latence reste compensée) ; une bande d'EQ seule isole l'EQ
bool MasterMixProcessor::moduleActive (int m) const
{
    if (! offlineNow.load (std::memory_order_relaxed))
    {
        const int solo = soloBand.load (std::memory_order_relaxed) >= 0 ? (int) mEq : soloModule.load (std::memory_order_relaxed);
        if (solo >= 0 && m != solo) return false;
    }
    return moduleOn (m);
}

const char* MasterMixProcessor::codecName (int m) { return m == 1 ? "MP3 128 kb/s" : m == 2 ? "AAC 256 kb/s" : ""; }

String MasterMixProcessor::orderString() const
{
    StringArray s;
    for (auto& o : order) s.add (String (o.load()));
    return s.joinIntoString (",");
}

void MasterMixProcessor::setOrderFromString (const String& str)
{
    auto t = StringArray::fromTokens (str, ",", "");
    std::array<int, kMovable> v {}; bool used[numModules] {};
    int n = 0;
    for (auto& e : t)
    {
        const int m = e.getIntValue();
        if (m >= mConsole && m <= mSat && ! used[m] && n < kMovable) { v[(size_t) n++] = m; used[m] = true; }
    }
    for (int m = mConsole; m <= mSat && n < kMovable; ++m) if (! used[m]) v[(size_t) n++] = m;
    for (int i = 0; i < kMovable; ++i) order[(size_t) i] = v[(size_t) i];
}

void MasterMixProcessor::moveModule (int from, int to)
{
    if (! isPositiveAndBelow (from, kMovable) || ! isPositiveAndBelow (to, kMovable) || from == to) return;
    std::array<int, kMovable> v {};
    for (int i = 0; i < kMovable; ++i) v[(size_t) i] = order[(size_t) i].load();
    const int m = v[(size_t) from];
    if (from < to) for (int i = from; i < to; ++i) v[(size_t) i] = v[(size_t) i + 1];
    else           for (int i = from; i > to; --i) v[(size_t) i] = v[(size_t) i - 1];
    v[(size_t) to] = m;
    for (int i = 0; i < kMovable; ++i) order[(size_t) i] = v[(size_t) i];
    presetDirty = true;
}

//==============================================================================
void MasterMixProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate; maxBlock = jmax (16, samplesPerBlock);
    currentRate = sr;
    for (AudioProcessor* p : std::initializer_list<AudioProcessor*> { &console, &eq, &comp, &multi, &lim })
    {
        p->setRateAndBufferSizeDetails (sr, maxBlock);
        p->prepareToPlay (sr, maxBlock);
    }
    input.prepare (sr);
    tone.prepare (sr);
    imager.prepare (sr);
    // étages analogiques suréchantillonnés 4x : à 2x, la bande poussée (+12 dB) repliait à -54 dB sous un sinus de 7 kHz,
    // audible comme un grain métallique dans les cymbales ; à 4x le repliement tombe sous -90 dB
    osRate = sr * (double) (1 << kAnalogOs);
    vca.prepare (osRate);
    varimu.prepare (osRate);
    xfmr.prepare (osRate);
    tape.prepare (osRate);
    using OS = dsp::Oversampling<float>;
    compOs = std::make_unique<OS> (2, (size_t) kAnalogOs, OS::filterHalfBandFIREquiripple, true, true);
    satOs  = std::make_unique<OS> (2, (size_t) kAnalogOs, OS::filterHalfBandFIREquiripple, true, true);
    compOs->initProcessing ((size_t) maxBlock); satOs->initProcessing ((size_t) maxBlock);
    compLatency = (int) std::lround (compOs->getLatencyInSamples());
    satLatency  = (int) std::lround (satOs->getLatencyInSamples());
    loudOut.prepare (sr); loudIn.prepare (sr); loudCodec.prepare (sr);
    tpGuard.prepare (sr); outDither.reset(); normSm = 1.0; wasPlaying = false;
    codecSim.prepare (sr); lastCodec = 0;
    preEq.setSize (2, maxBlock); bandF = -1;
    dry.setSize (2, 1 << 17); dry.clear(); dryPos = 0;
    gateCompOs.prepare (compLatency, maxBlock, sr); gateSatOs.prepare (satLatency, maxBlock, sr);
    // moteurs : encore calculés 2 s après leur coupure (bascules A / B sans attente), puis remplacés par un retard exact
    for (auto* g : { &gateConsole, &gateOpto, &gateMulti }) g->prepare ((int) (0.4 * sr), maxBlock, sr, 2.0);
    powerSm = pv ("power") > 0.5f ? 1.0 : 0.0; matchSm = 1.0; deltaSm = 0.0;
    for (auto& k : modK) k.prepare (sr);
    for (int m = 0; m < numModules; ++m) { modIn[m] = modOut[m] = 0.0; modComp[m] = 1.0; }
    modMatchWas = false;
    if (refRate > 0.0 && std::abs (refRate - sr) > 0.5) refReload = true;     // référence convertie pour une autre fréquence : à relire
    corrLR = 0; corrLL = corrRR = 1e-9; msM = 1e-9; msS = 0;
    histCount = 0;
    for (auto& v : lastPow) v = -1.0f;
    setLatencySamples (totalLatency());
    latencyNow = getLatencySamples();
}

int MasterMixProcessor::totalLatency() const
{
    return console.getLatencySamples() + eq.getLatencySamples() + comp.getLatencySamples() + multi.getLatencySamples()
         + lim.getLatencySamples() + compLatency + satLatency + tpGuard.delay();
}

//==============================================================================
void MasterMixProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (n == 0 || buffer.getNumChannels() < 2) return;
    if (n > maxBlock)
    {
        for (int s0 = 0; s0 < n; s0 += maxBlock)
        {
            AudioBuffer<float> part (buffer.getArrayOfWritePointers(), 2, s0, jmin (maxBlock, n - s0));
            MidiBuffer none;
            processBlock (part, s0 == 0 ? midi : none);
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
        if (pi >= 0 && pi < kMaxParams)
        {
            ccMin[cc] = jmin (ccMin[cc].load(), v); ccMax[cc] = jmax (ccMax[cc].load(), v);
            const int lo = ccMin[cc].load(), hi = ccMax[cc].load();
            const float nv = hi - lo >= 8 ? jlimit (0.0f, 1.0f, (float) (v - lo) / (float) (hi - lo)) : v / 127.0f;
            pendingValue[pi] = nv; pendingSet[pi] = true;
            ++midiActivity;
        }
    }

    const bool offline = isNonRealtime();
    offlineNow.store (offline, std::memory_order_relaxed);
    syncLinksAudio();
    applyPowers();
    {
        // lecture qui démarre : les mesures repartent de zéro (comme un compteur de sonie de studio)
        bool playing = wasPlaying;
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) playing = pos->getIsPlaying();
        if (playing && ! wasPlaying && resetOnPlay.load (std::memory_order_relaxed)) resetMeters = true;
        wasPlaying = playing;
    }
    if (resetMeters.exchange (false)) { loudOut.reset(); loudIn.reset(); loudCodec.reset(); codecTp = -200.0f; truePeakMax = 0.0f; eIn = eOut = 0.0; }

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getWritePointer (1);
    const int dl = dry.getNumSamples();
    float* dryL = dry.getWritePointer (0); float* dryR = dry.getWritePointer (1);

    //-------------------------------------------------------------- entrée : chemin sec, mesures d'entrée
    float pkI[2] {};
    for (int i = 0; i < n; ++i)
    {
        const int w = (dryPos + i) & (dl - 1);
        dryL[w] = L[i]; dryR[w] = R[i];
        pkI[0] = jmax (pkI[0], std::abs (L[i])); pkI[1] = jmax (pkI[1], std::abs (R[i]));
        loudIn.process (L[i], R[i]);
    }
    const bool outputCheck = analyzer.outputMode.load (std::memory_order_relaxed);
    // pendant un export (plus rapide que l'analyse), le son attend la place dans la file au lieu d'être perdu
    if (! outputCheck) { if (offline) analyzer.pushWaiting (L, R, n, [] { return false; }); else analyzer.push (L, R, n, 0.0f, 0.0f); }
    inPeak[0] = jmax (inPeak[0].load(), pkI[0]); inPeak[1] = jmax (inPeak[1].load(), pkI[1]);
    input.process (L, R, n, pv ("in_gain"), pv ("in_invL") > 0.5f, pv ("in_invR") > 0.5f, pv ("in_bal") * 0.01);

    //-------------------------------------------------------------- modules (ordre réglable)
    // Un module coupé n'est plus calculé : un retard exact de sa latence le remplace (mm::StageGate).
    // Gain match par module (avec Gain match, à l'écoute seulement) : la sonie est mesurée avant et après chaque module ;
    // un module coupé reçoit le gain qu'il donnait, pour juger sa couleur et non son volume.
    const bool modMatch = ! offline && pv ("mon_match") > 0.5f;
    if (modMatch && ! modMatchWas) for (auto& k : modK) k.prepare (sr);
    modMatchWas = modMatch;
    double kNow[kMovable + 1] {};
    const double aMod = 1.0 - std::exp (-(double) n / (3.0 * sr)), aCmp = mm::coefMs (60.0, sr);
    float grOpto = 0.0f, grMulti = 0.0f;
    for (int slot = 0; slot <= kMovable; ++slot)
    {
        if (modMatch) kNow[slot] = modK[slot].measure (L, R, n);
        if (slot > 0)
        {
            // module du rang précédent : met à jour son gain (actif) ou l'applique (coupé)
            const int pm = order[(size_t) slot - 1].load (std::memory_order_relaxed);
            const bool on = moduleActive (pm);
            if (modMatch && on && kNow[slot - 1] > 1.0e-7 && kNow[slot] > 1.0e-9)
            {
                modIn[pm] += (kNow[slot - 1] - modIn[pm]) * aMod; modOut[pm] += (kNow[slot] - modOut[pm]) * aMod;
                if (modIn[pm] > 1.0e-9) moduleGainDb[(size_t) pm] = (float) jlimit (-12.0, 12.0, 10.0 * std::log10 (modOut[pm] / modIn[pm]));
            }
            const double tg = modMatch && ! on ? mm::dbToGain (moduleGainDb[(size_t) pm].load (std::memory_order_relaxed)) : 1.0;
            if (tg != 1.0 || std::abs (modComp[pm] - 1.0) > 1.0e-5)
            {
                double g = modComp[pm];
                for (int i = 0; i < n; ++i) { g += (tg - g) * aCmp; L[i] = (float) (L[i] * g); R[i] = (float) (R[i] * g); }
                modComp[pm] = g;
                if (modMatch) kNow[slot] *= g * g;
            }
            else modComp[pm] = 1.0;
        }
        if (slot == kMovable) break;
        switch (order[(size_t) slot].load (std::memory_order_relaxed))
        {
            case mConsole:
            {
                const int lat = console.getLatencySamples();
                gateConsole.store (L, R, n);
                if (gateConsole.begin (moduleActive (mConsole), n, lat)) console.processBlock (buffer, noMidi);
                gateConsole.finish (L, R, n, lat);
                break;
            }
            case mEq:
            {
                const int sb = offline ? -1 : soloBand.load (std::memory_order_relaxed);
                if (sb >= 0) for (int c = 0; c < 2; ++c) preEq.copyFrom (c, 0, buffer, c, 0, n);
                eq.processBlock (buffer, noMidi);
                { const bool on = moduleActive (mEq); tone.process (L, R, n, on ? pv ("tone_tilt") : 0.0f, on ? pv ("tone_air") : 0.0f); }   // coupé : la tonalité revient à plat en douceur
                if (sb >= 0) bandSolo (L, R, n, sb);
                break;
            }
            case mComp:
            {
                const bool act = moduleActive (mComp), mu = pv ("comp_type") > 0.5f, vcaOn = pv ("vca_on") > 0.5f;
                const int xt = (int) pv ("xfmr_type");
                // étage 1 : opto (moteur CompMix)
                const int latO = comp.getLatencySamples();
                gateOpto.store (L, R, n);
                if (gateOpto.begin (act && ! mu, n, latO)) { comp.processBlock (buffer, noMidi); if (act && ! mu) grOpto = comp.grDb.load(); }
                else comp.grDb = 0.0f;
                gateOpto.finish (L, R, n, latO);
                // Vari-Mu, VCA, transformateur : suréchantillonnés 4x, seulement si l'un d'eux travaille
                const bool analog = act && (mu || vcaOn || xt != mm::Transformer::off);
                if (! act) grOpto = 0.0f;
                float gMu = 0.0f, gVca = 0.0f;
                gateCompOs.store (L, R, n);
                if (gateCompOs.begin (analog, n, compLatency))
                {
                    if (gateCompOs.restarted) { compOs->reset(); vca.prepare (osRate); varimu.prepare (osRate); xfmr.prepare (osRate); }
                    dsp::AudioBlock<float> blk (buffer.getArrayOfWritePointers(), 2, (size_t) n);
                    auto up = compOs->processSamplesUp (blk);
                    const int un = (int) up.getNumSamples();
                    float* uL = up.getChannelPointer (0); float* uR = up.getChannelPointer (1);
                    // (calculé aussi pendant le fondu de coupure du module : le son traité s'efface en 5 ms, sans saut)
                    {
                        if (mu)
                        {
                            varimu.process (uL, uR, un, pv ("vmu_thresh"), (int) pv ("vmu_attack"), (int) pv ("vmu_release"), pv ("vmu_limit") > 0.5f,
                                            pv ("vmu_makeup"), 1.0, pv ("vca_sc") > 0.5f);
                            gMu = (float) varimu.gr;
                        }
                        if (vcaOn)
                        {
                            vca.process (uL, uR, un, pv ("vca_thresh"), (int) pv ("vca_ratio"), (int) pv ("vca_attack"), (int) pv ("vca_release"),
                                         pv ("vca_makeup"), pv ("vca_mix") * 0.01, pv ("vca_sc") > 0.5f);
                            gVca = (float) vca.gr;
                        }
                        xfmr.process (uL, uR, un, xt, pv ("xfmr_drive") * 0.01);
                    }
                    compOs->processSamplesDown (blk);
                }
                gateCompOs.finish (L, R, n, compLatency);
                muGr = gMu; vcaGr = gVca;
                break;
            }
            case mMulti:
            {
                const int lat = multi.getLatencySamples();
                const bool act = moduleActive (mMulti);
                gateMulti.store (L, R, n);
                if (gateMulti.begin (act, n, lat)) { multi.processBlock (buffer, noMidi); if (act) grMulti = multi.grDb.load(); }
                else { multi.grDb = 0.0f; for (auto& g : multi.bandGrDb) g = 0.0f; }
                gateMulti.finish (L, R, n, lat);
                break;
            }
            case mStereo:
                imager.process (L, R, n, pv ("st_width") * 0.01, pv ("st_mono"), (int) pv ("st_slope"), moduleActive (mStereo));
                break;
            case mSat:
            {
                const bool act = moduleActive (mSat);
                gateSatOs.store (L, R, n);
                if (gateSatOs.begin (act, n, satLatency))
                {
                    if (gateSatOs.restarted) { satOs->reset(); tape.prepare (osRate); }
                    dsp::AudioBlock<float> blk (buffer.getArrayOfWritePointers(), 2, (size_t) n);
                    auto up = satOs->processSamplesUp (blk);
                    tape.process (up.getChannelPointer (0), up.getChannelPointer (1), (int) up.getNumSamples(), (int) pv ("tape_speed"),
                                      pv ("tape_drive"), pv ("tape_mix") * 0.01);
                    satOs->processSamplesDown (blk);
                }
                gateSatOs.finish (L, R, n, satLatency);
                break;
            }
            default: break;
        }
    }
    lim.processBlock (buffer, noMidi);
    {
        // garde de crête vraie puis dither : rien ne touche plus au signal après la mise au format
        const bool limOn = pv ("lim_on") > 0.5f;
        tpGuard.process (L, R, n, mm::dbToGain (pv ("lim_ceiling")), limOn && pv ("lim_tp") > 0.5f);
        guardGr.store ((float) tpGuard.grHold, std::memory_order_relaxed);
        const int dith = (int) pv ("lim_dither");
        if (limOn && dith > 0 && ! (! offline && pv ("mon_delta") > 0.5f))
        {
            const int bits = dith == 1 ? 16 : 24; const bool shaped = lim.paramValue ("shaping") > 0.5f;
            for (int i = 0; i < n; ++i) { L[i] = (float) outDither.process (L[i], 0, bits, shaped); R[i] = (float) outDither.process (R[i], 1, bits, shaped); }
        }
    }
    const float grCompAll = grOpto + muGr.load (std::memory_order_relaxed) + vcaGr.load (std::memory_order_relaxed);
    if (outputCheck)
    {
        if (offline) analyzer.pushWaiting (L, R, n, [] { return false; }, lim.grNow.load(), grCompAll);
        else analyzer.push (L, R, n, lim.grNow.load(), grCompAll);
    }

    //-------------------------------------------------------------- mesures de sortie
    const int lat = latencyNow.load (std::memory_order_relaxed);
    const double aC = mm::coefMs (300.0, sr);
    float pkO[2] {};
    for (int i = 0; i < n; ++i)
    {
        const double l = L[i], r = R[i];
        loudOut.process (l, r);
        pkO[0] = jmax (pkO[0], (float) std::abs (l)); pkO[1] = jmax (pkO[1], (float) std::abs (r));
        corrLR += (l * r - corrLR) * aC; corrLL += (l * l - corrLL) * aC; corrRR += (r * r - corrRR) * aC;
        const double m = 0.5 * (l + r), s = 0.5 * (l - r);
        msM += (m * m - msM) * aC; msS += (s * s - msS) * aC;
        if (++scopeDecim >= 2)
        {
            scopeDecim = 0;
            int s1, z1, s2, z2;
            scopeFifo.prepareToWrite (1, s1, z1, s2, z2);
            if (z1 > 0) scopeData[(size_t) s1] = { (float) l, (float) r };
            scopeFifo.finishedWrite (z1 + z2);
        }
    }
    outPeak[0] = jmax (outPeak[0].load(), pkO[0]); outPeak[1] = jmax (outPeak[1].load(), pkO[1]);
    corr = (float) (corrLR / std::sqrt (corrLL * corrRR + 1e-30));
    sideRatio = (float) std::sqrt (msS / (msM + 1e-30));
    momentary = (float) loudOut.momentary; shortTerm = (float) loudOut.shortTerm; truePeakMax = (float) loudOut.tpMax;

    //-------------------------------------------------------------- historique (entrée, sortie, réductions de gain)
    {
        histIn = jmax (histIn, (float) mm::gainToDb (jmax (pkI[0], pkI[1])));
        histOut = jmax (histOut, (float) mm::gainToDb (jmax (pkO[0], pkO[1])));
        histCount += n;
        const int step = jmax (1, (int) (sr / kHistRate));
        while (histCount >= step)
        {
            histCount -= step;
            HistPoint hp { histIn, histOut, grOpto + muGr.load(), vcaGr.load(), grMulti, lim.grNow.load() };
            int s1, z1, s2, z2;
            histFifo.prepareToWrite (1, s1, z1, s2, z2);
            if (z1 > 0) histData[(size_t) s1] = hp;
            histFifo.finishedWrite (z1 + z2);
            histIn = histOut = -120.0f;
        }
    }

    //-------------------------------------------------------------- écoute : bypass global, gain match, delta, référence, mono / side
    // (ignorée pendant un export hors temps réel, sauf Power : voir offlineNow)
    const bool power = pv ("power") > 0.5f;
    const bool match = ! offline && pv ("mon_match") > 0.5f, delta = ! offline && pv ("mon_delta") > 0.5f;
    {
        // Niveau égal : écart de sonie à long terme (énergie des blocs de 400 ms, moyenne glissante d'environ 8 s,
        // figée dans les silences). La sonie à court terme suivait la musique comme un AGC : sur une montée ou un
        // break, le master était corrigé à contre-temps et la comparaison A/B ne voulait plus rien dire.
        const double mi = loudIn.momentary, mo = loudOut.momentary;
        if (mi > -45.0 && mo > -70.0)
        {
            const double a = 1.0 - std::exp (-(double) n / (8.0 * sr));
            eIn += (std::pow (10.0, mi * 0.1) - eIn) * a;
            eOut += (std::pow (10.0, mo * 0.1) - eOut) * a;
        }
        if (eIn > 1e-12 && eOut > 1e-12) matchDb = (float) jlimit (-30.0, 30.0, 10.0 * std::log10 (eIn / eOut));
    }
    const double matchT = (match || delta) ? mm::dbToGain (matchDb.load()) : 1.0;
    const double powT = power ? 1.0 : 0.0, delT = delta ? 1.0 : 0.0;
    // Rien à l'écoute et tous les fondus terminés : la sortie du limiteur (plafond, dither) passe telle quelle, au bit près.
    if (power && ! match && ! delta && std::abs (matchSm - 1.0) < 1e-6 && powerSm > 1.0 - 1e-6 && deltaSm < 1e-6)
    {
        matchSm = 1.0; powerSm = 1.0; deltaSm = 0.0;
    }
    else
    {
        const double aM = mm::coefMs (150.0, sr), aP = mm::coefMs (15.0, sr);
        for (int i = 0; i < n; ++i)
        {
            const int rd = (dryPos + i - lat + dl * 4) & (dl - 1);
            const double dL = dryL[rd], dR = dryR[rd];
            matchSm += (matchT - matchSm) * aM; powerSm += (powT - powerSm) * aP; deltaSm += (delT - deltaSm) * aP;
            const double l = L[i] * matchSm - dL * deltaSm, r = R[i] * matchSm - dR * deltaSm;   // delta : différence avec l'original (à niveau égal)
            L[i] = (float) (dL + (l - dL) * powerSm);
            R[i] = (float) (dR + (r - dR) * powerSm);
        }
    }
    dryPos = (dryPos + n) & (dl - 1);

    // écoute codec : simulation de la coupure du haut du spectre, crêtes mesurées après « encodage »
    {
        const int cm = offline ? 0 : codecMode.load (std::memory_order_relaxed);
        if (cm != lastCodec) { lastCodec = cm; loudCodec.reset(); codecTp = -200.0f; }
        if (cm > 0)
        {
            codecSim.process (L, R, n, cm);
            for (int i = 0; i < n; ++i) loudCodec.process (L[i], R[i]);
            codecTp = (float) mm::gainToDb (loudCodec.tpMax + 1e-12);
            codecTpLast = codecTp.load(); codecLast = cm;
        }
    }

    // référence (remplace la sortie à l'écoute, niveau égal au master)
    const bool refOn = ! offline && pv ("mon_ref") > 0.5f;
    if (refOn || refSm > 0.0)
    {
        const SpinLock::ScopedTryLockType tl (refLock);
        const bool have = tl.isLocked() && refReady.load() && refBuf.getNumSamples() > 0;
        const double target = refOn && have ? 1.0 : 0.0;
        if (have || refSm > 0.0)
        {
            const double lo = eOut > 1e-12 ? 10.0 * std::log10 (eOut) : -200.0, rl = refLufs.load();   // sonie à long terme du master
            const double g = (lo > -60.0 && rl > -60.0) ? mm::dbToGain (jlimit (-24.0, 24.0, lo - rl)) : 1.0;
            const int rn = have ? refBuf.getNumSamples() : 0;
            const float* rbL = have ? refBuf.getReadPointer (0) : nullptr; const float* rbR = have ? refBuf.getReadPointer (1) : nullptr;
            if (refPos >= rn) refPos = 0;
            const double aR = mm::coefMs (30.0, sr);
            for (int i = 0; i < n; ++i)
            {
                refSm += (target - refSm) * aR;
                if (refSm < 1e-5 && target == 0.0) { refSm = 0.0; break; }
                double rL = 0, rR = 0;
                if (have) { rL = rbL[refPos] * g; rR = rbR[refPos] * g; if (++refPos >= rn) refPos = 0; }
                L[i] = (float) (L[i] + (rL - L[i]) * refSm);
                R[i] = (float) (R[i] + (rR - R[i]) * refSm);
            }
        }
    }

    // écoute au niveau des plateformes : le master (ou la référence, déjà à niveau égal) est baissé comme le fera
    // la normalisation de sonie ; jamais remonté
    {
        if ((normCount -= n) <= 0)
        {
            normCount = (int) (0.1 * sr);
            uint32_t h[lmix::Loudness::kBins]; lmix::Loudness::snapshot (loudOut.hist, h);
            double I = lmix::Loudness::integrated (h);
            if (I < -70.0) I = loudOut.shortTerm;
            const auto& tg = LmixProcessor::targets()[(size_t) jlimit (0, (int) LmixProcessor::targets().size() - 1, targetIdx.load())];
            normDb = I > -70.0 ? (float) jlimit (-24.0, 0.0, (double) tg.lufs - I) : 0.0f;
        }
        const double nT = (! offline && normListen.load (std::memory_order_relaxed)) ? mm::dbToGain (normDb.load()) : 1.0;
        if (nT != 1.0 || std::abs (normSm - 1.0) > 1e-6)
        {
            const double aN = mm::coefMs (200.0, sr);
            for (int i = 0; i < n; ++i) { normSm += (nT - normSm) * aN; L[i] = (float) (L[i] * normSm); R[i] = (float) (R[i] * normSm); }
        }
        else normSm = 1.0;
    }

    const int listen = offline ? 0 : (int) pv ("mon_listen");
    if (listen > 0)
        for (int i = 0; i < n; ++i)
        {
            const float l = L[i], r = R[i];
            float v = 0;
            switch (listen) { case 1: v = 0.5f * (l + r); break; case 2: v = 0.5f * (l - r); break; case 3: v = l; break; default: v = r; break; }
            L[i] = R[i] = v;
        }
}

int MasterMixProcessor::pullHistory (HistPoint* dst, int maxN)
{
    int s1, z1, s2, z2;
    histFifo.prepareToRead (maxN, s1, z1, s2, z2);
    for (int i = 0; i < z1; ++i) dst[i] = histData[(size_t) (s1 + i)];
    for (int i = 0; i < z2; ++i) dst[z1 + i] = histData[(size_t) (s2 + i)];
    histFifo.finishedRead (z1 + z2);
    return z1 + z2;
}

int MasterMixProcessor::pullScope (std::pair<float, float>* dst, int maxN)
{
    int s1, z1, s2, z2;
    scopeFifo.prepareToRead (maxN, s1, z1, s2, z2);
    for (int i = 0; i < z1; ++i) dst[i] = scopeData[(size_t) (s1 + i)];
    for (int i = 0; i < z2; ++i) dst[z1 + i] = scopeData[(size_t) (s2 + i)];
    scopeFifo.finishedRead (z1 + z2);
    return z1 + z2;
}

//==============================================================================
//  Thread de messages : liens, latence, file MIDI
//==============================================================================
void MasterMixProcessor::timerCallback()
{
    syncLinksMessage();
    if (refReload.exchange (false) && refPath.isNotEmpty())
    {
        const File f (refPath);
        if (f.existsAsFile()) startReferenceJob (f);
    }
    const int lat = totalLatency();
    if (lat != getLatencySamples()) setLatencySamples (lat);
    latencyNow = lat;
    auto& params = getParameters();
    for (int i = 0; i < kMaxParams && i < params.size(); ++i)
        if (pendingSet[i].exchange (false))
            params[i]->setValueNotifyingHost (pendingValue[i].load());
}

int MasterMixProcessor::paramIndexOf (const String& id) const
{
    auto& params = getParameters();
    for (int i = 0; i < params.size(); ++i)
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (params[i])) if (rp->paramID == id) return i;
    return -1;
}

int MasterMixProcessor::ccForParam (int pi) const
{
    for (int c = 0; c < 128; ++c) if (ccMap[c].load() == pi) return c;
    return -1;
}

void MasterMixProcessor::clearMidiFor (int pi) { for (auto& x : ccMap) if (x.load() == pi) x = -1; }

//==============================================================================
//  Référence
//==============================================================================
namespace
{
    struct JobThread : public Thread
    {
        std::function<void (JobThread&)> fn;
        explicit JobThread (std::function<void (JobThread&)> f) : Thread ("MasterMix reference"), fn (std::move (f)) {}
        void run() override { fn (*this); }
    };
}

// Le fichier est vérifié tout de suite (erreur affichée), puis lu, converti et analysé en arrière-plan :
// l'interface ne se fige plus pendant le chargement, ni à l'ouverture d'un projet qui a une référence.
bool MasterMixProcessor::loadReference (const File& f, String& error)
{
    {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (f));
        if (rd == nullptr) { error = "Unsupported file"; return false; }
        if (rd->lengthInSamples < 1024) { error = "File too short"; return false; }
    }
    startReferenceJob (f);
    return true;
}

void MasterMixProcessor::startReferenceJob (const File& f)
{
    if (refJob != nullptr) refJob->stopThread (8000);
    refAnalysed = false; refProgress = 0.0f; refLoading = true;
    {
        const SpinLock::ScopedLockType l (refLock);
        refName = f.getFileNameWithoutExtension(); refPath = f.getFullPathName();
    }
    const double fsOut = currentRate.load();
    refJob = std::make_unique<JobThread> ([this, f, fsOut] (JobThread& self)
    {
        struct Done { std::atomic<bool>& b; ~Done() { b = false; } } done { refLoading };
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (f));
        if (rd == nullptr) return;
        const double fsIn = rd->sampleRate;
        const int nIn = (int) jmin (rd->lengthInSamples, (int64) (fsIn * 600.0));        // 10 minutes au plus
        if (nIn < 1024 || fsIn <= 0.0) return;
        AudioBuffer<float> in (2, nIn + 1024);                                              // marge lue par l'interpolateur en fin de fichier
        in.clear();
        rd->read (&in, 0, nIn, 0, true, true);
        if (rd->numChannels == 1) in.copyFrom (1, 0, in, 0, 0, nIn);
        rd.reset();
        if (self.threadShouldExit()) return;
        AudioBuffer<float> out;
        if (std::abs (fsIn - fsOut) < 0.5) { out.setSize (2, nIn); for (int c = 0; c < 2; ++c) out.copyFrom (c, 0, in, c, 0, nIn); }
        else
        {
            // Conversion par sinus cardinal fenêtré (l'ancienne interpolation de Lagrange retirait plusieurs dB tout en haut
            // du spectre : la zone « air » de la référence était jugée trop sombre). Fréquence plus basse à l'arrivée :
            // passe-bas avant conversion, sinon le haut du spectre de la référence se replie dans l'audible.
            const int nOut = (int) ((double) nIn * fsOut / fsIn);
            out.setSize (2, nOut);
            for (int c = 0; c < 2 && ! self.threadShouldExit(); ++c)
            {
                float* x = in.getWritePointer (c);
                if (fsOut < fsIn) { mm::Butter8 lp; lp.design (0.45 * fsOut, fsIn); for (int i = 0; i < nIn; ++i) x[i] = (float) lp.tick (x[i]); }
                WindowedSincInterpolator si;
                si.process (fsIn / fsOut, x, out.getWritePointer (c), nOut);
            }
        }
        in.setSize (2, 0);
        if (self.threadShouldExit()) return;
        const int nOut = out.getNumSamples();
        // sonie intégrée de la référence
        lmix::Loudness lu; lu.prepare (fsOut);
        for (int i = 0; i < nOut; ++i) lu.process (out.getSample (0, i), out.getSample (1, i));
        uint32_t h[lmix::Loudness::kBins];
        lmix::Loudness::snapshot (lu.hist, h);
        {
            const SpinLock::ScopedLockType l (refLock);
            refBuf = std::move (out); refPos = 0;
            refLufs = (float) lmix::Loudness::integrated (h); refRate = fsOut; refReady = true;
        }
        // analyse (spectre, zones, dynamique) : refBuf n'est remplacé qu'après l'arrêt de ce thread
        if (nOut < (int) (fsOut * 10.0)) { refProgress = -1.0f; return; }                 // trop court pour une analyse fiable (10 s minimum)
        refAnalyzer.start (fsOut, false);
        const int blk = 4096;
        for (int i = 0; i < nOut && ! self.threadShouldExit(); i += blk)
        {
            refAnalyzer.pushWaiting (refBuf.getReadPointer (0, i), refBuf.getReadPointer (1, i), jmin (blk, nOut - i), [&self] { return self.threadShouldExit(); });
            refProgress = (float) i / (float) nOut;
        }
        refAnalyzer.finish();
        while (refAnalyzer.state.load() != mm::MixAnalyzer::done && ! self.threadShouldExit()) Thread::sleep (20);
        if (self.threadShouldExit()) { refAnalyzer.cancel(); return; }
        refReport = refAnalyzer.report;
        refAnalysed = refReport.valid;
        refProgress = 1.0f;
    });
    refJob->startThread (Thread::Priority::low);
}

void MasterMixProcessor::clearReference()
{
    if (refJob != nullptr) refJob->stopThread (8000);
    {
        const SpinLock::ScopedLockType l (refLock);
        refReady = false; refBuf.setSize (2, 0); refName = {}; refPath = {};
    }
    refAnalysed = false; refLoading = false; refRate = 0.0;
    if (auto* p = apvts.getParameter ("mon_ref")) p->setValueNotifyingHost (0.0f);
}

//==============================================================================
//  Analyse du mix
//==============================================================================
void MasterMixProcessor::startAnalysis (bool outputCheck)
{
    // la liste du mix (avec ce qui a été appliqué) est gardée pour le rapport quand on contrôle le master
    if (outputCheck && ! suggestionsAreMaster)
    {
        mixSuggestions.clear();
        for (auto& x : suggestions) if (x.origin == 0) mixSuggestions.push_back (x);
    }
    suggestions.clear();
    analyzer.start (sr, outputCheck);
}

void MasterMixProcessor::finishAnalysis() { analyzer.finish(); }

bool MasterMixProcessor::pollAnalysis()
{
    if (analyzer.state.load() != mm::MixAnalyzer::done) return false;
    analyzer.state = mm::MixAnalyzer::idle;
    const auto& r = analyzer.report;
    if (r.isOutput)
    {
        outputReport = r;
        suggestionsAreMaster = true;
    }
    else
    {
        suggestionsAreMaster = false; mixSuggestions.clear();
        if (r.valid) analyzer.inputReport = r;        // écrit ici (thread de messages) : l'interface et le rapport le lisent sur ce même thread
    }
    if (r.isOutput)
    {
        suggestions = mm::adviseMaster (r, [this] (const char* id) { return pv (id); }, targetLufs, &analyzer.inputReport, delivery());
        // bilan : chaque correction du mix appliquée est remesurée sur le master
        bilan.clear();
        {
            int held = 0, better = 0; StringArray notHeld;
            for (auto& m : mixSuggestions)
            {
                if (! m.applied || m.metric < 0) continue;
                const float after = mm::metricOf (r, m.metric);
                BilanLine b; b.title = m.title; b.before = mm::metricText (m.metric, m.before); b.after = mm::metricText (m.metric, after); b.verdict = mm::verdictOf (m.metric, m.before, after);
                bilan.push_back (b);
                if (b.verdict == 0) ++held;
                else if (b.verdict != 3 && m.metric < mm::MixReport::kZones)
                {
                    // boucle fermée : une correction qui n'a pas tenu reçoit sa retouche, sauf si le contrôle en propose déjà une pour cette zone
                    bool has = false; for (auto& x : suggestions) if (x.metric == m.metric && ! x.changes.empty()) has = true;
                    mm::Suggestion rt;
                    if (! has && mm::retouchFor (r, m.metric, m.title, [this] (const char* id) { return pv (id); }, rt)) suggestions.insert (suggestions.begin(), rt);
                }
                if (b.verdict != 0) { if (b.verdict == 1) ++better; notHeld.add (m.title.toLowerCase() + " (" + b.before + String::fromUTF8 (" → ") + b.after + String::fromUTF8 (b.verdict == 1 ? ", améliorée" : b.verdict == 3 ? ", allée trop loin" : ", inchangée") + ")"); }
            }
            if (! bilan.empty())
            {
                mm::Suggestion x; x.area = mm::Suggestion::health; x.module = mm::kModEq; x.origin = 4;
                x.severity = held == (int) bilan.size() ? 0 : (held + better == (int) bilan.size() ? 1 : 2);
                x.title = String::fromUTF8 ("Bilan des corrections : ") + String (held) + String::fromUTF8 (held > 1 ? " tenues sur " : " tenue sur ") + String ((int) bilan.size());
                x.detail = notHeld.isEmpty() ? String::fromUTF8 ("Chaque correction appliquée après l'analyse du mix a été remesurée sur le master : toutes tiennent. Double-clic sur la carte : le détail, mesure par mesure.")
                                             : String::fromUTF8 ("Remesuré sur le master : ") + notHeld.joinIntoString (" ; ") + String::fromUTF8 (". Une retouche est proposée ci-dessous pour chaque zone du spectre qui n'a pas tenu.");
                suggestions.insert (suggestions.begin(), x);
            }
        }
        // contrôle qualité avant livraison : un résumé en fin de liste, le détail dans Rapport > Contrôle qualité et dans la fiche PDF
        const auto qc = qualityCheck();
        int bad = 0, worst = 0; StringArray names;
        for (auto& q : qc) if (q.state > 0) { ++bad; worst = jmax (worst, q.state); names.add (q.name.toLowerCase()); }
        mm::Suggestion x; x.area = mm::Suggestion::health; x.severity = worst; x.module = mm::kModLimit; x.origin = 3;
        x.title = String::fromUTF8 ("Contrôle qualité ") + mm::Delivery::name (destination.load()) + " : " + String ((int) qc.size() - bad) + " points sur " + String ((int) qc.size());
        x.detail = bad == 0 ? String::fromUTF8 ("Tous les points de contrôle sont conformes : le master peut être livré.")
                            : String::fromUTF8 ("À revoir : ") + names.joinIntoString (", ") + String::fromUTF8 (". Détail dans Rapport > Contrôle qualité avant livraison.");
        suggestions.push_back (x);
    }
    else suggestions = mm::adviseMix (r, &targetLufs, delivery());
    ++analysisGeneration;
    return true;
}

void MasterMixProcessor::applySuggestion (int index, bool record)
{
    if (! isPositiveAndBelow (index, (int) suggestions.size())) return;
    auto& sg = suggestions[(size_t) index];
    if (sg.applied) return;
    if (record) pushHistory (String::fromUTF8 ("Avant « ") + sg.title + String::fromUTF8 (" »"));
    // dosage : seulement pour les corrections de l'analyse du mix (pas les retouches du contrôle, ni le fichier, ni le volume)
    const bool dosed = ! suggestionsAreMaster && sg.origin == 0 && sg.area != mm::Suggestion::health && ! std::isfinite (sg.planGain);
    const float amt = dosed ? jlimit (0.25f, 1.5f, dosage.load() / 100.0f) : 1.0f;
    appliedLog.add (Time::getCurrentTime().toString (false, true, false, true) + "  " + sg.title + (amt != 1.0f ? String::fromUTF8 ("  (dosage ") + String (dosage.load()) + " %)" : String()));
    float glue = 0; for (auto& c : sg.changes) if (c.kind == mm::Change::master && c.id == "vmu_makeup") glue = c.value / 0.8f;
    for (auto& c : sg.changes)
    {
        switch (c.kind)
        {
            case mm::Change::master:
            {
                float v = c.value;
                if (amt != 1.0f)
                {
                    if (c.id == "tone_tilt" || c.id == "tone_air" || c.id == "vmu_makeup" || c.id == "con_drive" || c.id == "xfmr_drive" || c.id == "tape_drive" || c.id == "vca_makeup") v *= amt;
                    else if (c.id == "st_width") v = 100.0f + (v - 100.0f) * amt;
                    else if (c.id == "vmu_thresh") v += glue * (1.0f - amt);
                }
                setParam (c.id, v);
                break;
            }
            case mm::Change::sub:
            {
                AudioProcessor* p = c.target == "comp" ? (AudioProcessor*) &comp : c.target == "multi" ? (AudioProcessor*) &multi
                                  : c.target == "lim" ? (AudioProcessor*) &lim : (AudioProcessor*) &console;
                setSubParam (*p, c.id, c.value);
                break;
            }
            case mm::Change::eqBand:
            {
                // une bande déjà là au même endroit est réutilisée plutôt que doublée
                int k = -1;
                for (int b = 0; b < qmix::kNumBands; ++b)
                {
                    const auto v = eq.bandValues (b);
                    if (v.used && v.type == c.type && std::abs (std::log2 (v.freq / c.freq)) < 0.35) { k = b; break; }
                }
                float gain = c.gain * amt;
                if (k >= 0 && c.relative) gain = jlimit (-12.0f, 12.0f, (float) eq.bandValues (k).gain + c.gain);   // retouche
                if (k >= 0 && c.relative)
                {
                    eq.setBandParam (k, "gain", gain);
                    setParam ("eq_on", 1.0f);
                    break;
                }
                if (k < 0) k = eq.createBand (c.freq, gain, c.type);
                if (k < 0) break;
                // L'assistant décrit ses bandes avec un Q classique, une pente en crans (6, 12, 18, 24... dB/oct) et un seuil en dB :
                // conversion vers les réglages de l'EQ actuel, par les mêmes règles que celles qui rouvrent les anciens projets.
                {
                    static const double oldSlopes[9] = { 6, 12, 18, 24, 30, 36, 48, 72, 96 };
                    const bool shelf = c.type == qmix::lowShelf || c.type == qmix::highShelf || c.type == qmix::tiltShelf;
                    const bool cut = c.type == qmix::lowCut || c.type == qmix::highCut;
                    float q = jlimit (0.025f, 40.0f, c.q * 1.41421356f);
                    if (shelf) q = jlimit (0.025f, 40.0f, (float) std::pow ((double) q, 1.0 / qmix::kShelfQExp));
                    float pos = (float) qmix::slopePosFromDb (c.type == qmix::bell ? 12.0 : oldSlopes[jlimit (0, 8, c.slope)]);
                    if (shelf || c.type == qmix::bandPass) pos = 0.2f;
                    if (cut) pos = jmax (0.1f, pos);
                    eq.setBandParam (k, "freq", c.freq);
                    eq.setBandParam (k, "gain", c.type == qmix::tiltShelf ? gain * 0.5f : gain);
                    eq.setBandParam (k, "q", q);
                    eq.setBandParam (k, "place", (float) c.place);
                    eq.setBandParam (k, "slope", pos);
                    eq.setBandParam (k, "dyn", c.dyn ? 1.0f : 0.0f);
                    if (c.dyn)
                    {
                        // seuil automatique : la bande ne descend que sur les pointes, que le mix arrive fort ou faible
                        eq.setBandParam (k, "dynauto", c.threshAuto ? 0.0f : 1.0f);
                        eq.setBandParam (k, "thresh", c.threshAuto ? 0.6666667f : (float) qmix::threshPosFromDb (c.thresh));
                        eq.setBandParam (k, "range", c.range * amt);
                    }
                    else eq.setBandParam (k, "range", 0.0f);
                }
                setParam ("eq_on", 1.0f);
                break;
            }
        }
    }
    if (std::isfinite (sg.planGain))
    {
        // Plan de volume : le limiteur est rejoué derrière la chaîne telle qu'elle est réglée maintenant (les compresseurs
        // ont déjà arrondi les crêtes, l'EQ et la couleur ont déplacé le niveau) : son gain et la sonie visée en sortent.
        std::vector<float> chain;
        const double mean = chainGains (&chain);
        const auto lm = mm::MixReport::LimModel::forStyle ((int) pv ("lim_style"));
        const auto plan = mm::planVolume (analyzer.inputReport, chain.empty() ? nullptr : &chain, &lm, delivery());
        if (plan.ok && ! chain.empty())
        {
            setParam ("lim_gain", (float) jlimit (-12.0, 30.0, plan.gain));
            targetLufs = (float) plan.lufs;
            sg.title = String::fromUTF8 ("Volume final : ") + String (plan.lufs, 1) + " LUFS";
        }
        else setParam ("lim_gain", (float) jlimit (-12.0, 30.0, sg.planGain - mean));
    }
    if (sg.module >= 0) selectedModule = sg.module;
    sg.applied = true;
    presetDirty = true;
}

// Sonie (pondération K, BS.1770) que la chaîne réglée à cet instant ajoute ou retire avant le limiteur,
// calculée sur le spectre moyen du mix analysé (Mid et Side séparés pour les bandes M / S de l'EQ).
double MasterMixProcessor::chainGains (std::vector<float>* perBlock) const
{
    const auto& r = analyzer.inputReport;
    double db = pv ("in_gain");
    if (perBlock != nullptr) perBlock->clear();
    if (! r.valid) return db;
    mm::Biquad ks, kh, lo, hi, air;
    ks.kShelf (sr); kh.kHighPass (sr);
    const bool eqOn = pv ("eq_on") > 0.5f;
    lo.lowShelf1 (250.0, -pv ("tone_tilt") * 0.5, sr); hi.highShelf1 (4000.0, pv ("tone_tilt") * 0.5, sr); air.highShelf1 (10000.0, pv ("tone_air"), sr);
    std::vector<std::pair<qmix::Design, int>> bands;
    if (eqOn)
        for (int b = 0; b < qmix::kNumBands; ++b)
        {
            const auto v = eq.bandValues (b);
            if (! v.used || ! v.on) continue;
            bands.push_back ({ qmix::designAnalog (v.type, v.freq, qmix::hasGain (v.type) ? v.gain : 0.0, v.q, v.slope), v.place });
        }
    const bool stOn = pv ("st_on") > 0.5f, monoOn = stOn && pv ("st_mono") > 20.5f;
    const double sideGain = stOn ? std::pow (pv ("st_width") * 0.01, 2.0) : 1.0;
    mm::Biquad hp1, hp2;
    if (monoOn)
    {
        if (pv ("st_slope") < 0.5f) hp1.highPass (pv ("st_mono"), 0.7071, sr);
        else { hp1.highPass (pv ("st_mono"), 0.5412, sr); hp2.highPass (pv ("st_mono"), 1.3066, sr); }
    }
    // réponse en fréquence du transformateur et de la tête de la bande (leur couleur change aussi la sonie)
    mm::Transformer xf; mm::Tape tp;
    const bool xfOn = pv ("comp_on") > 0.5f && (int) pv ("xfmr_type") != mm::Transformer::off, tpOn = pv ("sat_on") > 0.5f;
    if (xfOn) { xf.prepare (osRate); xf.design ((int) pv ("xfmr_type")); }
    if (tpOn) { tp.prepare (osRate); tp.design ((int) pv ("tape_speed"), pv ("tape_mix") * 0.01); }
    double pin = 0, pout = 0, poutEq = 0;
    for (int b = 0; b < mm::MixReport::kBands; ++b)
    {
        const double f = mm::MixReport::bandHz (b);
        if (f > sr * 0.45) break;
        const double P = std::pow (10.0, r.ltas[(size_t) b] / 10.0), Ps = std::min (P, std::pow (10.0, r.sideLtas[(size_t) b] / 10.0)), Pm = P - Ps;
        const double kw = ks.mag2 (f, sr) * kh.mag2 (f, sr);
        double gm = 1, gs = 1;
        for (auto& [d, place] : bands)
        {
            const double m2 = qmix::analogMag2 (d, f);
            if (place == qmix::mid) gm *= m2;
            else if (place == qmix::side) gs *= m2;
            else if (place == qmix::left || place == qmix::right) { gm *= 0.5 * (1.0 + m2); gs *= 0.5 * (1.0 + m2); }
            else { gm *= m2; gs *= m2; }
        }
        gs *= sideGain * (monoOn ? hp1.mag2 (f, sr) * hp2.mag2 (f, sr) : 1.0);      // imageur : largeur et grave en mono (Side seulement)
        const double t = eqOn ? lo.mag2 (f, sr) * hi.mag2 (f, sr) * air.mag2 (f, sr) : 1.0;
        double colour = 1.0;
        if (xfOn) colour *= xf.lowA[0].mag2 (f, osRate) * xf.lowB[0].mag2 (f, osRate) * xf.top[0].mag2 (f, osRate);
        if (tpOn) colour *= tp.bump[0].mag2 (f, osRate) * tp.dip[0].mag2 (f, osRate) * tp.hf[0].mag2 (f, osRate);
        pin += P * kw; poutEq += (Pm * gm + Ps * gs) * t * kw; pout += (Pm * gm + Ps * gs) * t * colour * kw;
    }
    const double pre = db + (pin > 0 && poutEq > 0 ? 10.0 * std::log10 (poutEq / pin) : 0.0);   // niveau à l'entrée des compresseurs
    if (pin > 0 && pout > 0) db += 10.0 * std::log10 (pout / pin);
    // Vari-Mu et VCA : leur travail est rejoué sur l'enveloppe du morceau (blocs de 2,5 ms : niveau efficace pour la
    // cellule du Vari-Mu, crête pour le VCA), avec leurs courbes, leurs temps et leur gain de compensation. Avant, seule
    // une part fixe du gain de compensation était comptée : le master sortait jusqu'à 1,5 dB plus fort que le plan.
    const size_t N = r.blkMs.size();
    if (perBlock != nullptr && r.blkPk.size() == N) perBlock->assign (N, (float) db);
    if (pv ("comp_on") > 0.5f && N > 200 && r.blkPk.size() == N && r.blkRaw.size() == N && r.blkSc.size() == N)
    {
        const bool mu = pv ("comp_type") > 0.5f, vcaOn = pv ("vca_on") > 0.5f;
        if (mu || vcaOn)
        {
            const double dt = mm::MixReport::kBlkSec * 1000.0;
            const auto& det = pv ("vca_sc") > 0.5f ? r.blkSc : r.blkRaw;      // ce que les détecteurs entendent (filtre de sidechain)
            // VCA : détecteur de crête. Attaque rapide : il suit la crête du bloc ; attaque lente : il suit le niveau moyen.
            const double vAtk = mm::VcaComp::attackAt ((int) pv ("vca_attack"));
            const double wPk = jlimit (0.0, 1.0, 1.0 - (std::log10 (vAtk) + 0.5) / 1.5);
            auto co = [dt] (double ms) { return 1.0 - std::exp (-dt / std::max (0.05, ms)); };
            const double muT = pv ("vmu_thresh"), muMk = pv ("vmu_makeup");
            const bool muLim = pv ("vmu_limit") > 0.5f;
            const double muA = co (mm::VariMu::attackAt ((int) pv ("vmu_attack"))), muRel = mm::VariMu::releaseAt ((int) pv ("vmu_release")), muR = co (std::min (muRel, 600.0)), muSR = co (muRel);
            const double vT = pv ("vca_thresh"), vMk = pv ("vca_makeup"), vMix = pv ("vca_mix") * 0.01, slope = 1.0 - 1.0 / mm::VcaComp::ratioAt ((int) pv ("vca_ratio"));
            const double vRelMs = mm::VcaComp::releaseAt ((int) pv ("vca_release"));
            const double vA = co (std::max (dt, vAtk)), vR = co (vRelMs < 0 ? 250.0 : vRelMs);
            double eMu = 0, eMuSlow = 0, eV = 0, sp = 0, spg = 0;
            for (size_t i = 0; i < N; ++i)
            {
                const double p = r.blkMs[i];
                double g = 0;                                            // gain du bloc (dB)
                if (mu)
                {
                    const double over = std::max (0.0, 10.0 * std::log10 (det[i] + 1e-24) + pre - muT);
                    const double want = muLim ? over * (1.0 - 1.0 / (4.0 + over * 0.6)) : over * (1.0 - 1.0 / (1.5 + over * 0.30)) * (1.0 - std::exp (-over * 0.35));
                    eMu += (want - eMu) * (want > eMu ? muA : muR);
                    eMuSlow += (eMu - eMuSlow) * (eMu > eMuSlow ? muA * 0.25 : muSR);
                    g += muMk - (muRel > 1000.0 ? std::max (eMu * 0.55, eMuSlow) : eMu);
                }
                if (vcaOn)
                {
                    const double lvl = wPk * r.blkPk[i] + (1.0 - wPk) * 10.0 * std::log10 (det[i] + 1e-24);
                    const double over = lvl + pre + g - vT, knee = 6.0;
                    double want = 0;
                    if (over > knee * 0.5) want = over * slope;
                    else if (over > -knee * 0.5) { const double t = over + knee * 0.5; want = slope * t * t / (2.0 * knee); }
                    eV += (want - eV) * (want > eV ? vA : vR);
                    g += mm::gainToDb (1.0 - vMix + vMix * mm::dbToGain (vMk - eV));
                }
                sp += p; spg += p * std::pow (10.0, g * 0.1);
                if (perBlock != nullptr) (*perBlock)[i] += (float) g;
            }
            if (sp > 0 && spg > 0) db += 10.0 * std::log10 (spg / sp);
        }
    }
    return db;
}

void MasterMixProcessor::applyAll()
{
    const int keep = selectedModule.load();
    pushHistory (String::fromUTF8 ("Avant « Tout appliquer »"));
    // les résonances restent à valider à l'oreille ; le plan de volume passe en dernier, une fois la chaîne réglée
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < (int) suggestions.size(); ++i)
        {
            const auto& sg = suggestions[(size_t) i];
            if (sg.manual || std::isfinite (sg.planGain) != (pass == 1)) continue;
            applySuggestion (i, false);
        }
    selectedModule = keep;
}

//==============================================================================
//  Presets
//==============================================================================
int MasterMixProcessor::getNumPrograms() { return 1; }
void MasterMixProcessor::setCurrentProgram (int index) { if (index == 0) loadFactoryPreset (0); }
const String MasterMixProcessor::getProgramName (int index) { return index == 0 ? String ("Neutre") : String(); }

// « Neutre » : tous les moteurs et MasterMix à leurs réglages d'usine, EQ vidé (phase linéaire)
void MasterMixProcessor::loadFactoryPreset (int)
{
    for (AudioProcessor* p : std::initializer_list<AudioProcessor*> { &console, &eq, &comp, &multi, &lim })
        for (auto* q : p->getParameters())
            if (auto* rp = dynamic_cast<RangedAudioParameter*> (q))
                rp->setValueNotifyingHost (rp->getDefaultValue());
    setSubParam (multi, "multi", 1.0f);
    setSubParam (multi, "phase", 1.0f);
    setSubParam (console, "autogain", 1.0f);
    for (auto* q : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (q))
        {
            const auto id = rp->paramID;
            if (id == "power" || id.startsWith ("mon_")) continue;
            rp->setValueNotifyingHost (rp->getDefaultValue());
        }
    forceMasterToSubs();
    eq.phaseMode = qmix::linearPhase;
    for (int b = 0; b < qmix::kNumBands; ++b) if (eq.bandValues (b).used) eq.deleteBand (b);
    for (auto& g : moduleGainDb) g = 0.0f;
    currentPreset = 0;
    presetName = "Neutre";
    presetDirty = false;
    ++presetSerial;
    resetMeters = true;
}

//==============================================================================
//  État
//==============================================================================
static String subState (AudioProcessor& p) { MemoryBlock mb; p.getStateInformation (mb); return mb.toBase64Encoding(); }
static void subRestore (AudioProcessor& p, const String& s) { MemoryBlock mb; if (s.isNotEmpty() && mb.fromBase64Encoding (s)) p.setStateInformation (mb.getData(), (int) mb.getSize()); }

ValueTree MasterMixProcessor::saveFullTree() const
{
    ValueTree t ("MASTERMIXSTATE");
    t.appendChild (const_cast<AudioProcessorValueTreeState&> (apvts).copyState(), nullptr);
    t.setProperty ("order", orderString(), nullptr);
    t.setProperty ("engineGen", 2, nullptr);          // génération des moteurs embarqués (2 : EQ à pente continue et seuil automatique)
    t.setProperty ("eqMode", eq.phaseMode.load(), nullptr);
    t.setProperty ("eqQuality", eq.lpQuality.load(), nullptr);
    t.setProperty ("eqFlavour", eq.analogFlavour.load(), nullptr);
    auto* self = const_cast<MasterMixProcessor*> (this);
    t.setProperty ("console", subState (self->console), nullptr);
    t.setProperty ("eq", subState (self->eq), nullptr);
    t.setProperty ("comp", subState (self->comp), nullptr);
    t.setProperty ("multi", subState (self->multi), nullptr);
    t.setProperty ("lim", subState (self->lim), nullptr);
    t.setProperty ("preset", currentPreset.load(), nullptr);
    t.setProperty ("presetName", presetName, nullptr);
    t.setProperty ("presetDirty", presetDirty.load(), nullptr);
    return t;
}

void MasterMixProcessor::loadFullTree (const ValueTree& t, bool keepListening)
{
    subRestore (console, t.getProperty ("console").toString());
    subRestore (eq, t.getProperty ("eq").toString());
    subRestore (comp, t.getProperty ("comp").toString());
    subRestore (multi, t.getProperty ("multi").toString());
    subRestore (lim, t.getProperty ("lim").toString());
    setSubParam (multi, "multi", 1.0f);
    eq.phaseMode = (int) t.getProperty ("eqMode", (int) qmix::linearPhase);
    eq.lpQuality = (int) t.getProperty ("eqQuality", 1);
    eq.analogFlavour = (int) t.getProperty ("eqFlavour", 0);
    if ((int) t.getProperty ("engineGen", 1) < 2)
    {
        // Projet d'avant les moteurs actuels : l'EQ convertit lui-même ses bandes (Q, pentes, seuils). Ses bandes dynamiques avaient
        // un seuil fixe, que le détecteur actuel franchit bien plus souvent (jusqu'à 2 dB de moins en moyenne sur la bande, mesuré) :
        // elles passent au seuil automatique, qui n'agit que sur les pointes, comme avant.
        for (int b = 0; b < qmix::kNumBands; ++b)
        {
            const auto v = eq.bandValues (b);
            if (v.used && v.dyn && std::abs (v.range) > 0.005f) { eq.setBandParam (b, "dynauto", 0.0f); eq.setBandParam (b, "thresh", 0.6666667f); }
        }
    }
    auto st = t.getChildWithName (apvts.state.getType());
    if (st.isValid())
    {
        // Annulation, A / B, PDF : Power et les écoutes restent comme ils sont (avant, annuler un réglage coupait aussi
        // le niveau égal ou le delta en cours). Ouverture d'un projet : Power comme enregistré, écoutes au neutre.
        static const char* ids[5] = { "power", "mon_match", "mon_delta", "mon_listen", "mon_ref" };
        float cur[5]; for (int i = 0; i < 5; ++i) cur[i] = pv (ids[i]);
        apvts.replaceState (st);
        for (int i = keepListening ? 0 : 1; i < 5; ++i) setParam (ids[i], keepListening ? cur[i] : 0.0f);
        if (! keepListening) normListen = false;
    }
    setOrderFromString (t.getProperty ("order").toString());
    currentPreset = (int) t.getProperty ("preset", 0);
    presetName = t.getProperty ("presetName", "Neutre").toString();
    presetDirty = (bool) t.getProperty ("presetDirty", false);
    ++presetSerial;
    forceMasterToSubs();
}

void MasterMixProcessor::switchAB (int slot)
{
    slot = jlimit (0, 1, slot);
    const int cur = abSlot.load();
    if (slot == cur) return;
    pushHistory (String::fromUTF8 ("Avant passage en ") + (slot == 0 ? "A" : "B"));
    abState[cur] = saveFullTree();
    if (abState[slot].isValid()) loadFullTree (abState[slot], true);
    abSlot = slot;
}

void MasterMixProcessor::getStateInformation (MemoryBlock& dest)
{
    ValueTree t ("MASTERMIX");
    // pendant une écoute « avant », ce sont les réglages actuels (mis de côté) qui sont enregistrés
    t.appendChild (comparing.load() && compareState.isValid() ? compareState.createCopy() : saveFullTree(), nullptr);
    t.setProperty ("destination", destination.load(), nullptr);
    const int other = 1 - abSlot.load();
    if (abState[other].isValid()) { ValueTree ab ("AB"); ab.appendChild (abState[other].createCopy(), nullptr); t.appendChild (ab, nullptr); }
    t.setProperty ("abSlot", abSlot.load(), nullptr);
    t.removeProperty ("uiSize", nullptr);
    t.setProperty ("glow", glowIdx.load(), nullptr);
    t.setProperty ("target", targetIdx.load(), nullptr);
    t.setProperty ("resetOnPlay", resetOnPlay.load(), nullptr);
    t.setProperty ("dosage", dosage.load(), nullptr);
    t.setProperty ("selected", selectedModule.load(), nullptr);
    StringArray mm;
    auto& params = getParameters();
    for (int c = 0; c < 128; ++c)
    {
        const int pi = ccMap[c].load();
        if (pi >= 0 && pi < params.size())
            if (auto* rp = dynamic_cast<RangedAudioParameter*> (params[pi])) mm.add (String (c) + "=" + rp->paramID);
    }
    t.setProperty ("midiMap", mm.joinIntoString (";"), nullptr);
    t.setProperty ("album", albumName, nullptr);
    t.setProperty ("trackId", trackId, nullptr);
    t.setProperty ("reference", refPath, nullptr);
    t.setProperty ("infoTitle", info.title, nullptr); t.setProperty ("infoArtist", info.artist, nullptr);
    t.setProperty ("infoLabel", info.label, nullptr); t.setProperty ("infoEngineer", info.engineer, nullptr);
    if (auto xml = t.createXml()) copyXmlToBinary (*xml, dest);
}

void MasterMixProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    auto t = ValueTree::fromXml (*xml);
    if (! t.hasType ("MASTERMIX")) return;
    loadFullTree (t.getChildWithName ("MASTERMIXSTATE"), false);
    abSlot = jlimit (0, 1, (int) t.getProperty ("abSlot", 0));
    abState[0] = {}; abState[1] = {};
    auto ab = t.getChildWithName ("AB");
    if (ab.isValid())
    {
        auto o = ab.getChildWithName ("MASTERMIXSTATE");
        if (o.isValid()) abState[1 - abSlot.load()] = o.createCopy();
    }
    comparing = false; compareState = {};
    destination = jlimit (0, mm::Delivery::kCount - 1, (int) t.getProperty ("destination", 0));
    glowIdx = jlimit (0, 3, (int) t.getProperty ("glow", 2));
    targetIdx = (int) t.getProperty ("target", 0);
    resetOnPlay = (bool) t.getProperty ("resetOnPlay", true);
    dosage = jlimit (50, 125, (int) t.getProperty ("dosage", 100));
    selectedModule = jlimit (0, (int) numModules - 1, (int) t.getProperty ("selected", (int) mEq));
    albumName = t.getProperty ("album", albumName).toString();
    if (t.getProperty ("trackId").toString().isNotEmpty()) trackId = t.getProperty ("trackId").toString();
    info.title = t.getProperty ("infoTitle").toString(); info.artist = t.getProperty ("infoArtist").toString();
    info.label = t.getProperty ("infoLabel").toString(); info.engineer = t.getProperty ("infoEngineer").toString();
    // le morceau de référence revient avec le projet (relu en arrière-plan par le timer)
    {
        const String rp = t.getProperty ("reference").toString();
        if (rp.isNotEmpty() && rp != refPath) { refPath = rp; refReload = true; }
    }
    for (auto& x : ccMap) x = -1;
    for (auto& e : StringArray::fromTokens (t.getProperty ("midiMap").toString(), ";", ""))
    {
        const int c = e.upToFirstOccurrenceOf ("=", false, false).getIntValue();
        const int pi = paramIndexOf (e.fromFirstOccurrenceOf ("=", false, false));
        if (isPositiveAndBelow (c, 128) && pi >= 0) ccMap[c] = pi;
    }
}

//==============================================================================
AudioProcessorEditor* MasterMixProcessor::createEditor() { return new MasterMixEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MasterMixProcessor(); }

//==============================================================================
//  Bande d'EQ écoutée seule (thread audio)
//==============================================================================
void MasterMixProcessor::bandSolo (float* L, float* R, int n, int band)
{
    const auto v = eq.bandValues (band);
    if (! v.used) { soloBand = -1; return; }
    const double f = jlimit (20.0, sr * 0.45, (double) v.freq);
    const double q = (v.type == qmix::bell || v.type == qmix::notch || v.type == qmix::bandPass) ? jlimit (0.3, 12.0, (double) v.q) : 0.71;
    const int mode = v.type == qmix::lowShelf || v.type == qmix::lowCut ? 1 : v.type == qmix::highShelf || v.type == qmix::highCut ? 2 : 0;
    if (f != bandF || q != bandQ || mode * 8 + v.place != bandPlace)
    {
        bandF = f; bandQ = q; bandPlace = mode * 8 + v.place;
        for (auto& b : bandBp)
        {
            if (mode == 1) b.lowPass (f, 0.71, sr);        // plateau ou coupe-bas : ce qui est sous la fréquence
            else if (mode == 2) b.highPass (f, 0.71, sr);
            else b.bandPass (f, q, sr);
        }
    }
    for (int i = 0; i < n; ++i)
    {
        const double l = preEq.getSample (0, i), r = preEq.getSample (1, i);
        switch (v.place)
        {
            case qmix::mid:   { const float y = (float) bandBp[0].tick (0.5 * (l + r)); L[i] = R[i] = y; break; }
            case qmix::side:  { const float y = (float) bandBp[0].tick (0.5 * (l - r)); L[i] = R[i] = y; break; }
            case qmix::left:  { const float y = (float) bandBp[0].tick (l); L[i] = R[i] = y; break; }
            case qmix::right: { const float y = (float) bandBp[0].tick (r); L[i] = R[i] = y; break; }
            default:          L[i] = (float) bandBp[0].tick (l); R[i] = (float) bandBp[1].tick (r); break;
        }
    }
}

//==============================================================================
//  Annulation et historique
//==============================================================================
void MasterMixProcessor::pushHistory (const String& label)
{
    endCompare();
    Snapshot sn;
    sn.label = label; sn.when = Time::getCurrentTime(); sn.state = saveFullTree();
    for (auto& x : suggestions) sn.applied.push_back (x.applied);
    history.push_back (std::move (sn));
    if (history.size() > 40) history.erase (history.begin());
}

bool MasterMixProcessor::undo()
{
    endCompare();
    if (history.empty()) return false;
    auto sn = std::move (history.back());
    history.pop_back();
    loadFullTree (sn.state, true);
    if (sn.applied.size() == suggestions.size())
        for (size_t i = 0; i < suggestions.size(); ++i) suggestions[i].applied = sn.applied[i];
    appliedLog.add (Time::getCurrentTime().toString (false, true, false, true) + String::fromUTF8 ("  annulé : ") + sn.label);
    presetDirty = true;
    return true;
}

void MasterMixProcessor::restoreHistory (int index)
{
    if (! isPositiveAndBelow (index, (int) history.size())) return;
    const auto sn = history[(size_t) index];
    pushHistory (String::fromUTF8 ("Avant retour à ") + sn.when.toString (false, true, true, true));
    loadFullTree (sn.state, true);
    if (sn.applied.size() == suggestions.size())
        for (size_t i = 0; i < suggestions.size(); ++i) suggestions[i].applied = sn.applied[i];
    presetDirty = true;
}

//==============================================================================
//  Référence : comparaison
//==============================================================================
std::vector<mm::Suggestion> MasterMixProcessor::referenceAdvice() const
{
    std::vector<mm::Suggestion> out;
    if (! refAnalysed.load()) return out;
    const auto& rf = refReport;
    const bool haveOut = outputReport.valid;
    const auto& cur = haveOut ? outputReport : analyzer.inputReport;
    if (! cur.valid) return out;
    auto add = [&] (mm::Suggestion::Area a, int sev, String t, String d, std::vector<mm::Change> c, int mod)
    { mm::Suggestion x; x.area = a; x.severity = sev; x.title = String::fromUTF8 ("Référence : ") + t; x.detail = d; x.changes = std::move (c); x.module = mod; x.origin = 1; out.push_back (x); };
    const String what = haveOut ? String::fromUTF8 ("le master") : String::fromUTF8 ("le mix"), whose = haveOut ? String::fromUTF8 ("du master") : String::fromUTF8 ("du mix");
    // Courbe de correspondance : écart des deux spectres (calés entre 200 Hz et 8 kHz, lissés sur une octave), ramené à
    // une inclinaison de la tonalité puis à cinq cloches larges au plus. 60 % du chemin, 3 dB par bande au maximum :
    // le reste se juge à l'oreille, en écoute à volume égal.
    {
        const int NB = mm::MixReport::kBands;
        auto fOf = [] (int b) { return mm::MixReport::bandHz (b); };
        double mr = 0, mc = 0; int c = 0;
        for (int b = 0; b < NB; ++b) if (fOf (b) >= 200 && fOf (b) <= 8000) { mr += rf.ltas[(size_t) b]; mc += cur.ltas[(size_t) b]; ++c; }
        mr /= jmax (1, c); mc /= jmax (1, c);
        std::vector<double> d ((size_t) NB, 0.0), raw ((size_t) NB, 0.0);
        const double fMax = jmin (16000.0, sr * 0.4);
        for (int b = 0; b < NB; ++b) raw[(size_t) b] = (rf.ltas[(size_t) b] - mr) - (cur.ltas[(size_t) b] - mc);
        for (int b = 0; b < NB; ++b)
        {
            double a = 0; int k = 0;
            for (int q = b - 3; q <= b + 3; ++q) if (q >= 0 && q < NB && fOf (q) >= 35 && fOf (q) <= fMax) { a += raw[(size_t) q]; ++k; }
            d[(size_t) b] = (fOf (b) >= 40 && fOf (b) <= fMax && k > 0) ? 0.6 * a / k : 0.0;
        }
        double before = 0; int nb = 0;
        for (int b = 0; b < NB; ++b) if (fOf (b) >= 40 && fOf (b) <= fMax) { before += d[(size_t) b] * d[(size_t) b]; ++nb; }
        before = std::sqrt (before / jmax (1, nb)) / 0.6;
        const std::vector<double> want = d;                    // correction voulue (60 % de l'écart lissé)
        std::vector<mm::Change> ch;
        // 1. inclinaison (Baxandall) : pente de l'écart entre 200 Hz et 8 kHz
        {
            double sx = 0, sy = 0, sxx = 0, sxy = 0; int m = 0;
            for (int b = 0; b < NB; ++b) { const double f = fOf (b); if (f < 200 || f > 8000) continue; const double x = std::log2 (f / 1000.0); sx += x; sy += d[(size_t) b]; sxx += x * x; sxy += x * d[(size_t) b]; ++m; }
            const double sl = (m * sxy - sx * sy) / jmax (1e-9, m * sxx - sx * sx);
            const double tilt = jlimit (-3.0, 3.0, sl * 4.0);
            if (std::abs (tilt) >= 0.4)
            {
                mm::Biquad lo, hi; lo.lowShelf1 (250.0, -tilt * 0.5, sr); hi.highShelf1 (4000.0, tilt * 0.5, sr);
                for (int b = 0; b < NB; ++b) if (fOf (b) < sr * 0.45) d[(size_t) b] -= 10.0 * std::log10 (lo.mag2 (fOf (b), sr) * hi.mag2 (fOf (b), sr));
                ch.push_back (mm::Change::m ("tone_tilt", (float) jlimit (-6.0, 6.0, pv ("tone_tilt") + tilt)));
            }
        }
        // 2. cloches larges sur ce qui reste, de la plus grande à la plus petite
        int bells = 0;
        for (int it = 0; it < 5; ++it)
        {
            int bb = -1; double best = 0.8;
            for (int b = 0; b < NB; ++b) if (fOf (b) >= 40 && fOf (b) <= fMax && std::abs (d[(size_t) b]) > best) { best = std::abs (d[(size_t) b]); bb = b; }
            if (bb < 0) break;
            const double g = jlimit (-3.0, 3.0, d[(size_t) bb]);
            int lo = bb, hi = bb;
            while (lo > 0 && d[(size_t) lo - 1] * g > 0 && std::abs (d[(size_t) lo - 1]) > 0.5 * std::abs (g)) --lo;
            while (hi < NB - 1 && d[(size_t) hi + 1] * g > 0 && std::abs (d[(size_t) hi + 1]) > 0.5 * std::abs (g)) ++hi;
            const double oct = jlimit (0.5, 3.0, (hi - lo + 1) / 6.0), q = jlimit (0.45, 2.5, std::sqrt (std::pow (2.0, oct)) / (std::pow (2.0, oct) - 1.0));
            const double f = fOf (bb);
            const auto des = qmix::designAnalog (qmix::bell, f, g, q, 3);
            for (int b = 0; b < NB; ++b) d[(size_t) b] -= 10.0 * std::log10 (jmax (1e-12, qmix::analogMag2 (des, fOf (b))));
            ch.push_back (mm::Change::more (qmix::bell, (float) f, (float) g, (float) q));
            ++bells;
        }
        // écart restant après la correction posée : écart lissé - (correction voulue - ce que les bandes n'ont pas su suivre)
        double after = 0;
        for (int b = 0; b < NB; ++b) if (fOf (b) >= 40 && fOf (b) <= fMax) { const double rest = want[(size_t) b] / 0.6 - (want[(size_t) b] - d[(size_t) b]); after += rest * rest; }
        after = std::sqrt (after / jmax (1, nb));
        if (! ch.empty())
        {
            ch.push_back (mm::Change::m ("eq_on", 1.0f));
            add (mm::Suggestion::tone, before > 2.5 ? 1 : 0, String::fromUTF8 ("courbe de correspondance"),
                 String::fromUTF8 ("Les spectres ") + whose + String::fromUTF8 (" et de la référence s'écartent de ") + String (before, 1)
                 + String::fromUTF8 (" dB en moyenne (40 Hz - 16 kHz, lissés sur une octave). ")
                 + (ch.front().kind == mm::Change::master ? String::fromUTF8 ("J'incline la tonalité et je pose ") : String::fromUTF8 ("Je pose "))
                 + String (bells) + String::fromUTF8 (bells > 1 ? " cloches larges" : " cloche large") + String::fromUTF8 (" dans l'EQ, pour 60 % du chemin (3 dB par bande au plus) : écart prévu ensuite ")
                 + String (after, 1) + String::fromUTF8 (" dB. Le reste se juge à l'oreille, en écoute à volume égal ; relancez « Contrôler le master » puis ce rapprochement pour affiner."),
                 ch, mm::kModEq);
        }
    }
    // largeur
    const float dSide = rf.sideDb - cur.sideDb;
    if (std::abs (dSide) > 2.5f)
        add (mm::Suggestion::stereo, 0, dSide > 0 ? String::fromUTF8 ("image plus large") : String::fromUTF8 ("image plus serrée"),
             String::fromUTF8 ("Le Side de la référence est à ") + mm::db1 (rf.sideDb) + String::fromUTF8 (" du total, celui ") + whose + String::fromUTF8 (" à ") + mm::db1 (cur.sideDb)
             + String::fromUTF8 (". J'ajuste la largeur au-dessus du grave (le grave reste mono)."),
             { mm::Change::m ("st_on", 1.0f), mm::Change::m ("st_width", (float) jlimit (60.0, 160.0, pv ("st_width") + jlimit (-25.0, 25.0, (double) dSide * 6.0))) }, mm::kModStereo);
    // sonie et dynamique (le master seulement)
    if (haveOut)
    {
        const double dI = rf.integrated - cur.integrated;
        if (std::abs (dI) > 1.0)
        {
            String d = String::fromUTF8 ("La référence est à ") + String (rf.integrated, 1) + String::fromUTF8 (" LUFS (PLR ") + String (rf.plr, 1) + String::fromUTF8 (" dB), le master à ")
                     + String (cur.integrated, 1) + String::fromUTF8 (" LUFS (PLR ") + String (cur.plr, 1) + " dB). ";
            float g = (float) jlimit (-4.0, 4.0, dI);
            if (dI > 0 && cur.plr - g < 6.5)
            {
                g = (float) jmax (0.0, cur.plr - 6.5);
                d += String::fromUTF8 ("La rattraper entièrement écraserait le master : je monte de ") + mm::db1 (g) + String::fromUTF8 (" seulement, le reste viendrait de la compression ou du mix.");
            }
            else d += dI > 0 ? String::fromUTF8 ("Je monte le limiteur d'autant.") : String::fromUTF8 ("Le master est plus fort que la référence : je le redescends, il gagnera en attaques.");
            if (std::abs (g) > 0.2f)
                add (mm::Suggestion::loudness, 1, dI > 0 ? String::fromUTF8 ("plus forte") : String::fromUTF8 ("moins forte"), d, { mm::Change::m ("lim_gain", pv ("lim_gain") + g) }, mm::kModLimit);
        }
    }
    if (out.empty())
        add (mm::Suggestion::tone, 0, String::fromUTF8 ("très proche"),
             String::fromUTF8 ("Pente, zones, largeur") + (haveOut ? String::fromUTF8 (" et sonie") : String()) + String::fromUTF8 (" sont proches de la référence : rien à rapprocher."), {}, mm::kModEq);
    return out;
}

//==============================================================================
//  Mode album
//==============================================================================
File MasterMixProcessor::albumFolder()
{
    return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Nine Hands DSP").getChildFile ("MasterMix Albums");
}

std::vector<MasterMixProcessor::AlbumTrack> MasterMixProcessor::readAlbum() const
{
    std::vector<AlbumTrack> out;
    const auto v = JSON::parse (albumFile());
    if (auto* arr = v["tracks"].getArray())
        for (auto& t : *arr)
        {
            AlbumTrack a;
            a.id = t["id"].toString(); a.name = t["name"].toString();
            a.lufs = t["lufs"]; a.plr = t["plr"]; a.lra = t["lra"]; a.tp = t["tp"]; a.slope = t["slope"];
            if (auto* z = t["zones"].getArray()) for (int i = 0; i < jmin ((int) a.zones.size(), z->size()); ++i) a.zones[(size_t) i] = (float) (double) (*z)[i];
            a.when = Time ((int64) t["when"]);
            if (a.id.isNotEmpty()) out.push_back (a);
        }
    return out;
}

bool MasterMixProcessor::addToAlbum (String& why)
{
    const auto& r = outputReport;
    if (! r.valid) { why = String::fromUTF8 ("Lancez d'abord « Contrôler le master » sur ce titre"); return false; }
    auto tracks = readAlbum();
    AlbumTrack me;
    me.id = trackId;
    me.name = trackName.isNotEmpty() ? trackName : String::fromUTF8 ("Titre ") + String ((int) tracks.size() + 1);
    for (auto& t : tracks) if (t.id == trackId && trackName.isEmpty()) me.name = t.name;     // garde le nom déjà donné
    me.lufs = r.integrated; me.plr = r.plr; me.lra = r.lra; me.tp = r.tp; me.slope = r.slope; me.zones = r.zoneDev; me.when = Time::getCurrentTime();
    bool found = false;
    for (auto& t : tracks) if (t.id == trackId) { t = me; found = true; }
    if (! found) tracks.push_back (me);
    Array<var> arr;
    for (auto& t : tracks)
    {
        auto* o = new DynamicObject();
        o->setProperty ("id", t.id); o->setProperty ("name", t.name);
        o->setProperty ("lufs", t.lufs); o->setProperty ("plr", t.plr); o->setProperty ("lra", t.lra); o->setProperty ("tp", t.tp); o->setProperty ("slope", t.slope);
        Array<var> z; for (auto v : t.zones) z.add ((double) v);
        o->setProperty ("zones", z); o->setProperty ("when", (int64) t.when.toMilliseconds());
        arr.add (var (o));
    }
    auto* root = new DynamicObject();
    root->setProperty ("album", albumName); root->setProperty ("tracks", arr);
    albumFolder().createDirectory();
    if (! albumFile().replaceWithText (JSON::toString (var (root)))) { why = String::fromUTF8 ("Impossible d'écrire le fichier de l'album"); return false; }
    why = me.name;
    return true;
}

std::vector<mm::Suggestion> MasterMixProcessor::albumAdvice (const std::vector<AlbumTrack>& tracks) const
{
    std::vector<mm::Suggestion> out;
    auto add = [&] (mm::Suggestion::Area a, int sev, String t, String d, std::vector<mm::Change> c, int mod)
    { mm::Suggestion x; x.area = a; x.severity = sev; x.title = String::fromUTF8 ("Album : ") + t; x.detail = d; x.changes = std::move (c); x.module = mod; x.origin = 2; out.push_back (x); };
    const AlbumTrack* me = nullptr;
    std::vector<const AlbumTrack*> others;
    for (auto& t : tracks) { if (t.id == trackId) me = &t; else others.push_back (&t); }
    if (me == nullptr) { add (mm::Suggestion::loudness, 1, String::fromUTF8 ("titre absent"), String::fromUTF8 ("Ajoutez d'abord ce titre à l'album (après « Contrôler le master »)."), {}, mm::kModLimit); return out; }
    if (others.empty()) { add (mm::Suggestion::loudness, 0, String::fromUTF8 ("premier titre"), String::fromUTF8 ("Ce titre est seul dans l'album « ") + albumName + String::fromUTF8 (" » : ajoutez les autres titres depuis leur propre MasterMix pour les comparer."), {}, mm::kModLimit); return out; }
    std::vector<double> l; for (auto* t : others) l.push_back (t->lufs);
    std::sort (l.begin(), l.end());
    const double med = l.size() % 2 == 1 ? l[l.size() / 2] : 0.5 * (l[l.size() / 2 - 1] + l[l.size() / 2]);
    double slope = 0; std::array<double, mm::MixReport::kZones> z {};
    for (auto* t : others) { slope += t->slope; for (size_t i = 0; i < z.size(); ++i) z[i] += t->zones[i]; }
    slope /= (double) others.size(); for (auto& v : z) v /= (double) others.size();
    // sonie : les titres d'un album s'enchaînent au même niveau perçu ; un titre calme peut rester un peu en dessous
    const double dI = med - me->lufs;
    if (std::abs (dI) > 1.0)
    {
        const bool calm = me->lra > 6.0 || me->plr > 11.0;
        float g = (float) jlimit (-4.0, 4.0, dI);
        if (g > 0 && me->plr - g < 6.5) g = (float) jmax (0.0, me->plr - 6.5);
        add (mm::Suggestion::loudness, calm ? 0 : 1, dI > 0 ? String::fromUTF8 ("titre moins fort que l'album") : String::fromUTF8 ("titre plus fort que l'album"),
             String::fromUTF8 ("Les autres titres sont à ") + String (med, 1) + String::fromUTF8 (" LUFS (médiane), celui-ci à ") + String (me->lufs, 1) + " LUFS. "
             + (calm ? String::fromUTF8 ("C'est un titre plus calme : 1 à 3 LU en dessous peuvent être voulus, à juger en enchaînant les titres. ") : String())
             + String::fromUTF8 ("Je règle le limiteur pour l'aligner."),
             { mm::Change::m ("lim_gain", pv ("lim_gain") + g) }, mm::kModLimit);
    }
    const double dS = slope - me->slope;
    if (std::abs (dS) > 0.5)
        add (mm::Suggestion::tone, 1, dS > 0 ? String::fromUTF8 ("titre plus sombre que les autres") : String::fromUTF8 ("titre plus brillant que les autres"),
             String::fromUTF8 ("Pente moyenne de l'album : ") + String (slope, 1) + String::fromUTF8 (" dB/octave, ce titre : ") + String (me->slope, 1) + String::fromUTF8 (". J'incline la tonalité pour qu'il s'enchaîne sans saut de couleur."),
             { mm::Change::m ("tone_tilt", (float) jlimit (-6.0, 6.0, pv ("tone_tilt") + jlimit (-3.0, 3.0, dS * 4.0))), mm::Change::m ("eq_on", 1.0f) }, mm::kModEq);
    const float dB = (float) (z[1] - me->zones[1]), dA = (float) (z[6] - me->zones[6]);
    if (std::abs (dB) > 2.0f)
        add (mm::Suggestion::tone, 0, dB > 0 ? String::fromUTF8 ("grave en retrait") : String::fromUTF8 ("grave plus chargé"),
             String::fromUTF8 ("Le grave de ce titre est à ") + mm::db1 (-dB) + String::fromUTF8 (" de la moyenne de l'album. Je fais la moitié du chemin."),
             { mm::Change::more (qmix::bell, 90.0f, jlimit (-2.5f, 2.5f, dB * 0.5f), 0.8f) }, mm::kModEq);
    if (std::abs (dA) > 2.0f)
        add (mm::Suggestion::tone, 0, dA > 0 ? String::fromUTF8 ("moins d'air") : String::fromUTF8 ("plus d'air"),
             String::fromUTF8 ("Au-dessus de 10 kHz, ce titre est à ") + mm::db1 (-dA) + String::fromUTF8 (" de la moyenne de l'album. Je rapproche le plateau « Air »."),
             { mm::Change::m ("tone_air", jlimit (-6.0f, 6.0f, pv ("tone_air") + jlimit (-2.0f, 2.0f, dA * 0.5f))), mm::Change::m ("eq_on", 1.0f) }, mm::kModEq);
    if (out.empty())
        add (mm::Suggestion::tone, 0, String::fromUTF8 ("titre aligné"), String::fromUTF8 ("Sonie, pente, grave et air sont dans la moyenne des ") + String ((int) others.size()) + String::fromUTF8 (" autres titres."), {}, mm::kModLimit);
    return out;
}


//==============================================================================
static File engineerFile()
{
    return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Nine Hands DSP").getChildFile ("MasterMix Rapports").getChildFile (".ingenieur.txt");
}
String MasterMixProcessor::savedEngineer() { return engineerFile().loadFileAsString().trim(); }
void MasterMixProcessor::setSavedEngineer (const String& n)
{
    auto f = engineerFile(); f.getParentDirectory().createDirectory(); f.replaceWithText (n.trim());
}

//==============================================================================
//  Référence : écart moyen des spectres (dB), calés entre 200 Hz et 8 kHz, lissés sur une octave, 40 Hz - 16 kHz
//==============================================================================
double MasterMixProcessor::referenceDistance() const
{
    if (! refAnalysed.load()) return -1.0;
    const auto& cur = outputReport.valid ? outputReport : analyzer.inputReport;
    if (! cur.valid) return -1.0;
    const int NB = mm::MixReport::kBands;
    double mr = 0, mc = 0; int c = 0;
    for (int b = 0; b < NB; ++b) { const double f = mm::MixReport::bandHz (b); if (f >= 200 && f <= 8000) { mr += refReport.ltas[(size_t) b]; mc += cur.ltas[(size_t) b]; ++c; } }
    mr /= jmax (1, c); mc /= jmax (1, c);
    const double fMax = jmin (16000.0, sr * 0.4);
    double e = 0; int n = 0;
    for (int b = 0; b < NB; ++b)
    {
        if (mm::MixReport::bandHz (b) < 40 || mm::MixReport::bandHz (b) > fMax) continue;
        double a = 0; int k = 0;
        for (int q = b - 3; q <= b + 3; ++q)
            if (q >= 0 && q < NB && mm::MixReport::bandHz (q) >= 35 && mm::MixReport::bandHz (q) <= fMax) { a += (refReport.ltas[(size_t) q] - mr) - (cur.ltas[(size_t) q] - mc); ++k; }
        if (k > 0) { e += (a / k) * (a / k); ++n; }
    }
    return n > 0 ? std::sqrt (e / n) : -1.0;
}

//==============================================================================
//  Avant / après
//==============================================================================
bool MasterMixProcessor::toggleCompare()
{
    if (comparing.load()) { endCompare(); return true; }
    if (history.empty()) return false;
    compareState = saveFullTree();
    loadFullTree (history.back().state, true);
    comparing = true;
    return true;
}

void MasterMixProcessor::endCompare()
{
    if (! comparing.exchange (false)) return;
    if (compareState.isValid()) loadFullTree (compareState, true);
    compareState = {};
}

//==============================================================================
//  Livraison et contrôle qualité
//==============================================================================
void MasterMixProcessor::applyDestination (int d)
{
    d = jlimit (0, mm::Delivery::kCount - 1, d);
    pushHistory (String::fromUTF8 ("Avant livraison ") + mm::Delivery::name (d));
    destination = d;
    const auto dv = mm::Delivery::get (d);
    setParam ("lim_on", 1.0f); setParam ("lim_tp", 1.0f);
    setParam ("lim_ceiling", (float) dv.ceiling);
    setParam ("lim_dither", dv.ditherBits == 16 ? 1.0f : 2.0f);
    if (dv.vinyl) { setParam ("st_on", 1.0f); setParam ("st_mono", jmax (pv ("st_mono"), 150.0f)); setParam ("st_slope", 1.0f); }
    presetDirty = true;
}

std::vector<MasterMixProcessor::QcItem> MasterMixProcessor::qualityCheck() const
{
    std::vector<QcItem> q;
    const auto& r = outputReport;
    if (! r.valid) return q;
    const auto dv = delivery();
    auto add = [&q] (String n, String v, int st, String adv) { q.push_back ({ n, v, adv, st }); };
    auto U = [] (const char* t) { return String::fromUTF8 (t); };
    add (U ("Crêtes true peak"), String (r.tp, 2) + " dBTP", r.tp <= dv.ceiling + 0.05 ? 0 : 2, U ("Plafond de la livraison : ") + String (dv.ceiling, 1) + U (" dBTP, limiteur en true peak."));
    {
        const float ct = codecTpLast.load();
        if (ct > -150.0f) add (U ("Crêtes après codec"), String (ct, 2) + " dBTP (" + codecName (codecLast.load()) + ")", ct <= -0.05f ? 0 : 1, U ("L'encodage dépasse 0 dBTP : baisser le plafond de 0,5 dB."));
        else add (U ("Crêtes après codec"), U ("non mesuré"), dv.id == 0 ? 1 : 0, U ("Écouter une fois avec Codec (MP3 ou AAC) pour mesurer les crêtes après encodage."));
    }
    add (U ("Écrêtage"), r.clipped == 0 ? U ("aucun") : String (r.clipped) + U (" passages"), r.clipped == 0 ? 0 : 2, U ("Des échantillons restent collés au maximum : baisser le plafond ou le gain du limiteur."));
    add (U ("Marge crête / sonie"), String (r.plr, 1) + " dB", r.plr >= dv.minPlr ? 0 : r.plr >= dv.minPlr - 1.0 ? 1 : 2, U ("Au moins ") + String (dv.minPlr, 0) + U (" dB pour cette livraison : redescendre le gain du limiteur."));
    add (U ("Travail du limiteur"), String (r.limGrAvg, 1) + U (" dB en moyenne"), r.limGrAvg <= 3.5f ? 0 : r.limGrAvg <= 4.5f ? 1 : 2, U ("Au-delà de 4 dB l'écrasement s'entend : rendre du gain au limiteur."));
    add (U ("Écoute en mono"), U ("perte de ") + String (r.monoLossDb, 1) + " dB", r.monoLossDb <= 4.0f ? 0 : r.monoLossDb <= 6.0f ? 1 : 2, U ("Resserrer l'image ou corriger la phase au mixage."));
    add (U ("Grave centré"), U ("corrélation ") + String (r.lowCorr, 2), r.lowCorr >= (dv.vinyl ? 0.9f : 0.6f) ? 0 : dv.vinyl ? 2 : 1,
         dv.vinyl ? U ("Gravure : le grave doit être mono sous 150 Hz (filtre elliptique 24 dB/oct).") : U ("Basses en mono par filtre elliptique."));
    add (U ("Balance gauche / droite"), mm::db1 (r.balanceDb), std::abs (r.balanceDb) <= 1.0f ? 0 : 1, U ("Un canal domine : à valider à l'oreille, recentrer à la balance d'entrée."));
    add (U ("Composante continue"), r.dc <= 0.005f ? U ("aucune") : U ("présente"), r.dc <= 0.005f ? 0 : 1, U ("Activer le filtre DC du limiteur."));
    {
        const int dith = (int) pv ("lim_dither");
        const bool ok = dv.ditherBits == 16 ? dith == 1 : dith != 1;
        add (U ("Dither"), dith == 0 ? U ("coupé") : dith == 1 ? U ("16 bits") : U ("24 bits"), ok ? 0 : 1,
             dv.ditherBits == 16 ? U ("Un fichier 16 bits (CD) demande le dither 16 bits.") : U ("Fichier 24 bits : dither 24 bits ou coupé, pas 16 bits."));
    }
    add (U ("Limiteur true peak"), pv ("lim_on") > 0.5f && pv ("lim_tp") > 0.5f ? U ("actif") : U ("coupé"), pv ("lim_on") > 0.5f && pv ("lim_tp") > 0.5f ? 0 : 2, U ("Activer le limiteur et True peak."));
    if (dv.vinyl)
    {
        add (U ("Sibilances (gravure)"), mm::db1 (r.sibilance), r.sibilance <= 8.0f ? 0 : 1, U ("Les « s » durs saturent à la gravure : bande dynamique vers 7 kHz."));
        add (U ("Haut du spectre (gravure)"), mm::db1 (r.zoneDev[6]), r.zoneDev[6] <= 3.0f ? 0 : 1, U ("Trop d'énergie au-dessus de 10 kHz échauffe la tête de gravure : retirer un peu d'air."));
    }
    add (U ("Durée contrôlée"), String ((int) std::round (r.seconds)) + " s", r.seconds >= 45.0 ? 0 : 1, U ("Contrôler le master sur le titre entier avant de livrer."));
    {
        const bool mon = pv ("mon_match") > 0.5f || pv ("mon_delta") > 0.5f || pv ("mon_ref") > 0.5f || (int) pv ("mon_listen") > 0 || soloModule.load() >= 0 || soloBand.load() >= 0 || codecMode.load() > 0 || normListen.load();
        add (U ("Écoutes de contrôle"), mon ? U ("en service") : U ("coupées"), mon ? 1 : 0, U ("Ignorées en rendu hors temps réel ; à couper pour un rendu en temps réel."));
    }
    return q;
}

std::vector<mm::Suggestion> MasterMixProcessor::qualityAdvice() const
{
    std::vector<mm::Suggestion> out;
    const auto qc = qualityCheck();
    auto add = [&out] (int sev, String t, String d) { mm::Suggestion x; x.area = mm::Suggestion::health; x.severity = sev; x.title = t; x.detail = d; x.module = mm::kModLimit; x.origin = 3; out.push_back (x); };
    if (qc.empty()) { add (1, String::fromUTF8 ("Contrôle qualité : à faire"), String::fromUTF8 ("Lancez d'abord « Contrôler le master » sur le titre entier.")); return out; }
    int bad = 0;
    for (auto& q : qc) if (q.state > 0) { ++bad; add (q.state, String::fromUTF8 ("Qualité : ") + q.name + " (" + q.value + ")", q.advice); }
    mm::Suggestion x; x.area = mm::Suggestion::health; x.severity = 0; x.module = mm::kModLimit; x.origin = 3;
    x.title = String::fromUTF8 ("Contrôle qualité ") + mm::Delivery::name (destination.load()) + " : " + String ((int) qc.size() - bad) + " points sur " + String ((int) qc.size());
    StringArray ok; for (auto& q : qc) if (q.state == 0) ok.add (q.name.toLowerCase() + " " + q.value);
    x.detail = String::fromUTF8 ("Conformes : ") + ok.joinIntoString (" ; ") + ".";
    out.insert (out.begin(), x);
    return out;
}
