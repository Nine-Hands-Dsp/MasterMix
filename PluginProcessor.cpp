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
    c ("con_model", "Console Model", StringArray { "Tube", "Transistor", "Op-Amp", "Neve VR Legend", "SSL 4000 G", "Digital" }, 3);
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
    addLink ("lim_dither", lim, "dither");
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
    const int solo = soloBand.load (std::memory_order_relaxed) >= 0 ? (int) mEq : soloModule.load (std::memory_order_relaxed);
    if (solo >= 0 && m != solo) return false;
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
    const double osRate = sr * (double) (1 << kAnalogOs);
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
    codecSim.prepare (sr); lastCodec = 0;
    preEq.setSize (2, maxBlock); bandF = -1;
    dry.setSize (2, 1 << 17); dry.clear(); dryPos = 0;
    work.setSize (2, maxBlock);
    corrLR = 0; corrLL = corrRR = 1e-9; msM = 1e-9; msS = 0;
    histCount = 0;
    for (auto& v : lastPow) v = -1.0f;
    setLatencySamples (totalLatency());
    latencyNow = getLatencySamples();
}

int MasterMixProcessor::totalLatency() const
{
    return console.getLatencySamples() + eq.getLatencySamples() + comp.getLatencySamples() + multi.getLatencySamples()
         + lim.getLatencySamples() + compLatency + satLatency;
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

    syncLinksAudio();
    applyPowers();
    if (resetMeters.exchange (false)) { loudOut.reset(); loudIn.reset(); loudCodec.reset(); codecTp = -200.0f; truePeakMax = 0.0f; eIn = eOut = 0.0; }

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getWritePointer (1);
    const int dl = dry.getNumSamples();

    //-------------------------------------------------------------- entrée : chemin sec, mesures d'entrée
    float pkI[2] {};
    for (int i = 0; i < n; ++i)
    {
        const int w = (dryPos + i) & (dl - 1);
        dry.setSample (0, w, L[i]); dry.setSample (1, w, R[i]);
        pkI[0] = jmax (pkI[0], std::abs (L[i])); pkI[1] = jmax (pkI[1], std::abs (R[i]));
        loudIn.process (L[i], R[i]);
    }
    if (! analyzer.outputMode.load (std::memory_order_relaxed)) analyzer.push (L, R, n, 0.0f, 0.0f);
    inPeak[0] = jmax (inPeak[0].load(), pkI[0]); inPeak[1] = jmax (inPeak[1].load(), pkI[1]);
    input.process (L, R, n, pv ("in_gain"), pv ("in_invL") > 0.5f, pv ("in_invR") > 0.5f, pv ("in_bal") * 0.01);

    //-------------------------------------------------------------- modules (ordre réglable)
    for (int slot = 0; slot < kMovable; ++slot)
    {
        switch (order[(size_t) slot].load (std::memory_order_relaxed))
        {
            case mConsole: console.processBlock (buffer, noMidi); break;
            case mEq:
            {
                const int sb = soloBand.load (std::memory_order_relaxed);
                if (sb >= 0) for (int c = 0; c < 2; ++c) preEq.copyFrom (c, 0, buffer, c, 0, n);
                eq.processBlock (buffer, noMidi);
                if (moduleActive (mEq)) tone.process (L, R, n, pv ("tone_tilt"), pv ("tone_air"));
                if (sb >= 0) bandSolo (L, R, n, sb);
                break;
            }
            case mComp:
            {
                comp.processBlock (buffer, noMidi);
                dsp::AudioBlock<float> blk (buffer.getArrayOfWritePointers(), 2, (size_t) n);
                auto up = compOs->processSamplesUp (blk);
                const int un = (int) up.getNumSamples();
                float* uL = up.getChannelPointer (0); float* uR = up.getChannelPointer (1);
                if (moduleActive (mComp))
                {
                    if (pv ("comp_type") > 0.5f)
                    {
                        varimu.process (uL, uR, un, pv ("vmu_thresh"), (int) pv ("vmu_attack"), (int) pv ("vmu_release"), pv ("vmu_limit") > 0.5f,
                                        pv ("vmu_makeup"), 1.0, pv ("vca_sc") > 0.5f);
                        muGr = (float) varimu.gr;
                    }
                    else muGr = 0.0f;
                    if (pv ("vca_on") > 0.5f)
                    {
                        vca.process (uL, uR, un, pv ("vca_thresh"), (int) pv ("vca_ratio"), (int) pv ("vca_attack"), (int) pv ("vca_release"),
                                     pv ("vca_makeup"), pv ("vca_mix") * 0.01, pv ("vca_sc") > 0.5f);
                        vcaGr = (float) vca.gr;
                    }
                    else vcaGr = 0.0f;
                    xfmr.process (uL, uR, un, (int) pv ("xfmr_type"), pv ("xfmr_drive") * 0.01);
                }
                else { vcaGr = 0.0f; muGr = 0.0f; }
                compOs->processSamplesDown (blk);
                break;
            }
            case mMulti: multi.processBlock (buffer, noMidi); break;
            case mStereo:
                if (moduleActive (mStereo)) imager.process (L, R, n, pv ("st_width") * 0.01, pv ("st_mono"), (int) pv ("st_slope"));
                break;
            case mSat:
            {
                dsp::AudioBlock<float> blk (buffer.getArrayOfWritePointers(), 2, (size_t) n);
                auto up = satOs->processSamplesUp (blk);
                if (moduleActive (mSat))
                    tape.process (up.getChannelPointer (0), up.getChannelPointer (1), (int) up.getNumSamples(), (int) pv ("tape_speed"),
                                  pv ("tape_drive"), pv ("tape_mix") * 0.01);
                satOs->processSamplesDown (blk);
                break;
            }
            default: break;
        }
    }
    lim.processBlock (buffer, noMidi);
    if (analyzer.outputMode.load (std::memory_order_relaxed))
        analyzer.push (L, R, n, lim.grNow.load(), comp.grDb.load() + muGr.load() + vcaGr.load());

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
            HistPoint hp { histIn, histOut, comp.grDb.load() + muGr.load(), vcaGr.load(), multi.grDb.load(), lim.grNow.load() };
            int s1, z1, s2, z2;
            histFifo.prepareToWrite (1, s1, z1, s2, z2);
            if (z1 > 0) histData[(size_t) s1] = hp;
            histFifo.finishedWrite (z1 + z2);
            histIn = histOut = -120.0f;
        }
    }

    //-------------------------------------------------------------- écoute : bypass global, gain match, delta, référence, mono / side
    const bool power = pv ("power") > 0.5f;
    const bool match = pv ("mon_match") > 0.5f, delta = pv ("mon_delta") > 0.5f;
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
    const double aM = mm::coefMs (150.0, sr), aP = mm::coefMs (15.0, sr);
    const double powT = power ? 1.0 : 0.0, delT = delta ? 1.0 : 0.0;
    for (int i = 0; i < n; ++i)
    {
        const int rd = (dryPos + i - lat + dl * 4) & (dl - 1);
        const double dL = dry.getSample (0, rd), dR = dry.getSample (1, rd);
        matchSm += (matchT - matchSm) * aM; powerSm += (powT - powerSm) * aP; deltaSm += (delT - deltaSm) * aP;
        double l = L[i] * matchSm, r = R[i] * matchSm;
        l += (l - dL - l) * deltaSm; r += (r - dR - r) * deltaSm;          // delta : différence avec l'original (à niveau égal)
        L[i] = (float) (dL + (l - dL) * powerSm);
        R[i] = (float) (dR + (r - dR) * powerSm);
    }
    dryPos = (dryPos + n) & (dl - 1);

    // écoute codec : simulation de la coupure du haut du spectre, crêtes mesurées après « encodage »
    {
        const int cm = codecMode.load (std::memory_order_relaxed);
        if (cm != lastCodec) { lastCodec = cm; loudCodec.reset(); codecTp = -200.0f; }
        if (cm > 0)
        {
            codecSim.process (L, R, n, cm);
            for (int i = 0; i < n; ++i) loudCodec.process (L[i], R[i]);
            codecTp = (float) mm::gainToDb (loudCodec.tpMax + 1e-12);
        }
    }

    // référence (remplace la sortie à l'écoute, niveau égal au master)
    const bool refOn = pv ("mon_ref") > 0.5f;
    {
        const SpinLock::ScopedTryLockType tl (refLock);
        const bool have = tl.isLocked() && refReady.load() && refBuf.getNumSamples() > 0;
        const double target = refOn && have ? 1.0 : 0.0;
        if (have || refSm > 0.0)
        {
            const double lo = eOut > 1e-12 ? 10.0 * std::log10 (eOut) : -200.0, rl = refLufs.load();   // sonie à long terme du master
            const double g = (lo > -60.0 && rl > -60.0) ? mm::dbToGain (jlimit (-24.0, 24.0, lo - rl)) : 1.0;
            const int rn = have ? refBuf.getNumSamples() : 0;
            const double aR = mm::coefMs (30.0, sr);
            for (int i = 0; i < n; ++i)
            {
                refSm += (target - refSm) * aR;
                if (refSm < 1e-5 && target == 0.0) { refSm = 0.0; break; }
                double rL = 0, rR = 0;
                if (have) { rL = refBuf.getSample (0, refPos) * g; rR = refBuf.getSample (1, refPos) * g; if (++refPos >= rn) refPos = 0; }
                L[i] = (float) (L[i] + (rL - L[i]) * refSm);
                R[i] = (float) (R[i] + (rR - R[i]) * refSm);
            }
        }
    }

    const int listen = (int) pv ("mon_listen");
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
bool MasterMixProcessor::loadReference (const File& f, String& error)
{
    AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (f));
    if (rd == nullptr) { error = "Unsupported file"; return false; }
    const double fsIn = rd->sampleRate;
    const int64 maxIn = (int64) (fsIn * 600.0);
    const int nIn = (int) jmin (rd->lengthInSamples, maxIn);
    if (nIn < 1024) { error = "File too short"; return false; }
    AudioBuffer<float> in (2, nIn);
    rd->read (&in, 0, nIn, 0, true, true);
    if (rd->numChannels == 1) in.copyFrom (1, 0, in, 0, 0, nIn);
    const double fsOut = currentRate.load();
    const int nOut = (int) ((double) nIn * fsOut / fsIn);
    AudioBuffer<float> out (2, nOut);
    for (int c = 0; c < 2; ++c)
    {
        LagrangeInterpolator li;
        li.process (fsIn / fsOut, in.getReadPointer (c), out.getWritePointer (c), nOut);
    }
    // sonie intégrée de la référence
    lmix::Loudness lu; lu.prepare (fsOut);
    for (int i = 0; i < nOut; ++i) lu.process (out.getSample (0, i), out.getSample (1, i));
    uint32_t h[lmix::Loudness::kBins];
    lmix::Loudness::snapshot (lu.hist, h);
    const double I = lmix::Loudness::integrated (h);
    {
        const SpinLock::ScopedLockType l (refLock);
        refBuf = std::move (out); refPos = 0; refName = f.getFileNameWithoutExtension();
        refLufs = (float) I; refReady = true;
    }
    analyseReference();
    return true;
}

void MasterMixProcessor::clearReference()
{
    const SpinLock::ScopedLockType l (refLock);
    refReady = false; refBuf.setSize (2, 0); refName = {}; refAnalysed = false;
    if (auto* p = apvts.getParameter ("mon_ref")) p->setValueNotifyingHost (0.0f);
}

//==============================================================================
//  Analyse du mix
//==============================================================================
void MasterMixProcessor::startAnalysis (bool outputCheck)
{
    suggestions.clear();
    analyzer.start (sr, outputCheck);
}

void MasterMixProcessor::finishAnalysis() { analyzer.finish(); }

bool MasterMixProcessor::pollAnalysis()
{
    if (analyzer.state.load() != mm::MixAnalyzer::done) return false;
    analyzer.state = mm::MixAnalyzer::idle;
    const auto& r = analyzer.report;
    if (r.isOutput) outputReport = r;
    if (r.isOutput) suggestions = mm::adviseMaster (r, [this] (const char* id) { return pv (id); }, targetLufs, &analyzer.inputReport);
    else suggestions = mm::adviseMix (r, &targetLufs);
    ++analysisGeneration;
    return true;
}

void MasterMixProcessor::applySuggestion (int index, bool record)
{
    if (! isPositiveAndBelow (index, (int) suggestions.size())) return;
    auto& sg = suggestions[(size_t) index];
    if (sg.applied) return;
    if (record) pushHistory (String::fromUTF8 ("Avant « ") + sg.title + String::fromUTF8 (" »"));
    appliedLog.add (Time::getCurrentTime().toString (false, true, false, true) + "  " + sg.title);
    for (auto& c : sg.changes)
    {
        switch (c.kind)
        {
            case mm::Change::master: setParam (c.id, c.value); break;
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
                float gain = c.gain;
                if (k >= 0 && c.relative) gain = jlimit (-12.0f, 12.0f, (float) eq.bandValues (k).gain + c.gain);   // retouche
                if (k >= 0 && c.relative)
                {
                    eq.setBandParam (k, "gain", gain);
                    setParam ("eq_on", 1.0f);
                    break;
                }
                if (k < 0) k = eq.createBand (c.freq, gain, c.type);
                if (k < 0) break;
                eq.setBandParam (k, "freq", c.freq);
                eq.setBandParam (k, "gain", gain);
                eq.setBandParam (k, "q", c.q);
                eq.setBandParam (k, "place", (float) c.place);
                eq.setBandParam (k, "slope", (float) c.slope);
                eq.setBandParam (k, "dyn", c.dyn ? 1.0f : 0.0f);
                if (c.dyn) { eq.setBandParam (k, "thresh", c.thresh); eq.setBandParam (k, "range", c.range); }
                setParam ("eq_on", 1.0f);
                break;
            }
        }
    }
    if (std::isfinite (sg.planGain))
        setParam ("lim_gain", (float) jlimit (-12.0, 30.0, sg.planGain - predictChainDb()));
    if (sg.module >= 0) selectedModule = sg.module;
    sg.applied = true;
    presetDirty = true;
}

// Sonie (pondération K, BS.1770) que la chaîne réglée à cet instant ajoute ou retire avant le limiteur,
// calculée sur le spectre moyen du mix analysé (Mid et Side séparés pour les bandes M / S de l'EQ).
double MasterMixProcessor::predictChainDb() const
{
    const auto& r = analyzer.inputReport;
    double db = pv ("in_gain");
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
    double pin = 0, pout = 0;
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
        const double t = eqOn ? lo.mag2 (f, sr) * hi.mag2 (f, sr) * air.mag2 (f, sr) : 1.0;
        pin += P * kw; pout += (Pm * gm + Ps * gs) * t * kw;
    }
    if (pin > 0 && pout > 0) db += 10.0 * std::log10 (pout / pin);
    // Vari-Mu : son gain de compensation est réglé à 80 % de la réduction visée, le reste est perdu
    if (pv ("comp_on") > 0.5f && pv ("comp_type") > 0.5f) db -= 0.25 * pv ("vmu_makeup");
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
            if (sg.title.startsWith (String::fromUTF8 ("Résonance")) || std::isfinite (sg.planGain) != (pass == 1)) continue;
            applySuggestion (i, false);
        }
    selectedModule = keep;
}

//==============================================================================
//  Presets
//==============================================================================
const std::vector<MasterMixProcessor::FactoryPreset>& MasterMixProcessor::factoryPresets()
{
    static const std::vector<FactoryPreset> p = {
        { "Neutre", {}, {}, qmix::linearPhase },
    };
    return p;
}

int MasterMixProcessor::getNumPrograms() { return (int) factoryPresets().size(); }
void MasterMixProcessor::setCurrentProgram (int index) { if (isPositiveAndBelow (index, getNumPrograms())) loadFactoryPreset (index); }
const String MasterMixProcessor::getProgramName (int index)
{
    return isPositiveAndBelow (index, getNumPrograms()) ? String (CharPointer_UTF8 (factoryPresets()[(size_t) index].name)) : String();
}

void MasterMixProcessor::loadFactoryPreset (int index)
{
    const auto& fp = factoryPresets()[(size_t) jlimit (0, getNumPrograms() - 1, index)];
    // moteurs : retour aux réglages d'usine
    for (AudioProcessor* p : std::initializer_list<AudioProcessor*> { &console, &eq, &comp, &multi, &lim })
        for (auto* q : p->getParameters())
            if (auto* rp = dynamic_cast<RangedAudioParameter*> (q))
                rp->setValueNotifyingHost (rp->getDefaultValue());
    setSubParam (multi, "multi", 1.0f);
    setSubParam (multi, "phase", 1.0f);
    setSubParam (console, "autogain", 1.0f);
    // MasterMix
    for (auto* q : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (q))
        {
            const auto id = rp->paramID;
            if (id == "power" || id.startsWith ("mon_")) continue;
            rp->setValueNotifyingHost (rp->getDefaultValue());
        }
    for (auto& v : fp.values) setParam (v.first, v.second);
    forceMasterToSubs();
    // EQ
    eq.phaseMode = fp.eqMode;
    for (int b = 0; b < qmix::kNumBands; ++b) if (eq.bandValues (b).used) eq.deleteBand (b);
    for (auto& b : fp.bands)
    {
        const int k = eq.createBand (b.freq, b.gain, b.type);
        if (k < 0) continue;
        eq.setBandParam (k, "q", b.q);
        eq.setBandParam (k, "place", (float) b.place);
        eq.setBandParam (k, "slope", (float) b.slope);
    }
    if (fp.multi) setParam ("mb_on", 1.0f);
    currentPreset = index;
    presetName = String (CharPointer_UTF8 (fp.name));
    presetDirty = false;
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

void MasterMixProcessor::loadFullTree (const ValueTree& t, bool)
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
    auto st = t.getChildWithName (apvts.state.getType());
    if (st.isValid())
    {
        const bool pw = pv ("power") > 0.5f;
        apvts.replaceState (st);
        setParam ("power", pw ? 1.0f : 0.0f);
    }
    setOrderFromString (t.getProperty ("order").toString());
    currentPreset = (int) t.getProperty ("preset", 0);
    presetName = t.getProperty ("presetName", "Neutre").toString();
    presetDirty = (bool) t.getProperty ("presetDirty", false);
    forceMasterToSubs();
}

void MasterMixProcessor::switchAB (int slot)
{
    slot = jlimit (0, 1, slot);
    const int cur = abSlot.load();
    if (slot == cur) return;
    pushHistory (String::fromUTF8 ("Avant passage en ") + (slot == 0 ? "A" : "B"));
    abState[cur] = saveFullTree();
    if (abState[slot].isValid()) loadFullTree (abState[slot], false);
    abSlot = slot;
}

void MasterMixProcessor::getStateInformation (MemoryBlock& dest)
{
    ValueTree t ("MASTERMIX");
    t.appendChild (saveFullTree(), nullptr);
    const int other = 1 - abSlot.load();
    if (abState[other].isValid()) { ValueTree ab ("AB"); ab.appendChild (abState[other].createCopy(), nullptr); t.appendChild (ab, nullptr); }
    t.setProperty ("abSlot", abSlot.load(), nullptr);
    t.setProperty ("uiSize", uiSizeIdx.load(), nullptr);
    t.setProperty ("glow", glowIdx.load(), nullptr);
    t.setProperty ("target", targetIdx.load(), nullptr);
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
    if (auto xml = t.createXml()) copyXmlToBinary (*xml, dest);
}

void MasterMixProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    auto t = ValueTree::fromXml (*xml);
    if (! t.hasType ("MASTERMIX")) return;
    loadFullTree (t.getChildWithName ("MASTERMIXSTATE"), true);
    abSlot = jlimit (0, 1, (int) t.getProperty ("abSlot", 0));
    abState[0] = {}; abState[1] = {};
    auto ab = t.getChildWithName ("AB");
    if (ab.isValid())
    {
        auto o = ab.getChildWithName ("MASTERMIXSTATE");
        if (o.isValid()) abState[1 - abSlot.load()] = o.createCopy();
    }
    uiSizeIdx = (int) t.getProperty ("uiSize", -1);
    glowIdx = jlimit (0, 3, (int) t.getProperty ("glow", 2));
    targetIdx = (int) t.getProperty ("target", 0);
    selectedModule = jlimit (0, (int) numModules - 1, (int) t.getProperty ("selected", (int) mEq));
    albumName = t.getProperty ("album", albumName).toString();
    if (t.getProperty ("trackId").toString().isNotEmpty()) trackId = t.getProperty ("trackId").toString();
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
    Snapshot sn;
    sn.label = label; sn.when = Time::getCurrentTime(); sn.state = saveFullTree();
    for (auto& x : suggestions) sn.applied.push_back (x.applied);
    history.push_back (std::move (sn));
    if (history.size() > 40) history.erase (history.begin());
}

bool MasterMixProcessor::undo()
{
    if (history.empty()) return false;
    auto sn = std::move (history.back());
    history.pop_back();
    loadFullTree (sn.state, false);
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
    loadFullTree (sn.state, false);
    if (sn.applied.size() == suggestions.size())
        for (size_t i = 0; i < suggestions.size(); ++i) suggestions[i].applied = sn.applied[i];
    presetDirty = true;
}

//==============================================================================
//  Référence : analyse hors temps réel, comparaison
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

void MasterMixProcessor::analyseReference()
{
    if (refJob != nullptr) refJob->stopThread (4000);
    refAnalysed = false; refProgress = 0.0f;
    AudioBuffer<float> copy;
    double fs = 48000;
    {
        const SpinLock::ScopedLockType l (refLock);
        copy.makeCopyOf (refBuf);
        fs = currentRate.load();
    }
    if (copy.getNumSamples() < (int) (fs * 10.0)) { refProgress = -1.0f; return; }   // trop court pour une analyse fiable (10 s minimum)
    refJob = std::make_unique<JobThread> ([this, buf = std::move (copy), fs] (JobThread& self) mutable
    {
        refAnalyzer.start (fs, false);
        const int N = buf.getNumSamples(), blk = 4096;
        for (int i = 0; i < N && ! self.threadShouldExit(); i += blk)
        {
            refAnalyzer.pushWaiting (buf.getReadPointer (0, i), buf.getReadPointer (1, i), jmin (blk, N - i), [&self] { return self.threadShouldExit(); });
            refProgress = (float) i / (float) N;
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
    // tonalité générale : pente du spectre (le plateau Baxandall de 4 dB incline d'environ 1 dB par octave)
    const double dSlope = rf.slope - cur.slope;
    if (std::abs (dSlope) > 0.5)
        add (mm::Suggestion::tone, 1, dSlope > 0 ? String::fromUTF8 ("plus brillante") : String::fromUTF8 ("plus sombre"),
             String::fromUTF8 ("La référence penche à ") + String (rf.slope, 1) + String::fromUTF8 (" dB/octave, ") + what + String::fromUTF8 (" à ") + String (cur.slope, 1)
             + String::fromUTF8 (". J'incline la tonalité d'autant, sans toucher à vos corrections précises."),
             { mm::Change::m ("tone_tilt", (float) jlimit (-6.0, 6.0, pv ("tone_tilt") + jlimit (-3.0, 3.0, dSlope * 4.0))), mm::Change::m ("eq_on", 1.0f) }, mm::kModEq);
    auto zone = [&] (int z, const char* nom, std::function<std::vector<mm::Change> (float)> fix)
    {
        const float d = rf.zoneDev[(size_t) z] - cur.zoneDev[(size_t) z];
        if (std::abs (d) < 2.0f) return;
        add (mm::Suggestion::tone, std::abs (d) > 4.0f ? 1 : 0, String::fromUTF8 (nom) + (d > 0 ? String::fromUTF8 (" plus présent") : String::fromUTF8 (" plus discret")),
             String::fromUTF8 ("Par rapport à sa propre tendance, la référence a ") + mm::db1 (d) + String::fromUTF8 (" de plus dans cette zone que ") + what
             + String::fromUTF8 (". Je fais la moitié du chemin : le reste se juge à l'oreille, en écoute à volume égal."),
             fix (d * 0.5f), mm::kModEq);
    };
    zone (1, "grave", [] (float g) { return std::vector<mm::Change> { mm::Change::more (qmix::bell, 90.0f, jlimit (-3.0f, 3.0f, g), 0.8f) }; });
    zone (2, "bas médium", [] (float g) { return std::vector<mm::Change> { mm::Change::more (qmix::bell, 300.0f, jlimit (-3.0f, 3.0f, g), 1.0f, qmix::mid) }; });
    zone (4, "présence", [] (float g) { return std::vector<mm::Change> { mm::Change::more (qmix::bell, 3000.0f, jlimit (-2.5f, 2.5f, g), 0.9f) }; });
    zone (6, "air", [this] (float g) { return std::vector<mm::Change> { mm::Change::m ("tone_air", jlimit (-6.0f, 6.0f, pv ("tone_air") + jlimit (-3.0f, 3.0f, g))), mm::Change::m ("eq_on", 1.0f) }; });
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
    const double med = l[l.size() / 2];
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
//  Rapport de séance (HTML, s'ouvre dans le navigateur)
//==============================================================================
File MasterMixProcessor::exportReport (String& error)
{
    auto esc = [] (const String& t) { return t.replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;"); };
    auto f1 = [] (double v, const char* u) { return v > -150.0 ? String (v, 1) + " " + u : String::fromUTF8 ("—"); };
    const auto& in = analyzer.inputReport;
    const auto& out = outputReport;
    String h;
    h << "<!DOCTYPE html><html lang=\"fr\"><head><meta charset=\"utf-8\"><title>MasterMix - rapport de séance</title><style>"
      << "body{font-family:-apple-system,Segoe UI,Helvetica,Arial,sans-serif;background:#0d1015;color:#e9eef4;max-width:980px;margin:32px auto;padding:0 20px;line-height:1.45}"
      << "h1{font-size:26px;margin:0}h2{font-size:15px;letter-spacing:.12em;text-transform:uppercase;color:#a78bfa;margin-top:34px;border-bottom:1px solid #232a33;padding-bottom:6px}"
      << ".sub{color:#8d96a4;margin:4px 0 0}table{border-collapse:collapse;width:100%;font-size:14px}td,th{padding:6px 8px;border-bottom:1px solid #1d232c;text-align:left}"
      << "th{color:#8d96a4;font-weight:600;font-size:12px;text-transform:uppercase;letter-spacing:.06em}td.n{font-variant-numeric:tabular-nums;text-align:right}"
      << ".ok{color:#2ed573}.no{color:#5d6675}.small{color:#8d96a4;font-size:12px}</style></head><body>";
    h << "<h1>MasterMix &middot; rapport de séance</h1><p class=\"sub\">" << esc (trackName.isNotEmpty() ? trackName : presetName) << " &middot; "
      << Time::getCurrentTime().formatted ("%d/%m/%Y, %Hh%M") << " &middot; NINE HANDS | DSP MasterMix " << JucePlugin_VersionString << "</p>";
    // mesures
    h << "<h2>Mesures</h2><table><tr><th></th><th>Mix (entrée)</th><th>Master (sortie)</th>" << (refAnalysed.load() ? "<th>Référence</th>" : "") << "</tr>";
    auto row = [&] (const char* n, std::function<String (const mm::MixReport&)> fn)
    {
        h << "<tr><td>" << String::fromUTF8 (n) << "</td><td class=\"n\">" << (in.valid ? fn (in) : String::fromUTF8 ("—")) << "</td><td class=\"n\">" << (out.valid ? fn (out) : String::fromUTF8 ("—")) << "</td>";
        if (refAnalysed.load()) h << "<td class=\"n\">" << fn (refReport) << "</td>";
        h << "</tr>";
    };
    row ("Sonie intégrée", [&] (const mm::MixReport& r) { return f1 (r.integrated, "LUFS"); });
    row ("True peak", [&] (const mm::MixReport& r) { return f1 (r.tp, "dBTP"); });
    row ("PLR (crête / sonie)", [&] (const mm::MixReport& r) { return f1 (r.plr, "dB"); });
    row ("LRA (plage de sonie)", [&] (const mm::MixReport& r) { return f1 (r.lra, "LU"); });
    row ("Pente du spectre", [&] (const mm::MixReport& r) { return String (r.slope, 1) + " dB/oct"; });
    row ("Transitoires", [&] (const mm::MixReport& r) { return mm::db1 (r.transient); });
    row ("Corrélation / grave", [&] (const mm::MixReport& r) { return String (r.corr, 2) + " / " + String (r.lowCorr, 2); });
    row ("Side / total", [&] (const mm::MixReport& r) { return mm::db1 (r.sideDb); });
    static const char* zn[mm::MixReport::kZones] = { "Sub (20-45 Hz)", "Grave (45-120 Hz)", "Bas médium (120-500 Hz)", "Médium (500 Hz-2 kHz)", "Présence (2-5 kHz)", "Sibilances (5-10 kHz)", "Air (10-20 kHz)" };
    for (int z = 0; z < mm::MixReport::kZones; ++z) row (zn[z], [z] (const mm::MixReport& r) { return mm::db1 (r.zoneDev[(size_t) z]); });
    h << "</table><p class=\"small\">Zones : écart à la tendance du spectre du morceau lui-même (aucune courbe de référence imposée).</p>";
    if (out.valid) h << "<p>Limiteur : " << String (out.limGrAvg, 1) << " dB de réduction moyenne, " << String (out.limGrMax, 1) << " dB au maximum.</p>";
    if (codecMode.load() > 0 && codecTp.load() > -150) h << "<p>True peak après codec (" << codecName (codecMode.load()) << ", simulation) : " << String (codecTp.load(), 1) << " dBTP.</p>";
    // suggestions
    h << "<h2>Suggestions de l'assistant</h2><table><tr><th>Suggestion</th><th>Détail</th><th></th></tr>";
    for (auto& x : suggestions)
        h << "<tr><td>" << esc (x.title) << "</td><td class=\"small\">" << esc (x.detail) << "</td><td class=\"" << (x.applied ? "ok\">appliquée" : "no\">non appliquée") << "</td></tr>";
    h << "</table>";
    if (! appliedLog.isEmpty())
    {
        h << "<h2>Journal</h2><table>";
        for (auto& l : appliedLog) h << "<tr><td class=\"small\">" << esc (l) << "</td></tr>";
        h << "</table>";
    }
    // réglages
    h << "<h2>Réglages retenus</h2><p>Chaîne : Entrée &rarr; ";
    static const char* mn[numModules] = { "Entrée", "Console", "EQ", "Compression", "Multibande", "Stéréo", "Bande", "Limiteur", "Sortie" };
    for (auto& o : order) { const int m = o.load(); h << String::fromUTF8 (mn[m]) << (moduleOn (m) ? "" : " (coupé)") << " &rarr; "; }
    h << "Limiteur" << (moduleOn (mLimit) ? "" : " (coupé)") << " &rarr; Sortie</p><table><tr><th>Paramètre</th><th>Valeur</th></tr>";
    for (auto* q : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (q))
        {
            if (rp->paramID.startsWith ("mon_")) continue;
            h << "<tr><td>" << esc (rp->getName (64)) << "</td><td class=\"n\">" << esc (rp->getCurrentValueAsText()) << " " << esc (rp->getLabel()) << "</td></tr>";
        }
    h << "</table><h2>Bandes de l'EQ</h2><table><tr><th>Type</th><th>Fréquence</th><th>Gain</th><th>Q</th><th>Placement</th><th>Dynamique</th></tr>";
    static const char* tn[] = { "Cloche", "Plateau grave", "Plateau aigu", "Coupe-bas", "Coupe-haut", "Encoche", "Passe-bande", "Tilt" };
    static const char* pn[] = { "Stéréo", "Gauche", "Droite", "Mid", "Side" };
    for (int b = 0; b < qmix::kNumBands; ++b)
    {
        const auto v = eq.bandValues (b);
        if (! v.used) continue;
        h << "<tr><td>" << String::fromUTF8 (tn[jlimit (0, 7, v.type)]) << (v.on ? "" : " (coupée)") << "</td><td class=\"n\">" << mm::hz (v.freq) << "</td><td class=\"n\">"
          << (qmix::hasGain (v.type) ? mm::db1 (v.gain) : String::fromUTF8 ("—")) << "</td><td class=\"n\">" << String (v.q, 2) << "</td><td>" << pn[jlimit (0, 4, v.place)]
          << "</td><td>" << (v.dyn ? String::fromUTF8 ("seuil ") + String (v.thresh, 1) + " dB, " + mm::db1 (v.range) : String::fromUTF8 ("—")) << "</td></tr>";
    }
    h << "</table></body></html>";
    const auto dir = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Nine Hands DSP").getChildFile ("MasterMix Rapports");
    dir.createDirectory();
    const auto f = dir.getChildFile (File::createLegalFileName ((trackName.isNotEmpty() ? trackName : String ("MasterMix")) + " " + Time::getCurrentTime().formatted ("%Y-%m-%d %Hh%M")) + ".html");
    if (! f.replaceWithText (h, false, false, "\n")) { error = String::fromUTF8 ("Impossible d'écrire le rapport"); return {}; }
    return f;
}
