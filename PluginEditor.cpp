#include "PluginEditor.h"
#include "NineHandsStatusText.h"
#include "UiCommon.h"
#include "BinaryData.h"

// ---- niveaux des vu-metres (NINE HANDS | DSP) ---------------------------------------------------------------
// Lit le niveau crete accumule par le thread audio depuis la derniere image. REAPER envoie l'audio par paquets :
// une image sans paquet recu lisait 0 et faisait retomber le vu-metre, qui remontait a l'image suivante
// (scintillement). -1 = aucun bloc audio depuis la derniere lecture : on redonne la derniere valeur recue
// pendant ~5 images (~165 ms), puis 0 (transport arrete, piste muette).
#include <unordered_map>
#include <atomic>
static float nhTakeLevel (std::atomic<float>& a)
{
    struct Hold { float last = 0.0f; int idle = 0; };
    static auto* holds = new std::unordered_map<const void*, Hold>();      // thread de messages uniquement, jamais detruit
    auto& h = (*holds)[(const void*) &a];
    const float v = a.exchange (-1.0f);
    if (v >= 0.0f) { h.last = v; h.idle = 0; return v; }
    if (++h.idle < 5) return h.last;
    h.last = 0.0f;
    return 0.0f;
}
// --------------------------------------------------------------------------------------------------------------


using namespace juce;
using namespace MmUi;
using MmMenu::fnt;

Colour col::forModule (int m)
{
    switch (m)
    {
        case MasterMixProcessor::mConsole: return console;
        case MasterMixProcessor::mEq:      return eq;
        case MasterMixProcessor::mComp:    return comp;
        case MasterMixProcessor::mMulti:   return multi;
        case MasterMixProcessor::mStereo:  return stereo;
        case MasterMixProcessor::mSat:     return sat;
        case MasterMixProcessor::mLimit:   return limit;
        default:                           return accent;
    }
}

//==============================================================================
//  Potard (même construction que QMix / LMix : couronne, chapeau, marqueur et ombre solidaires)
//==============================================================================
Knob::Knob (MasterMixEditor& e, String l, Colour c) : label (std::move (l)), colour (c), ed (e)
{
    ed.pills.add (this, [this] { return pill(); }, [this] { return ed.font (1, pillFont()); });
}

Knob::~Knob() { ed.pills.remove (this); }

void Knob::attach (RangedAudioParameter* p, bool bip)
{
    param = p; bipolar = bip;
    if (p == nullptr) return;
    att = std::make_unique<ParameterAttachment> (*p, [this] (float v) { norm = param->convertTo0to1 (v); repaint(); });
    att->sendInitialUpdate();
    shownAngle = prevAngle = angleOf (norm);
}

float Knob::angleOf (float v) const { return MathConstants<float>::pi * (-0.75f + 1.5f * v); }

Point<float> Knob::centre() const
{
    const float s = ed.sc();
    const float d = jmin ((float) getWidth(), (float) getHeight() - 13.0f * s);
    return { getWidth() * 0.5f, d * 0.5f + (1.0f - ringScale) * d * 0.25f };
}

float Knob::ringRadius() const
{
    const float s = ed.sc();
    const float d = jmin ((float) getWidth(), (float) getHeight() - 13.0f * s);
    return (d * 0.5f - jmax (2.0f * s, d * 0.04f) - 1.0f * s) * ringScale;
}

String Knob::valueText() const
{
    if (param == nullptr) return {};
    return format ? format (param->convertFrom0to1 (norm)) : param->getCurrentValueAsText();
}

void Knob::touchPill() { lastActive = Time::getMillisecondCounterHiRes() * 0.001; }

float Knob::pillAlpha() const
{
    // visible pendant le réglage, puis s'efface en fondu ; revient au clic ou dès que la valeur bouge
   #ifdef NHRACK_SHOW_PILLS
    return 1.0f;                 // outil de captures : pastilles toujours visibles
   #endif
    const double idle = Time::getMillisecondCounterHiRes() * 0.001 - lastActive;
    return (float) jlimit (0.0, 1.0, 1.0 - (idle - 2.5) / 0.35);
}

void Knob::tick()
{
    if (std::abs (norm - lastNorm) > 1.0e-6f) { if (lastNorm >= 0.0f) touchPill(); lastNorm = norm; }
    shownAngle = angleOf (norm);
    if (std::abs (shownAngle - prevAngle) > 1.0e-5f) { prevAngle = shownAngle; repaint(); }       // toujours net : aucun flou de mouvement
    // face précalculée à la résolution physique de l'écran (jamais dans paint)
    const int px = jmax (8, (int) std::ceil (2.0f * nhrack::faceRadius (ringRadius()) * Component::getApproximateScaleFactorForComponent (this)));
    if (px != facePx) { facePx = px; face = nhrack::makeAnodisedFace (px); repaint(); }
}

void Knob::paint (Graphics& g)
{
    const float s = ed.sc();
    const bool en = enabledFn ? enabledFn() : true;
    nhrack::Look k;
    k.c = centre(); k.ring = ringRadius(); k.angle = shownAngle;
    k.a0 = angleOf (0.0f); k.a1 = angleOf (1.0f); k.from = bipolar ? 0.0f : k.a0;
    k.s = s; k.glow = ed.glow(); k.alpha = en ? 1.0f : 0.35f;
    k.colour = colour; k.face = &face;
    nhrack::paintKnob (g, k);
    // nom sous le potard (la valeur est dans la pastille au bout de l'anneau)
    g.setFont (ed.font (2, 7.4f * s).withExtraKerningFactor (0.14f));
    g.setColour (col::dim.withMultipliedAlpha (k.alpha));
    g.drawText (label.toUpperCase(), Rectangle<float> (-20.0f * s, jmin ((float) getHeight() - 12.0f * s, k.c.y + k.ring + 7.0f * s), (float) getWidth() + 40.0f * s, 11.0f * s), Justification::centred, false);
}

float Knob::pillFont() const
{
    const float s = ed.sc();
    return jlimit (valueFont, valueFont * 1.35f, ringRadius() / s * 0.19f) * s;
}

nhrack::PillOverlay::Pill Knob::pill() const
{
    nhrack::PillOverlay::Pill p;
    if (param == nullptr) return p;
    const float s = ed.sc();
    p.text = valueText();
    p.r = nhrack::pillRect (centre(), ringRadius(), angleOf (norm), p.text, ed.font (1, pillFont()), s);
    { const float rr = ringRadius() * 0.92f; p.ringBox = Rectangle<float> (rr * 2, rr * 2).withCentre (centre()); }
    {
        const float ly = jmin ((float) getHeight() - 12.0f * s, centre().y + ringRadius() + 7.0f * s);
        const float lw = GlyphArrangement::getStringWidth (ed.font (2, 7.4f * s).withExtraKerningFactor (0.14f), label.toUpperCase()) + 4.0f * s;
        if (label.isNotEmpty()) p.labelBox = Rectangle<float> (lw, 9.0f * s).withCentre ({ getWidth() * 0.5f, ly + 5.5f * s });
    }
    p.c = centre(); p.ring = ringRadius(); p.angle = angleOf (norm); p.gap = 3.5f * s;
    p.colour = colour;
    p.alpha = pillAlpha() * (((enabledFn ? enabledFn() : true)) ? 1.0f : 0.35f);
    p.visible = p.alpha > 0.001f;
    return p;
}

void Knob::mouseDown (const MouseEvent& e)
{
    touchPill();
    if (param == nullptr) return;
    if (e.mods.isPopupMenu()) { ed.showParamMidiMenu (param, param->getName (64), this); return; }
    if (e.mods.isCommandDown()) { att->setValueAsCompleteGesture (param->convertFrom0to1 (param->getDefaultValue())); return; }
    dragging = true; dragStart = norm;
    att->beginGesture();
    e.source.enableUnboundedMouseMovement (true);
}

void Knob::mouseDrag (const MouseEvent& e)
{
    if (! dragging || param == nullptr) return;
    const float k = e.mods.isShiftDown() ? 0.0008f : 0.0045f;
    const float v = jlimit (0.0f, 1.0f, dragStart - (float) e.getDistanceFromDragStartY() * k / jmax (0.6f, ed.sc()));
    att->setValueAsPartOfGesture (param->convertFrom0to1 (v));
}

void Knob::mouseUp (const MouseEvent& e)
{
    touchPill();
    if (! dragging) return;
    dragging = false;
    att->endGesture();
    e.source.enableUnboundedMouseMovement (false);
}

void Knob::mouseDoubleClick (const MouseEvent&)
{
    touchPill();
    if (param != nullptr) att->setValueAsCompleteGesture (param->convertFrom0to1 (param->getDefaultValue()));
}

void Knob::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    touchPill();
    if (param == nullptr) return;
    const int steps = param->getNumSteps();
    float step = (e.mods.isShiftDown() ? 0.005f : 0.03f) * (w.deltaY >= 0 ? 1.0f : -1.0f) * jmin (1.0f, std::abs (w.deltaY) * 4.0f);
    if (steps > 1 && steps < 40) step = (w.deltaY >= 0 ? 1.0f : -1.0f) / (float) (steps - 1);
    att->setValueAsCompleteGesture (param->convertFrom0to1 (jlimit (0.0f, 1.0f, norm + step)));
}

//==============================================================================
//  Pastille
//==============================================================================
void Chip::paint (Graphics& g)
{
    const float s = ed.sc();
    const bool on = isOn ? isOn() : false;
    lastOn = on;
    paintChip (g, getLocalBounds().toFloat().reduced (0.5f), textFn ? textFn() : text, on, s, ed.font (1, fontSize * s), ed.glow(), colour);
}

void Chip::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { if (onRight) onRight(); return; }
    if (onClick) onClick();
    repaint();
}

//==============================================================================
//  Chaîne des modules
//==============================================================================
int ChainStrip::moduleAt (int tile) const
{
    if (tile == 0) return -1;
    if (tile == 1) return MasterMixProcessor::mIn;
    if (tile >= 2 && tile < 2 + MasterMixProcessor::kMovable) return ed.proc.order[(size_t) (tile - 2)].load();
    if (tile == 8) return MasterMixProcessor::mLimit;
    return MasterMixProcessor::mOut;
}

Rectangle<float> ChainStrip::tileRect (int tile) const
{
    const float s = ed.sc();
    const float gap = 9.0f * s, W = (float) getWidth(), H = (float) getHeight();
    const float wA = 92.0f * s, wIO = 70.0f * s;
    const float wM = (W - wA - 2 * wIO - gap * (kTiles - 1)) / 7.0f;
    float x = 0;
    for (int t = 0; t < tile; ++t) x += (t == 0 ? wA : (t == 1 || t == 9) ? wIO : wM) + gap;
    const float w = tile == 0 ? wA : (tile == 1 || tile == 9) ? wIO : wM;
    return { x, 0, w, H };
}

String ChainStrip::subtitle (int m) const
{
    auto& p = ed.proc;
    auto txt = [&] (const char* id) { return p.apvts.getParameter (id)->getCurrentValueAsText(); };
    switch (m)
    {
        case MasterMixProcessor::mIn:      return dbStr (p.pv ("in_gain"));
        case MasterMixProcessor::mConsole: return txt ("con_model");
        case MasterMixProcessor::mEq:
        {
            int n = 0; for (int b = 0; b < qmix::kNumBands; ++b) if (p.eq.bandValues (b).used) ++n;
            static const char* md[4] = { "Minimum", "Analog.", "Phase lin.", "Phase nat." };
            return String (n) + (n > 1 ? " bandes" : " bande") + String::fromUTF8 (" · ") + md[jlimit (0, 3, p.eq.phaseMode.load())];
        }
        case MasterMixProcessor::mComp:
        {
            String s = p.pv ("comp_type") > 0.5f ? "Vari-Mu" : "Opto";
            if (p.pv ("vca_on") > 0.5f) s << String::fromUTF8 (" → VCA");
            if (p.pv ("xfmr_type") > 0.5f) s << String::fromUTF8 (" · ") << txt ("xfmr_type");
            return s;
        }
        case MasterMixProcessor::mMulti:   return String::fromUTF8 ("4 bandes · opto");
        case MasterMixProcessor::mStereo:  return String ((int) std::round (p.pv ("st_width"))) + String::fromUTF8 (" % · ") + txt ("st_mono");
        case MasterMixProcessor::mSat:     return String::fromUTF8 ("1/2\" · ") + txt ("tape_speed");
        case MasterMixProcessor::mLimit:   return txt ("lim_style") + String::fromUTF8 (" · ") + String (p.pv ("lim_ceiling"), 1) + (p.pv ("lim_tp") > 0.5f ? " dBTP" : " dB");
        case MasterMixProcessor::mOut:     return txt ("lim_dither");
        default: return {};
    }
}

float ChainStrip::meterOf (int m) const
{
    auto& p = ed.proc;
    switch (m)
    {
        case MasterMixProcessor::mComp:  return jlimit (0.0f, 1.0f, (p.comp.grDb.load() + p.muGr.load() + p.vcaGr.load()) / 8.0f);
        case MasterMixProcessor::mMulti: return jlimit (0.0f, 1.0f, p.multi.grDb.load() / 8.0f);
        case MasterMixProcessor::mLimit: return jlimit (0.0f, 1.0f, p.lim.grNow.load() / 8.0f);
        case MasterMixProcessor::mIn:    return jlimit (0.0f, 1.0f, (float) ((mm::gainToDb (jmax (ed.lvIn[0], ed.lvIn[1])) + 60.0) / 60.0));
        case MasterMixProcessor::mOut:   return jlimit (0.0f, 1.0f, (float) ((mm::gainToDb (jmax (ed.lvOut[0], ed.lvOut[1])) + 60.0) / 60.0));
        default: return 0;
    }
}

void ChainStrip::paint (Graphics& g)
{
    const float s = ed.sc();
    const int sel = ed.proc.selectedModule.load();
    for (int t = 0; t < kTiles; ++t)
    {
        auto r = tileRect (t);
        if (dragging && t == dragFrom) r = r.translated (0, 3.0f * s);
        const int m = moduleAt (t);
        const bool isSel = (m < 0 && sel == MasterMixEditor::kAnalysis) || (m >= 0 && sel == m);
        const Colour c = m < 0 ? col::accent : col::forModule (m);
        const bool on = m < 0 ? true : ed.proc.moduleOn (m);
        const bool soloOff = m >= 0 && MasterMixProcessor::moduleOnParam (m) != nullptr && on && ! ed.proc.moduleActive (m);   // coupé par l'écoute solo
        // flèche entre les tuiles
        if (t > 0)
        {
            const auto pr = tileRect (t - 1);
            const float ax = (pr.getRight() + r.getX()) * 0.5f, ay = r.getCentreY();
            Path ar; ar.startNewSubPath (ax - 2.0f * s, ay - 3.5f * s); ar.lineTo (ax + 2.0f * s, ay); ar.lineTo (ax - 2.0f * s, ay + 3.5f * s);
            g.setColour (t == 1 ? Colours::transparentBlack : col::label.withAlpha (0.8f));
            g.strokePath (ar, PathStrokeType (1.2f * s, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.setColour (Colours::black.withAlpha (0.3f));
        g.fillRoundedRectangle (r.translated (1.0f * s, 1.5f * s), 6.0f * s);
        ColourGradient bg (isSel ? Colour (0xff18222c) : Colour (0xff12161c), r.getX(), r.getY(), isSel ? Colour (0xff0f151b) : Colour (0xff0b0e12), r.getX(), r.getBottom(), false);
        g.setGradientFill (bg);
        g.fillRoundedRectangle (r, 6.0f * s);
        if (isSel)
        {
            g.setColour (c.withAlpha (0.18f * ed.glow()));
            g.drawRoundedRectangle (r.expanded (1.5f * s), 7.0f * s, 3.0f * s);
        }
        if (dragging && t == dragOver && t != dragFrom)
        {
            g.setColour (col::accent);
            g.fillRect (Rectangle<float> (r.getX() - 5.5f * s, r.getY(), 2.0f * s, r.getHeight()));
        }
        if (isSel) { g.setColour (c); g.drawRoundedRectangle (r.reduced (0.5f), 6.0f * s, 1.0f); }
        const float alpha = on && ! soloOff ? 1.0f : 0.45f;
        auto in = r.reduced (8.0f * s, 6.0f * s);
        g.setFont (ed.font (2, 7.0f * s).withExtraKerningFactor (0.2f));
        g.setColour (c.withMultipliedAlpha (alpha));
        static const char* tags[MasterMixProcessor::numModules] = { "IN", "CONSOLE", "EQ", "COMP", "MULTI", "STÉRÉO", "SAT", "LIMIT", "OUT" };
        static const char* names[MasterMixProcessor::numModules] = { "Entrée", "PreMix", "QMix", "CompMix", "Multibande", "Imageur", "Bande", "LMix", "Sortie" };
        g.drawText (m < 0 ? String ("ASSISTANT") : String::fromUTF8 (tags[m]), in.withHeight (10.0f * s), Justification::centredLeft, false);
        if (m >= 0 && (ed.proc.soloModule.load() == m || (m == MasterMixProcessor::mEq && ed.proc.soloBand.load() >= 0)))
        {
            g.setColour (col::amber);
            g.drawText ("SOLO", in.withHeight (10.0f * s).withTrimmedRight (10.0f * s), Justification::centredRight, false);
        }
        // voyant de marche (cliquable) ; l'analyse affiche son état
        if (m < 0 || MasterMixProcessor::moduleOnParam (m) != nullptr)
        {
            const auto led = Rectangle<float> (5.0f * s, 5.0f * s).withCentre ({ in.getRight() - 2.5f * s, in.getY() + 5.0f * s });
            const bool lit = m < 0 ? ed.proc.analyzer.state.load() == mm::MixAnalyzer::capturing : on;
            if (lit) { g.setColour (c.withAlpha (0.35f * ed.glow())); g.fillEllipse (led.expanded (2.5f * s)); }
            g.setColour (lit ? c : Colour (0xff2a313b));
            g.fillEllipse (led);
        }
        g.setColour (col::text.withAlpha (alpha));
        g.setFont (ed.font (2, 9.6f * s));
        String title = m < 0 ? String ("Analyse") : String::fromUTF8 (names[m]);
        g.drawText (title, Rectangle<float> (in.getX(), in.getY() + 10.5f * s, in.getWidth(), 13.0f * s), Justification::centredLeft, false);
        g.setColour (col::dim.withAlpha (alpha));
        g.setFont (ed.font (0, 7.0f * s));
        String sub;
        if (m < 0)
        {
            const int st = ed.proc.analyzer.state.load();
            sub = st == mm::MixAnalyzer::capturing ? String::fromUTF8 ("Écoute ") + String ((int) ed.proc.analyzer.secondsCaptured.load()) + " s"
                : ed.proc.suggestions.empty() ? String::fromUTF8 ("Écouter le mix") : String ((int) ed.proc.suggestions.size()) + " suggestions";
        }
        else sub = subtitle (m);
        g.drawFittedText (sub, Rectangle<float> (in.getX(), in.getY() + 23.5f * s, in.getWidth() - 6.0f * s, 10.0f * s).toNearestInt(), Justification::centredLeft, 1, 0.85f);
        // barre d'activité
        const auto bar = Rectangle<float> (in.getX(), r.getBottom() - 7.0f * s, in.getWidth(), 2.4f * s);
        g.setColour (col::track);
        g.fillRoundedRectangle (bar, 1.2f * s);
        float v = m < 0 ? (ed.proc.analyzer.state.load() == mm::MixAnalyzer::capturing ? jmin (1.0f, (float) ed.proc.analyzer.secondsCaptured.load() / 60.0f) : 0.0f)
                        : (on ? meterOf (m) : 0.0f);
        if (v > 0.002f)
        {
            g.setColour (c.withMultipliedAlpha (alpha));
            const bool fromRight = m == MasterMixProcessor::mComp || m == MasterMixProcessor::mMulti || m == MasterMixProcessor::mLimit;
            g.fillRoundedRectangle (fromRight ? bar.withTrimmedLeft (bar.getWidth() * (1.0f - v)) : bar.withWidth (bar.getWidth() * v), 1.2f * s);
        }
        // poignée de déplacement des modules mobiles
        if (t >= 2 && t < 2 + MasterMixProcessor::kMovable)
        {
            g.setColour (col::label.withAlpha (0.7f));
            for (int k = 0; k < 3; ++k) for (int j = 0; j < 2; ++j)
                g.fillEllipse (Rectangle<float> (1.6f * s, 1.6f * s).withCentre ({ in.getRight() - 4.0f * s + j * 3.4f * s, in.getY() + 17.0f * s + k * 3.4f * s }));
        }
    }
}

void ChainStrip::mouseDown (const MouseEvent& e)
{
    const auto p = e.position;
    for (int t = 0; t < kTiles; ++t)
    {
        const auto r = tileRect (t);
        if (! r.contains (p)) continue;
        const int m = moduleAt (t);
        if (e.mods.isPopupMenu())
        {
            if (m >= 0 && MasterMixProcessor::moduleOnParam (m) != nullptr)
                ed.showParamMidiMenu (ed.mp (MasterMixProcessor::moduleOnParam (m)), ed.mp (MasterMixProcessor::moduleOnParam (m))->getName (40));
            return;
        }
        const float s = ed.sc();
        const auto ledZone = Rectangle<float> (16.0f * s, 16.0f * s).withCentre ({ r.getRight() - 10.5f * s, r.getY() + 11.0f * s });
        if (m >= 0 && MasterMixProcessor::moduleOnParam (m) != nullptr && ledZone.contains (p)) { ed.toggleParam (MasterMixProcessor::moduleOnParam (m)); repaint(); return; }
        ed.selectModule (m < 0 ? MasterMixEditor::kAnalysis : m);
        dragFrom = (t >= 2 && t < 2 + MasterMixProcessor::kMovable) ? t : -1;
        dragOver = dragFrom; dragging = false;
        repaint();
        return;
    }
}

void ChainStrip::mouseDrag (const MouseEvent& e)
{
    if (dragFrom < 0) return;
    if (e.getDistanceFromDragStart() > 6) dragging = true;
    if (! dragging) return;
    for (int t = 2; t < 2 + MasterMixProcessor::kMovable; ++t)
        if (e.position.x < tileRect (t).getRight() || t == 1 + MasterMixProcessor::kMovable) { if (dragOver != t) { dragOver = t; repaint(); } break; }
}

void ChainStrip::mouseUp (const MouseEvent&)
{
    if (dragging && dragFrom >= 0 && dragOver >= 0 && dragOver != dragFrom)
    {
        ed.proc.moveModule (dragFrom - 2, dragOver - 2);
        ed.showStatus (String::fromUTF8 ("ORDRE DE LA CHAÎNE MODIFIÉ"));
    }
    dragging = false; dragFrom = dragOver = -1;
    repaint();
}

void ChainStrip::tick()
{
    bool changed = false;
    for (int m = 0; m < MasterMixProcessor::numModules; ++m)
    {
        const float v = meterOf (m);
        if (std::abs (v - lastGr[m]) > 0.01f) { lastGr[m] = v; changed = true; }
    }
    const int solo = ed.proc.soloModule.load() * 64 + ed.proc.soloBand.load();
    if (solo != lastSolo) { lastSolo = solo; changed = true; }
    if (changed || ed.proc.analyzer.state.load() == mm::MixAnalyzer::capturing) repaint();
}

//==============================================================================
//  Page (base)
//==============================================================================
Page::Page (MasterMixEditor& e, int m) : module (m), ed (e), mc (m >= 0 && m < MasterMixProcessor::numModules ? col::forModule (m) : col::accent) {}
float Page::s() const { return ed.sc(); }

Knob* Page::knob (RangedAudioParameter* p, const String& l, Rectangle<float> r, std::function<String (float)> fmt, Colour c, bool bip)
{
    auto k = std::make_unique<Knob> (ed, l, c.isTransparent() ? mc : c);
    k->attach (p, bip);
    k->format = std::move (fmt);
    k->ringScale = r.getWidth() < 64.0f ? 0.80f : 0.88f;
    addAndMakeVisible (*k);
    items.push_back ({ k.get(), r });
    knobs.push_back (std::move (k));
    return knobs.back().get();
}

Chip* Page::chip (const String& t, Rectangle<float> r, std::function<bool()> on, std::function<void()> click, Colour c)
{
    auto ch = std::make_unique<Chip> (ed, t, c.isTransparent() ? mc : c);
    ch->isOn = std::move (on); ch->onClick = std::move (click);
    addAndMakeVisible (*ch);
    items.push_back ({ ch.get(), r });
    chips.push_back (std::move (ch));
    return chips.back().get();
}

void Page::resized()
{
    const float k = s();
    for (auto& it : items) it.c->setBounds (Rectangle<float> (it.r.getX() * k, it.r.getY() * k, it.r.getWidth() * k, it.r.getHeight() * k).toNearestInt());
}

void Page::paint (Graphics& g)
{
    const float k = s();
    paintVisual (g, k);
    g.setFont (ed.font (2, 7.2f * k).withExtraKerningFactor (0.2f));
    for (auto& l : labels)
    {
        g.setColour (l.t.startsWith ("!") ? mc : col::dim);
        g.drawText (l.t.startsWith ("!") ? l.t.substring (1) : l.t, Rectangle<float> (l.r.getX() * k, l.r.getY() * k, l.r.getWidth() * k, l.r.getHeight() * k), Justification::centredLeft, false);
    }
}

void Page::tick()
{
    for (auto& k : knobs) k->tick();
    for (auto& c : chips) { const bool on = c->isOn ? c->isOn() : false; if (on != c->lastOn) c->repaint(); }
    if (animated && isShowing()) repaint();
}

//==============================================================================
//  Colonne de mesures
//==============================================================================
Rectangle<float> Meters::targetRect() const { const float s = ed.sc(); return { 92.0f * s, 8.0f * s, (float) getWidth() - 100.0f * s, 14.0f * s }; }

void Meters::tick()
{
    if (++slow >= 6)
    {
        slow = 0;
        lmix::Loudness::snapshot (ed.proc.loudOut.hist, histI);
        lmix::Loudness::snapshot (ed.proc.loudOut.histS, histS);
        integrated = lmix::Loudness::integrated (histI);
        lra = lmix::Loudness::range (histS);
    }
    shownCorr += (ed.proc.corr.load() - shownCorr) * 0.25f;
    repaint();
}

void Meters::paint (Graphics& g)
{
    const float s = ed.sc();
    const auto b = getLocalBounds().toFloat();
    paintPanel (g, b, s);
    const auto& tg = LmixProcessor::targets()[(size_t) jlimit (0, (int) LmixProcessor::targets().size() - 1, ed.proc.targetIdx.load())];
    g.setFont (ed.font (2, 7.2f * s).withExtraKerningFactor (0.2f));
    g.setColour (col::dim);
    g.drawText ("LOUDNESS", Rectangle<float> (12 * s, 8 * s, 80 * s, 14 * s), Justification::centredLeft, false);
    g.setColour (col::accent);
    g.drawText (String::fromUTF8 ("CIBLE  ") + String (tg.shortName).toUpperCase() + String::fromUTF8 (" ▾"), targetRect().withTrimmedRight (6 * s), Justification::centredRight, false);
    const double M = ed.proc.momentary.load(), S = ed.proc.shortTerm.load(), TP = mm::gainToDb (ed.proc.truePeakMax.load() + 1e-12);
    const bool codec = ed.proc.codecMode.load() > 0;
    const double TPC = ed.proc.codecTp.load();
    struct Row { const char* n; double v; const char* u; Colour c; bool big; };
    const Row rows[6] = { { "INTÉGRÉ", integrated, "LUFS", col::accent, true }, { "COURT TERME", S, "LUFS", col::text, false }, { "MOMENTANÉ", M, "LUFS", col::text, false },
                          { codec ? "TP APRÈS CODEC" : "TRUE PEAK", codec ? TPC : TP, "dBTP", codec ? (TPC > -0.05 ? col::red : col::amber) : (TP > (double) ed.proc.pv ("lim_ceiling") + 0.05 ? col::red : col::text), false }, { "LRA", lra, "LU", col::text, false }, { "PLR", TP - integrated, "dB", col::text, false } };
    float y = 28.0f * s;
    for (int i = 0; i < 6; ++i)
    {
        const float h = (rows[i].big ? 25.0f : 19.0f) * s;
        const bool valid = i == 4 ? lra > 0.0 : i == 5 ? (integrated > -199 && TP > -199) : rows[i].v > -199 && rows[i].v > -120;
        g.setFont (ed.font (2, 6.6f * s).withExtraKerningFactor (0.2f));
        g.setColour (col::dim);
        g.drawText (String::fromUTF8 (rows[i].n), Rectangle<float> (12 * s, y, 80 * s, h), Justification::centredLeft, false);
        g.setFont (ed.font (3, (rows[i].big ? 17.0f : 12.0f) * s));
        g.setColour (i == 0 && valid && std::abs (integrated - tg.lufs) < 1.0 ? col::green : rows[i].c);
        const String v = valid ? String (rows[i].v, 1) : String::fromUTF8 ("—");
        g.drawText (v, Rectangle<float> (60 * s, y, b.getWidth() - 96 * s, h), Justification::centredRight, false);
        g.setFont (ed.font (2, 5.8f * s));
        g.setColour (col::dim);
        g.drawText (rows[i].u, Rectangle<float> (b.getWidth() - 34 * s, y, 26 * s, h), Justification::centredLeft, false);
        g.setColour (col::grid);
        g.fillRect (Rectangle<float> (12 * s, y + h, b.getWidth() - 24 * s, 1.0f));
        y += h + 1.0f * s;
    }
    // image stéréo
    y += 6.0f * s;
    g.setFont (ed.font (2, 7.2f * s).withExtraKerningFactor (0.2f));
    g.setColour (col::dim);
    g.drawText (String::fromUTF8 ("IMAGE STÉRÉO"), Rectangle<float> (12 * s, y, 120 * s, 12 * s), Justification::centredLeft, false);
    y += 15.0f * s;
    const float side = 72.0f * s;
    auto sc = Rectangle<float> (12 * s, y, side, side);
    paintScope (g, sc, ed.scope, ed.scopePos, s, col::green, 0.45f);
    const float x0 = sc.getRight() + 10 * s, w = b.getWidth() - x0 - 12 * s;
    g.setFont (ed.font (2, 6.4f * s).withExtraKerningFactor (0.2f));
    g.setColour (col::dim);
    g.drawText (String::fromUTF8 ("CORRÉLATION"), Rectangle<float> (x0, y, w, 10 * s), Justification::centredLeft, false);
    auto bar = Rectangle<float> (x0, y + 13 * s, w, 4.0f * s);
    g.setColour (col::track); g.fillRoundedRectangle (bar, 2.0f * s);
    const float cx = bar.getCentreX(), v = jlimit (-1.0f, 1.0f, shownCorr);
    g.setColour (v < 0 ? col::red : col::green);
    g.fillRoundedRectangle (v >= 0 ? Rectangle<float> (cx, bar.getY(), bar.getWidth() * 0.5f * v, bar.getHeight()) : Rectangle<float> (cx + bar.getWidth() * 0.5f * v, bar.getY(), -bar.getWidth() * 0.5f * v, bar.getHeight()), 2.0f * s);
    g.setColour (col::label); g.fillRect (Rectangle<float> (cx - 0.5f, bar.getY() - 2 * s, 1.0f, bar.getHeight() + 4 * s));
    g.setFont (ed.font (3, 12.0f * s)); g.setColour (col::text);
    g.drawText ((v >= 0 ? "+" : "") + String (v, 2), Rectangle<float> (x0, y + 20 * s, w, 15 * s), Justification::centredLeft, false);
    g.setFont (ed.font (2, 6.4f * s).withExtraKerningFactor (0.2f)); g.setColour (col::dim);
    g.drawText ("SIDE / MID", Rectangle<float> (x0, y + 40 * s, w, 10 * s), Justification::centredLeft, false);
    g.setFont (ed.font (3, 12.0f * s)); g.setColour (col::text);
    g.drawText (String ((int) std::round (ed.proc.sideRatio.load() * 100.0f)) + " %", Rectangle<float> (x0, y + 51 * s, w, 15 * s), Justification::centredLeft, false);
}

void Meters::mouseDown (const MouseEvent& e)
{
    if (! targetRect().contains (e.position) && ! e.mods.isPopupMenu())
    {
        // clic sur les valeurs : remise à zéro des mesures
        if (e.position.y < 170.0f * ed.sc()) { ed.proc.resetMeters = true; ed.showStatus (String::fromUTF8 ("MESURES REMISES À ZÉRO")); }
        return;
    }
    {
        PopupMenu m; m.setLookAndFeel (&ed.menuLnf);
        MmMenu::addHeader (m, ed.fonts, MmMenu::icoAnalyzer, col::accent, "Loudness Target", String::fromUTF8 ("Repère d'affichage seulement"));
        const auto& t = LmixProcessor::targets();
        for (int i = 0; i < (int) t.size(); ++i) m.addItem (1 + i, t[(size_t) i].name, true, ed.proc.targetIdx.load() == i);
        m.addSeparator();
        m.addItem (100, "Reset Loudness Meters");
        m.addItem (101, "Reset On Play", true, ed.proc.resetOnPlay.load());
        m.showMenuAsync (ed.menuAt(), [this, alive = Component::SafePointer<Component> (this)] (int r)
        {
            if (alive == nullptr) return;
            if (r >= 1 && r < 100) ed.proc.targetIdx = r - 1;
            else if (r == 100) ed.proc.resetMeters = true;
            else if (r == 101) ed.proc.resetOnPlay = ! ed.proc.resetOnPlay.load();
            repaint();
        });
    }
}

//==============================================================================
//  Éditeur
//==============================================================================
RangedAudioParameter* MasterMixEditor::subParam (AudioProcessor& p, const String& id)
{
    for (auto* q : p.getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (q))
            if (rp->paramID == id) return rp;
    return nullptr;
}

MasterMixEditor::MasterMixEditor (MasterMixProcessor& p, bool fullScreenChild)
    : AudioProcessorEditor (p), proc (p), chain (*this), meters (*this),
      inKnob (*this, "Gain", col::accent), ceilKnob (*this, "Plafond", col::limit), fsChild (fullScreenChild)
{
    fonts.reg  = Typeface::createSystemTypefaceFor (BinaryData::PoppinsRegular_ttf, BinaryData::PoppinsRegular_ttfSize);
    fonts.med  = Typeface::createSystemTypefaceFor (BinaryData::PoppinsMedium_ttf, BinaryData::PoppinsMedium_ttfSize);
    fonts.bold = Typeface::createSystemTypefaceFor (BinaryData::PoppinsBold_ttf, BinaryData::PoppinsBold_ttfSize);
    mono       = Typeface::createSystemTypefaceFor (BinaryData::IBMPlexMonoSemiBold_ttf, BinaryData::IBMPlexMonoSemiBold_ttfSize);
    menuLnf.f = fonts;
    logo = Drawable::createFromImageData (BinaryData::NineHandsLogoWhite_svg, BinaryData::NineHandsLogoWhite_svgSize);

    setOpaque (true);
    addAndMakeVisible (chain);
    addAndMakeVisible (meters);
    buildPages();
    addAndMakeVisible (pills);

    inKnob.attach (mp ("in_gain"), true);        inKnob.format = [] (float v) { return dbStr (v); };   
    ceilKnob.attach (mp ("lim_ceiling"));         ceilKnob.format = [this] (float v) { return String (v, 1) + (proc.pv ("lim_tp") > 0.5f ? " dBTP" : " dB"); }; 
    addAndMakeVisible (inKnob); addAndMakeVisible (ceilKnob);

    // macros
    struct Mac { const char* id; const char* label; Colour c; bool bip; std::function<String (float)> f; };
    const Mac mac[8] = {
        { "tone_tilt", "Tonalité", col::eq, true, [] (float v) { return std::abs (v) < 0.05f ? String ("Neutre") : dbStr (v); } },
        { "tone_air", "Air", col::eq, true, [] (float v) { return dbStr (v); } },
        { "comp_peak", "Glue", col::comp, false, {} },
        { "lim_transient", "Punch", col::limit, false, [] (float v) { return String ((int) std::round (v)) + " %"; } },
        { "con_drive", "Couleur", col::console, true, {} },
        { "st_width", "Largeur", col::stereo, false, [] (float v) { return String ((int) std::round (v)) + " %"; } },
        { "st_mono", "Basses mono", col::stereo, false, [] (float v) { return v <= 20.5f ? String ("Off") : String ((int) std::round (v)) + " Hz"; } },
        { "lim_gain", "Loudness", col::limit, false, [] (float v) { return dbStr (v); } } };
    for (auto& m : mac)
    {
        auto k = std::make_unique<Knob> (*this, String::fromUTF8 (m.label), m.c);
        k->attach (mp (m.id), m.bip);
        k->format = m.f;
        addAndMakeVisible (*k);
        macros.push_back (std::move (k));
    }
    macros[2]->format = [this] (float v) { return proc.pv ("comp_type") > 0.5f ? dbStr (v) : String ((int) std::round (v)) + " %"; };
    macros[4]->format = [this] (float v)
    {
        static const char* sh[6] = { "Tube", "Trans.", "Op-Amp", "Vintage", "Crisp", "Digital" };
        return String (sh[jlimit (0, 5, (int) proc.pv ("con_model"))]) + " " + (v > 0.04f ? "+" : "") + String (v, 1);
    };

    // pastilles de la façade
    auto addChip = [this] (const String& t, Rectangle<float> r, Colour c, std::function<bool()> on, std::function<void()> click) -> Chip*
    {
        auto ch = std::make_unique<Chip> (*this, t, c);
        ch->isOn = std::move (on); ch->onClick = std::move (click);
        addAndMakeVisible (*ch);
        chipRects.push_back ({ ch.get(), r });
        chips.push_back (std::move (ch));
        return chips.back().get();
    };
    auto midiFor = [this] (Chip* c, const char* id) { c->onRight = [this, id] { showParamMidiMenu (mp (id), mp (id)->getName (40)); }; };
    midiFor (addChip (String::fromUTF8 ("Ø L"), { 26, 506, 42, 15 }, col::accent, [this] { return proc.pv ("in_invL") > 0.5f; }, [this] { toggleParam ("in_invL"); }), "in_invL");
    midiFor (addChip (String::fromUTF8 ("Ø R"), { 72, 506, 42, 15 }, col::accent, [this] { return proc.pv ("in_invR") > 0.5f; }, [this] { toggleParam ("in_invR"); }), "in_invR");
    addChip ("Mono", { 118, 506, 42, 15 }, col::accent, [this] { return (int) proc.pv ("mon_listen") == 1; },
             [this] { proc.setParam ("mon_listen", (int) proc.pv ("mon_listen") == 1 ? 0.0f : 1.0f); });
    midiFor (addChip ("Gain Match", { 196, 506, 64, 16 }, col::accent, [this] { return proc.pv ("mon_match") > 0.5f; }, [this] { toggleParam ("mon_match"); }), "mon_match");
    midiFor (addChip ("Delta", { 264, 506, 50, 16 }, col::accent, [this] { return proc.pv ("mon_delta") > 0.5f; }, [this] { toggleParam ("mon_delta"); }), "mon_delta");
    addChip ("Side", { 318, 506, 44, 16 }, col::accent, [this] { return (int) proc.pv ("mon_listen") == 2; },
             [this] { proc.setParam ("mon_listen", (int) proc.pv ("mon_listen") == 2 ? 0.0f : 2.0f); });
    addChip ("L", { 366, 506, 26, 16 }, col::accent, [this] { return (int) proc.pv ("mon_listen") == 3; },
             [this] { proc.setParam ("mon_listen", (int) proc.pv ("mon_listen") == 3 ? 0.0f : 3.0f); });
    addChip ("R", { 396, 506, 26, 16 }, col::accent, [this] { return (int) proc.pv ("mon_listen") == 4; },
             [this] { proc.setParam ("mon_listen", (int) proc.pv ("mon_listen") == 4 ? 0.0f : 4.0f); });
    {
        auto* ref = addChip (String::fromUTF8 ("Référence…"), { 430, 506, 128, 16 }, col::accent, [this] { return proc.pv ("mon_ref") > 0.5f; },
                             [this] { if (! proc.hasReference()) loadReference(); else toggleParam ("mon_ref"); });
        ref->textFn = [this] { return proc.hasReference() ? String::fromUTF8 ("Réf. : ") + proc.referenceName() : String::fromUTF8 ("Charger une référence…"); };
        ref->onRight = [this]
        {
            PopupMenu m; m.setLookAndFeel (&menuLnf);
            MmMenu::addHeader (m, fonts, MmMenu::icoAnalyzer, col::accent, String::fromUTF8 ("Référence"), proc.hasReference() ? proc.referenceName() : String::fromUTF8 ("Aucune"));
            m.addItem (1, "Load Reference...");
            m.addItem (2, "Clear Reference", proc.hasReference());
            const Component::SafePointer<Component> alive (this);
            m.showMenuAsync (menuAt(), [this, alive] (int r) { if (alive == nullptr) return; if (r == 1) loadReference(); else if (r == 2) proc.clearReference(); });
        };
    }
    // écoute d'un module seul (le module affiché) ou d'une bande d'EQ seule
    {
        auto* solo = addChip ("Solo", { 562, 506, 70, 16 }, col::accent, [this] { return proc.soloModule.load() >= 0 || proc.soloBand.load() >= 0; }, [this]
        {
            if (proc.soloModule.load() >= 0 || proc.soloBand.load() >= 0) { proc.soloModule = -1; proc.soloBand = -1; showStatus (String::fromUTF8 ("ÉCOUTE NORMALE")); return; }
            const int m = proc.selectedModule.load();
            if (m < MasterMixProcessor::mConsole || m > MasterMixProcessor::mLimit) { showStatus (String::fromUTF8 ("AFFICHEZ UN MODULE POUR L'ÉCOUTER SEUL")); return; }
            proc.soloModule = m;
            showStatus (String::fromUTF8 ("MODULE SEUL : ") + moduleName (m).toUpperCase());
        });
        solo->textFn = [this]
        {
            if (proc.soloBand.load() >= 0) return String::fromUTF8 ("Bande ") + String (proc.soloBand.load() + 1) + String::fromUTF8 (" seule");
            if (proc.soloModule.load() >= 0) return moduleName (proc.soloModule.load()) + String::fromUTF8 (" seul");
            return String ("Solo");
        };
    }
    // écoute codec (simulation)
    {
        auto* codec = addChip ("Plateforme", { 636, 506, 88, 16 }, col::amber, [this] { return proc.codecMode.load() > 0 || proc.normListen.load(); }, [this]
        {
            const auto& tg = LmixProcessor::targets()[(size_t) jlimit (0, (int) LmixProcessor::targets().size() - 1, proc.targetIdx.load())];
            PopupMenu m; m.setLookAndFeel (&menuLnf);
            MmMenu::addHeader (m, fonts, MmMenu::icoAnalyzer, col::amber, String::fromUTF8 ("Écoute plateforme"), String::fromUTF8 ("Simulation, ignorée à l'export"));
            m.addItem (10, String::fromUTF8 ("Niveau De Lecture (Cible ") + String (tg.lufs, 0) + " LUFS)", true, proc.normListen.load());
            m.addSeparator();
            m.addItem (1, String::fromUTF8 ("Codec Coupé"), true, proc.codecMode.load() == 0);
            m.addItem (2, String::fromUTF8 ("MP3 128 kb/s (coupure 16 kHz)"), true, proc.codecMode.load() == 1);
            m.addItem (3, String::fromUTF8 ("AAC 256 kb/s (coupure 19,5 kHz)"), true, proc.codecMode.load() == 2);
            const Component::SafePointer<Component> alive (this);
            m.showMenuAsync (menuAt(), [this, alive] (int r)
            {
                if (alive == nullptr) return;
                if (r < 1) return;
                if (r == 10)
                {
                    proc.normListen = ! proc.normListen.load();
                    showStatus (proc.normListen.load() ? String::fromUTF8 ("ÉCOUTE AU NIVEAU DES PLATEFORMES : ") + String (proc.normDb.load(), 1) + " dB" : String::fromUTF8 ("NIVEAU DE LECTURE COUPÉ"));
                    return;
                }
                proc.codecMode = r - 1;
                showStatus (r == 1 ? String::fromUTF8 ("ÉCOUTE CODEC COUPÉE") : String::fromUTF8 ("ÉCOUTE ") + String (MasterMixProcessor::codecName (r - 1)).toUpperCase());
            });
        });
        codec->textFn = [this]
        {
            const int c = proc.codecMode.load(); const bool nl = proc.normListen.load();
            String t = c == 1 ? String ("MP3 128") : c == 2 ? String ("AAC 256") : String();
            if (nl) t << (t.isEmpty() ? "" : " ") << String (proc.normDb.load(), 1) << " dB";
            return t.isEmpty() ? String::fromUTF8 ("Plateforme ▾") : t;
        };
    }
    addChip ("A", { 822, 15, 20, 16 }, col::accent, [this] { return proc.abSlot.load() == 0; }, [this] { proc.switchAB (0); showStatus ("A"); });
    addChip ("B", { 846, 15, 20, 16 }, col::accent, [this] { return proc.abSlot.load() == 1; }, [this] { proc.switchAB (1); showStatus ("B"); });
    midiFor (addChip ("True Peak", { 778, 506, 54, 15 }, col::limit, [this] { return proc.pv ("lim_tp") > 0.5f; }, [this] { toggleParam ("lim_tp"); }), "lim_tp");
    addChip ("16 bits", { 836, 506, 50, 15 }, col::limit, [this] { return (int) proc.pv ("lim_dither") == 1; },
             [this] { proc.setParam ("lim_dither", (int) proc.pv ("lim_dither") == 1 ? 0.0f : 1.0f); });
    addChip ("24 bits", { 890, 506, 50, 15 }, col::limit, [this] { return (int) proc.pv ("lim_dither") == 2; },
             [this] { proc.setParam ("lim_dither", (int) proc.pv ("lim_dither") == 2 ? 0.0f : 2.0f); });

    if (fsChild)
    {
        // plein écran : la taille est donnée par la fenêtre plein écran ; rien n'est lu ni écrit dans les tailles de fenêtre
        setSize (kW, kH);
    }
    else
    {
    setResizable (true, true);
    setResizeLimits (kW, kH, kMaxW, kMaxH);
    getConstrainer()->setFixedAspectRatio ((double) kW / kH);
    // taille de la fenêtre : celle choisie pour elle (le temps de la session), sinon la taille par défaut
    sizeKeeper.open (*this, nhsize::file ("MasterMix"), proc.ownSize, { { 60, scaleWidth (0) }, { 75, scaleWidth (1) }, { 100, scaleWidth (2) } },
                     kMaxW, [this] (int w) { setSize (w, roundToInt ((double) w * kH / kW)); }, NineHandsSize::SizeKeeper::byWidth);
    }
    for (auto* prm : proc.getParameters()) lastVals.push_back (prm->getValue());
    powerGlow = proc.pv ("power") > 0.5f ? 1.0f : 0.0f;
    selectModule (proc.selectedModule.load());
    startTimerHz (30);
}

MasterMixEditor::~MasterMixEditor() { fullScreen.reset(); PopupMenu::dismissAllActiveMenus(); stopTimer(); if (! fsChild) hostLock.detach(); }

//------------------------------------------------------------------ plein écran
// Fenêtre à part, sans bordure, qui couvre l'écran où se trouve MasterMix : une seconde interface y est affichée au plus
// grand, centrée sur fond noir. La fenêtre du DAW, sa taille et la taille par défaut ne sont pas touchées.
Rectangle<int> MasterMixEditor::fitCentred (Rectangle<int> area)
{
    const double sW = (double) area.getWidth() / kW, sH = (double) area.getHeight() / kH, s = jmin (sW, sH);
    const int w = jmax (kW / 2, (int) std::floor (kW * s)), h = roundToInt ((double) w * kH / kW);
    return Rectangle<int> (w, h).withCentre (area.getCentre());
}

struct MasterMixEditor::FullScreenWindow : public Component
{
    FullScreenWindow (MasterMixEditor& o) : owner (o), inner (o.proc, true)
    {
        setOpaque (true);
        setWantsKeyboardFocus (true);
        addAndMakeVisible (inner);
        inner.onLeaveFullScreen = [this] { close(); };
        const auto& d = *Desktop::getInstance().getDisplays().getDisplayForRect (owner.getScreenBounds());
       #if JUCE_MAC
        const auto area = d.userBounds.toNearestInt();        // sous la barre des menus
       #else
        const auto area = d.logicalBounds.toNearestInt();
       #endif
        addToDesktop (ComponentPeer::windowAppearsOnTaskbar);
        setBounds (area);
        setVisible (true);
        toFront (true);
    }
    void paint (Graphics& g) override { g.fillAll (Colours::black); }
    void resized() override { inner.setBounds (MasterMixEditor::fitCentred (getLocalBounds())); }
    bool keyPressed (const KeyPress& k) override { if (k == KeyPress::escapeKey) { close(); return true; } return false; }
    void mouseDoubleClick (const MouseEvent&) override { close(); }      // double-clic dans une marge noire
    void userTriedToCloseWindow() override { close(); }
    void close()
    {
        Component::SafePointer<MasterMixEditor> o (&owner);
        MessageManager::callAsync ([o] { if (o != nullptr) o->leaveFullScreen(); });
    }
    MasterMixEditor& owner;
    MasterMixEditor inner;
};

// pendant le plein écran, la fenêtre du DAW est voilée ; un clic dessus ramène l'interface ici
void MasterMixEditor::paintOverChildren (Graphics& g)
{
    if (fullScreen == nullptr) return;
    g.fillAll (Colours::black.withAlpha (0.82f));
    g.setColour (Colours::white.withAlpha (0.9f)); g.setFont (font (2, 13.0f * sc()));
    g.drawText (String::fromUTF8 ("MASTERMIX EST EN PLEIN ÉCRAN"), getLocalBounds().translated (0, roundToInt (-10 * sc())), Justification::centred, false);
    g.setColour (col::dim); g.setFont (font (0, 9.0f * sc()));
    g.drawText (String::fromUTF8 ("Échap dans le plein écran, ou un clic ici, pour revenir"), getLocalBounds().translated (0, roundToInt (12 * sc())), Justification::centred, false);
}

void MasterMixEditor::enterFullScreen()
{
    if (fsChild || fullScreen != nullptr) return;
    PopupMenu::dismissAllActiveMenus();
    valueBox.reset();
    fullScreen = std::make_unique<FullScreenWindow> (*this);
    repaint();
}

void MasterMixEditor::leaveFullScreen()
{
    if (fsChild) { if (onLeaveFullScreen) onLeaveFullScreen(); return; }
    if (fullScreen == nullptr) return;
    PopupMenu::dismissAllActiveMenus();
    fullScreen.reset();
    selectModule (proc.selectedModule.load());
    lastPeer = nullptr;
    repaint();
}

Font MasterMixEditor::font (int w, float h) const
{
    if (w == 3) return fnt (mono, h);
    return fnt (w == 0 ? fonts.reg : w == 1 ? fonts.med : fonts.bold, h);
}

MmUi::Page* MasterMixEditor::pageFor (int m) const { return isPositiveAndBelow (m, (int) pages.size()) ? pages[(size_t) m].get() : nullptr; }

void MasterMixEditor::selectModule (int m)
{
    m = jlimit (0, (int) kAnalysis, m);
    proc.selectedModule = m;
    for (int i = 0; i < (int) pages.size(); ++i) pages[(size_t) i]->setVisible (i == m);
    lastSelected = m;
    chain.repaint();
}

void MasterMixEditor::toggleParam (const char* id)
{
    if (auto* p = mp (id)) p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f);
}

int MasterMixEditor::scaleWidth (int idx)
{
    static const int ws[3] = { kW, 1200, 1600 };
    return ws[jlimit (0, 2, idx)];
}

void MasterMixEditor::layoutChip (Chip* c, Rectangle<float> r)
{
    const float s = sc();
    c->setBounds (Rectangle<float> (r.getX() * s, r.getY() * s, r.getWidth() * s, r.getHeight() * s).toNearestInt());
}

void MasterMixEditor::resized()
{
    const float s = sc();
    auto R = [s] (float x, float y, float w, float h) { return Rectangle<float> (x * s, y * s, w * s, h * s).toNearestInt(); };
    chain.setBounds (R (10, 46, 940, 56));
    for (auto& p : pages) p->setBounds (R (10, 110, 750, 262));
    meters.setBounds (R (768, 110, 182, 262));
    inKnob.ringScale = 0.86f; inKnob.setBounds (R (52, 398, 78, 96));
    ceilKnob.ringScale = 0.86f; ceilKnob.setBounds (R (820, 398, 78, 96));
    for (int i = 0; i < (int) macros.size(); ++i) { macros[(size_t) i]->ringScale = 0.78f; macros[(size_t) i]->setBounds (R (196.0f + 70.0f * (float) i, 404, 62, 84)); }
    for (auto& cr : chipRects) layoutChip (cr.first, cr.second);
    pills.setBounds (getLocalBounds());
    pills.toFront (false);
    if (loadDialog != nullptr) { loadDialog->setBounds (getLocalBounds()); loadDialog->toFront (false); }
    hostLock.setMinimumSize (kW, kH);
}

Rectangle<float> MasterMixEditor::pill() const     { const float s = sc(); return Rectangle<float> (236 * s, 24 * s).withCentre ({ 480 * s, 23 * s }); }
Rectangle<float> MasterMixEditor::pillPrev() const { const auto p = pill(); return p.withWidth (p.getHeight() * 0.9f); }
Rectangle<float> MasterMixEditor::pillNext() const { const auto p = pill(); return p.withTrimmedLeft (p.getWidth() - p.getHeight() * 0.9f); }
Rectangle<float> MasterMixEditor::powerRect() const { const float s = sc(); return Rectangle<float> (24 * s, 24 * s).withCentre ({ 930 * s, 23 * s }); }

void MasterMixEditor::paint (Graphics& g)
{
    lastPaint = nowS(); pendingSince = 0;
    const float s = sc();
    g.fillAll (col::bg);
    paintFacade (g, getLocalBounds().toFloat());

    // en-tête : logo NINE HANDS | DSP + nom
    if (auto* lg = logo.get())
        lg->drawWithin (g, Rectangle<float> (18 * s, 17 * s, 132 * s, 12 * s), RectanglePlacement::xLeft | RectanglePlacement::yMid, 0.92f);
    g.setColour (col::text.withAlpha (0.18f));
    g.fillRect (Rectangle<float> (162 * s, 14 * s, 1.0f, 18 * s));
    g.setColour (col::text);
    g.setFont (font (2, 18 * s));
    g.drawText ("MasterMix", Rectangle<float> (174 * s, 12 * s, 110 * s, 22 * s), Justification::centredLeft, false);
    g.setColour (col::dim);
    g.setFont (font (2, 6.8f * s).withExtraKerningFactor (0.3f));
    g.drawText ("MASTERING SUITE", Rectangle<float> (274 * s, 12 * s, 100 * s, 22 * s), Justification::centredLeft, false);

    // barre de presets / ligne d'état (même pastille)
    {
        const auto p = pill();
        g.setColour (Colour (0xff07090c)); g.fillRoundedRectangle (p, p.getHeight() * 0.5f);
        g.setColour (Colour (0xff252b34)); g.drawRoundedRectangle (p.reduced (0.5f), p.getHeight() * 0.5f, 1.0f);
        auto tri = [&] (Rectangle<float> r, bool left)
        {
            Path t; const auto c = r.getCentre(); const float h = 5.0f * s;
            if (left) t.addTriangle (c.x + h * 0.6f, c.y - h, c.x + h * 0.6f, c.y + h, c.x - h * 0.7f, c.y);
            else t.addTriangle (c.x - h * 0.6f, c.y - h, c.x - h * 0.6f, c.y + h, c.x + h * 0.7f, c.y);
            g.setColour (col::text.withAlpha (0.8f)); g.fillPath (t);
        };
        tri (pillPrev(), true); tri (pillNext(), false);
        g.setFont (font (1, 10.0f * s));
        if (statusAlpha > 0.0f)                                // la ligne d'état remplace le nom entre les flèches, toujours affichées
        {
            g.setColour (col::accent);
            nhstatus::draw (g, status, p.reduced (p.getHeight(), 0), Justification::centred);   // chiffres à chasse fixe
        }
        else
        {
            g.setColour (col::text);
            g.drawFittedText (proc.presetName + (proc.presetDirty.load() ? " *" : ""), p.reduced (p.getHeight(), 0).toNearestInt(), Justification::centred, 1, 0.7f);
        }
    }
    // latence, A / B, interrupteur
    g.setFont (font (2, 6.6f * s).withExtraKerningFactor (0.25f));
    g.setColour (col::dim);
    const double latMs = 1000.0 * proc.getLatencySamples() / jmax (1.0, proc.currentRate.load());
    g.drawText (String::fromUTF8 ("LATENCE ") + String (latMs, 1) + " MS", Rectangle<float> (640 * s, 15 * s, 174 * s, 16 * s), Justification::centredRight, false);
    {
        const auto r = powerRect();
        g.setColour (Colour (0xff0b0e12)); g.fillEllipse (r);
        g.setColour (col::segBorder); g.drawEllipse (r.reduced (0.5f), 1.0f);
        if (powerGlow > 0.01f) { g.setColour (col::accent.withAlpha (0.25f * powerGlow * glow())); g.fillEllipse (r.expanded (4 * s)); }
        Path p; const auto c = r.getCentre(); const float rr = r.getWidth() * 0.26f;
        p.addCentredArc (c.x, c.y, rr, rr, 0.0f, MathConstants<float>::pi * 0.22f, MathConstants<float>::pi * 1.78f, true);
        p.startNewSubPath (c.x, c.y - rr * 1.25f); p.lineTo (c.x, c.y - rr * 0.2f);
        g.setColour (col::dim.interpolatedWith (col::accent, powerGlow));
        g.strokePath (p, PathStrokeType (1.8f * s, PathStrokeType::curved, PathStrokeType::rounded));
    }

    // panneaux du bas
    paintPanel (g, Rectangle<float> (10 * s, 380 * s, 165 * s, 150 * s), s);
    paintPanel (g, Rectangle<float> (183 * s, 380 * s, 577 * s, 150 * s), s);
    paintPanel (g, Rectangle<float> (768 * s, 380 * s, 182 * s, 150 * s), s);
    g.setFont (font (2, 7.2f * s).withExtraKerningFactor (0.25f));
    g.setColour (col::dim);
    g.drawText (String::fromUTF8 ("ENTRÉE"), Rectangle<float> (22 * s, 386 * s, 100 * s, 12 * s), Justification::centredLeft, false);
    g.drawText ("MACROS", Rectangle<float> (196 * s, 386 * s, 100 * s, 12 * s), Justification::centredLeft, false);
    g.drawText (String::fromUTF8 ("ÉCOUTE"), Rectangle<float> (196 * s, 494 * s, 100 * s, 10 * s), Justification::centredLeft, false);
    g.drawText ("SORTIE", Rectangle<float> (780 * s, 386 * s, 100 * s, 12 * s), Justification::centredLeft, false);
    g.setColour (col::label);
    g.setFont (font (0, 6.6f * s));
    g.drawText (String::fromUTF8 ("Clic droit sur un potard : saisir la valeur. Écoutes ignorées à l'export hors temps réel"),
                Rectangle<float> (430 * s, 386 * s, 320 * s, 12 * s), Justification::centredRight, false);
    // écart à la cible de sonie (rappel)
    {
        const auto& tg = LmixProcessor::targets()[(size_t) jlimit (0, (int) LmixProcessor::targets().size() - 1, proc.targetIdx.load())];
        const double I = meters.integrated;
        if (I > -199)
        {
            g.setFont (font (2, 6.6f * s).withExtraKerningFactor (0.2f));
            g.setColour (col::dim);
            g.drawText (String::fromUTF8 ("ÉCART CIBLE  ") + dbStr (I - tg.lufs), Rectangle<float> (780 * s, 492 * s, 160 * s, 10 * s), Justification::centredLeft, false);
        }
    }
}

void MasterMixEditor::mouseMove (const MouseEvent&) {}

void MasterMixEditor::mouseDown (const MouseEvent& e)
{
    if (fullScreen != nullptr) { leaveFullScreen(); return; }
    const auto p = e.position;
    if (powerRect().contains (p)) { if (e.mods.isPopupMenu()) showParamMidiMenu (mp ("power"), "Power"); else toggleParam ("power"); return; }
    if (pill().contains (p) && ! e.mods.isPopupMenu())
    {
        statusTime = -10.0;                                    // la ligne d'état ne bloque pas les clics
        if (pillPrev().contains (p)) { prevNextPreset (-1); return; }
        if (pillNext().contains (p)) { prevNextPreset (1); return; }
        PopupMenu m; m.setLookAndFeel (&menuLnf);
        MmMenu::addHeader (m, fonts, MmMenu::icoPreset, col::accent, "Presets", proc.presetName);
        m.addItem (1, String::fromUTF8 ("Neutre (tout remettre à zéro)"));
        m.addSeparator();
        m.addItem (900, "Save Preset...");
        m.addItem (901, "Load Preset...");
        m.showMenuAsync (NineHandsWindow::centredOn (m, menuLnf, localAreaToGlobal (pill().toNearestInt())), [this, alive = Component::SafePointer<Component> (this)] (int r)
        {
            if (alive == nullptr) return;
            if (r == 1) { proc.pushHistory (String::fromUTF8 ("Avant « Neutre »")); proc.loadFactoryPreset (0); }
            else if (r == 900) savePreset();
            else if (r == 901) loadPreset();
            repaint();
        });
        return;
    }
    if (e.mods.isPopupMenu()) showMainMenu();
}

void MasterMixEditor::prevNextPreset (int dir)
{
    // presets enregistrés à côté du dernier fichier utilisé
    auto dirF = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Nine Hands DSP").getChildFile ("MasterMix Presets");
    auto files = dirF.findChildFiles (File::findFiles, false, "*.mmxpreset");
    if (files.isEmpty()) { showStatus (String::fromUTF8 ("AUCUN PRESET ENREGISTRÉ")); return; }
    files.sort();
    int cur = -1;
    for (int i = 0; i < files.size(); ++i) if (files[i].getFileNameWithoutExtension() == proc.presetName) cur = i;
    const int n = files.size();
    loadPresetFile (files[cur < 0 ? (dir > 0 ? 0 : n - 1) : (cur + dir + n) % n]);
}

void MasterMixEditor::loadPresetFile (const File& f)
{
    if (auto xml = parseXML (f))
    {
        proc.pushHistory (String::fromUTF8 ("Avant chargement d'un preset"));
        proc.loadFullTree (ValueTree::fromXml (*xml), true);
        proc.presetName = f.getFileNameWithoutExtension(); proc.presetDirty = false;
    }
    repaint();
}

void MasterMixEditor::savePreset()
{
    auto dirF = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Nine Hands DSP").getChildFile ("MasterMix Presets");
    dirF.createDirectory();
    chooser = std::make_unique<FileChooser> ("Save MasterMix preset", dirF.getChildFile (proc.presetName + ".mmxpreset"), "*.mmxpreset");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting, [this] (const FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == File()) return;
        f = NineHandsSettings::withExtension (f, "mmxpreset");
        if (auto xml = proc.saveFullTree().createXml()) xml->writeTo (f);
        proc.presetName = f.getFileNameWithoutExtension(); proc.presetDirty = false;
        repaint();
    });
}

void MasterMixEditor::loadPreset()
{
    auto dirF = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Nine Hands DSP").getChildFile ("MasterMix Presets");
    chooser = std::make_unique<FileChooser> ("Load MasterMix preset", dirF, "*.mmxpreset");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f.existsAsFile()) loadPresetFile (f);
    });
}

void MasterMixEditor::loadReference()
{
    chooser = std::make_unique<FileChooser> ("Load a reference track", File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.existsAsFile()) return;
        String err;
        if (proc.loadReference (f, err)) { proc.setParam ("mon_ref", 1.0f); showStatus (String::fromUTF8 ("RÉFÉRENCE : ") + f.getFileNameWithoutExtension().toUpperCase()); }
        else showStatus (String::fromUTF8 ("RÉFÉRENCE ILLISIBLE"));
    });
}

void MasterMixEditor::showStatus (const String& s) { status = s; statusTime = nowS(); }
PopupMenu::Options MasterMixEditor::menuAt() const { return PopupMenu::Options().withMousePosition(); }

void MasterMixEditor::showParamMidiMenu (RangedAudioParameter* p, const String& title, Component* knob)
{
    if (p == nullptr) return;
    const int pi = proc.paramIndexOf (p->paramID);
    const int steps = p->getNumSteps();
    const bool typed = knob != nullptr && ! (steps > 1 && steps < 40);      // un sélecteur à crans ne se saisit pas
    if (pi < 0 && ! typed) return;            // réglage interne d'un moteur : pas de MIDI Learn
    const int cc = pi >= 0 ? proc.ccForParam (pi) : -1;
    PopupMenu m; m.setLookAndFeel (&menuLnf);
    MmMenu::addHeader (m, fonts, MmMenu::icoMidi, col::accent, title, pi < 0 ? p->getCurrentValueAsText() : cc >= 0 ? "CC " + String (cc) : String ("No MIDI"));
    if (typed) m.addItem (4, "Enter Value...");
    if (typed) m.addItem (5, "Reset To Default");
    if (pi >= 0)
    {
        if (typed) m.addSeparator();
        m.addItem (1, "MIDI Learn");
        m.addItem (2, "Clear MIDI", cc >= 0);
        if (proc.learnParam.load() >= 0) m.addItem (3, "Cancel MIDI Learn");
    }
    Component::SafePointer<Component> sk (knob);
    m.showMenuAsync (menuAt(), [this, pi, p, sk, alive = Component::SafePointer<Component> (this)] (int r)
    {
        if (alive == nullptr) return;
        if (r == 1) { proc.learnParam = pi; }
        else if (r == 2) proc.clearMidiFor (pi);
        else if (r == 3) proc.learnParam = -1;
        else if (r == 4 && sk != nullptr) beginValueEntry (p, getLocalArea (sk.getComponent(), sk->getLocalBounds()));
        else if (r == 5) { p->beginChangeGesture(); p->setValueNotifyingHost (p->getDefaultValue()); p->endChangeGesture(); }
    });
}

// Saisie d'une valeur au clavier, à la place du potard : Entrée valide, Échap ou un clic ailleurs annule.
void MasterMixEditor::beginValueEntry (RangedAudioParameter* p, Rectangle<int> knobArea)
{
    if (p == nullptr) return;
    const float s = sc();
    valueBox = std::make_unique<TextEditor>();
    auto& t = *valueBox;
    t.setFont (font (3, 11.0f * s));
    t.setJustification (Justification::centred);
    t.setColour (TextEditor::backgroundColourId, Colour (0xff0b0e12));
    t.setColour (TextEditor::textColourId, Colours::white);
    t.setColour (TextEditor::highlightColourId, col::accent.withAlpha (0.45f));
    t.setColour (TextEditor::outlineColourId, col::accent);
    t.setColour (TextEditor::focusedOutlineColourId, col::accent);
    t.setColour (CaretComponent::caretColourId, Colours::white);
    t.setPopupMenuEnabled (false);
    t.setSelectAllWhenFocused (true);
    t.setText (p->getCurrentValueAsText(), false);
    const int w = roundToInt (76.0f * s), h = roundToInt (19.0f * s);
    t.setBounds (Rectangle<int> (w, h).withCentre (knobArea.getCentre()).constrainedWithin (getLocalBounds()));
    addAndMakeVisible (t);
    t.grabKeyboardFocus();
    Component::SafePointer<MasterMixEditor> self (this);
    auto close = [self] { MessageManager::callAsync ([self] { if (self != nullptr) self->valueBox.reset(); }); };
    t.onEscapeKey = close;
    t.onFocusLost = close;
    t.onReturnKey = [self, p, close]
    {
        if (self == nullptr || self->valueBox == nullptr) return;
        const String txt = self->valueBox->getText().trim().replaceCharacter (',', '.');
        if (txt.containsAnyOf ("0123456789"))
        {
            const float v = jlimit (0.0f, 1.0f, p->getValueForText (txt));
            p->beginChangeGesture(); p->setValueNotifyingHost (v); p->endChangeGesture();
        }
        close();
    };
}

void MasterMixEditor::showChoiceMenu (RangedAudioParameter* p, const String& title, Colour c)
{
    if (p == nullptr) return;
    PopupMenu m; m.setLookAndFeel (&menuLnf);
    MmMenu::addHeader (m, fonts, MmMenu::icoSlope, c, title, p->getCurrentValueAsText());
    const int n = jmax (2, p->getNumSteps());
    const int cur = (int) std::round (p->getValue() * (float) (n - 1));
    for (int i = 0; i < n; ++i) m.addItem (1 + i, p->getText ((float) i / (float) (n - 1), 40), true, i == cur);
    m.showMenuAsync (menuAt(), [p, n] (int r) { if (r >= 1) p->setValueNotifyingHost ((float) (r - 1) / (float) (n - 1)); });
}

void MasterMixEditor::showMainMenu()
{
    PopupMenu m; m.setLookAndFeel (&menuLnf);
    MmMenu::addHeader (m, fonts, MmMenu::icoAnalyzer, col::accent, "MasterMix", "Mastering Suite");
    PopupMenu pres, midi, size, gl, q, ref;
    pres.addItem (1, String::fromUTF8 ("Neutre (reset)"));
    pres.addSeparator();
    pres.addItem (90, "Save Preset...");
    pres.addItem (91, "Load Preset...");
    {
        // qualité de la phase linéaire : la latence est celle du moteur, à la fréquence d'échantillonnage du projet
        static const char* qn[qmix::numLinearQualities] = { "Low", "Medium", "High", "Very High", "Maximum" };
        const double rate = jmax (1.0, proc.currentRate.load());
        for (int i = 0; i < qmix::numLinearQualities; ++i)
            q.addItem (100 + i, String (qn[i]) + " (latency " + String (roundToInt (500.0 * qmix::linearLength (i, rate) / rate)) + " ms)", true, proc.eq.lpQuality.load() == i);
    }
    ref.addItem (110, "Load Reference...");
    ref.addItem (111, "Clear Reference", proc.hasReference());
    midi.addItem (160, "Right-click a knob or button to learn", false, false);
    if (proc.learnParam.load() >= 0) midi.addItem (161, "Cancel MIDI Learn");
    midi.addItem (162, "Clear All MIDI");
    for (int i = 0; i < 4; ++i) gl.addItem (180 + i, String ((i + 1) * 25) + " %", true, proc.glowIdx.load() == i);
    m.addSubMenu ("Presets", pres);
    m.addSubMenu ("Linear Phase Quality", q);
    m.addSubMenu ("Reference", ref);
    m.addItem (143, "Reset Loudness Meters");
    {
        PopupMenu hist;
        hist.addItem (150, String::fromUTF8 ("Annuler : ") + (proc.history.empty() ? String::fromUTF8 ("rien") : proc.undoLabel()), ! proc.history.empty());
        hist.addSeparator();
        for (int i = (int) proc.history.size(); --i >= 0;)
            hist.addItem (400 + i, proc.history[(size_t) i].when.toString (false, true, true, true) + "  " + proc.history[(size_t) i].label);
        if (proc.history.empty()) hist.addItem (151, String::fromUTF8 ("Aucun état mémorisé"), false, false);
        hist.addSeparator();
        hist.addItem (152, String::fromUTF8 ("Mémoriser l'état actuel"));
        m.addSubMenu (String::fromUTF8 ("Historique des réglages"), hist);
    }
    m.addSeparator();
    m.addSubMenu ("MIDI", midi);
    if (fsChild) m.addItem (95, "Exit Full Screen");
    else { m.addSubMenu ("Plugin Size", sizeKeeper.menu()); m.addItem (95, "Full Screen"); }
    m.addSubMenu ("Glow Intensity", gl);
    m.showMenuAsync (menuAt(), [this, alive = Component::SafePointer<Component> (this)] (int r)
    {
        if (alive == nullptr) return;
        if (r == 1) proc.loadFactoryPreset (0);
        else if (r == 90) savePreset();
        else if (r == 91) loadPreset();
        else if (r >= 100 && r < 100 + qmix::numLinearQualities) proc.eq.lpQuality = r - 100;
        else if (r == 110) loadReference();
        else if (r == 111) proc.clearReference();
        else if (r == 143) proc.resetMeters = true;
        else if (r == 150) { const auto l = proc.undoLabel(); if (proc.undo()) showStatus (String::fromUTF8 ("ANNULÉ : ") + l.toUpperCase()); }
        else if (r == 152) { proc.pushHistory (String::fromUTF8 ("Mémorisé à la main")); showStatus (String::fromUTF8 ("ÉTAT MÉMORISÉ")); }
        else if (r >= 400 && r < 400 + (int) proc.history.size()) { proc.restoreHistory (r - 400); showStatus (String::fromUTF8 ("RETOUR À UN ÉTAT ANTÉRIEUR")); }
        else if (r == 161) proc.learnParam = -1;
        else if (r == 162) for (auto& x : proc.ccMap) x = -1;
        else if (r == 95) { if (fsChild) leaveFullScreen(); else enterFullScreen(); return; }
        else if (! fsChild && sizeKeeper.handle (r)) {}
        else if (r >= 180 && r < 184) proc.glowIdx = r - 180;
        repaint();
    });
}

// ------------------------------------------------------------------ anti-gel v2
void MasterMixEditor::useSoftwareRenderer()
{
    auto* peer = getPeer();
    if ((void*) peer != lastPeer) { lastPeer = (void*) peer; repaint(); }
    lastRendererCheck = nowS();
   #if JUCE_WINDOWS
    if (peer != nullptr)
    {
        int sw = peer->getAvailableRenderingEngines().indexOf ("Software Renderer");
        if (sw < 0) sw = 0;
        if (peer->getCurrentRenderingEngine() != sw) peer->setCurrentRenderingEngine (sw);
    }
   #endif
}

void MasterMixEditor::trackHostWindow()
{
    if (fsChild) return;
    hostLock.setLimits (kW, kH, kMaxW, kMaxH);
    hostLock.track (*this);
}

void MasterMixEditor::parentHierarchyChanged() { useSoftwareRenderer(); trackHostWindow(); }
void MasterMixEditor::visibilityChanged()      { useSoftwareRenderer(); if (isShowing()) repaint(); }

void MasterMixEditor::askRepaint (Rectangle<int> r)
{
    if (pendingSince <= 0.0) pendingSince = nowS();
    repaint (r);
}

// ------------------------------------------------------------------ 30 Hz
void MasterMixEditor::timerCallback()
{
    const double t = nowS();
    if ((void*) getPeer() != lastPeer || t - lastRendererCheck > 1.0) { useSoftwareRenderer(); trackHostWindow(); }
    if (! fsChild) sizeKeeper.tick();
    if (fullScreen != nullptr) return;       // l'interface plein écran lit seule les mesures : celle-ci attend
    if (pendingSince > 0.0 && t - pendingSince > 1.5 && isShowing()) { lastPeer = nullptr; useSoftwareRenderer(); repaint(); pendingSince = 0.0; }

    // historique, goniomètre, niveaux
    {
        MasterMixProcessor::HistPoint tmp[512];
        int n;
        while ((n = proc.pullHistory (tmp, 512)) > 0)
            for (int i = 0; i < n; ++i) { ring[(size_t) ringPos] = tmp[i]; ringPos = (ringPos + 1) % kRing; }
        std::pair<float, float> sp[1024];
        while ((n = proc.pullScope (sp, 1024)) > 0)
            for (int i = 0; i < n; ++i) { scope[(size_t) scopePos] = sp[i]; scopePos = (scopePos + 1) % (int) scope.size(); }
        for (int c = 0; c < 2; ++c)
        {
            lvIn[c] = jmax (nhTakeLevel (proc.inPeak[c]), lvIn[c] * 0.82f);
            lvOut[c] = jmax (nhTakeLevel (proc.outPeak[c]), lvOut[c] * 0.82f);
        }
    }

    // changements de réglages -> ligne d'état
    auto& params = proc.getParameters();
    bool facade = false;
    const String nhStatus0 = status; const double nhStatusT0 = statusTime; const bool nhDirty0 = proc.presetDirty.load(); int nhChanged = 0;
    const int serial = proc.presetSerial.load(); const bool presetLoaded = serial != lastPresetSerial; lastPresetSerial = serial;
    for (int i = 0; i < params.size() && i < (int) lastVals.size(); ++i)
    {
        const float v = params[i]->getValue();
        if (std::abs (v - lastVals[(size_t) i]) > 1.0e-5f)
        {
            lastVals[(size_t) i] = v; ++nhChanged;
            auto* rp = dynamic_cast<RangedAudioParameter*> (params[i]);
            if (rp == nullptr) continue;
            String txt = rp->getName (40).toUpperCase() + "  ";
            if (dynamic_cast<AudioParameterBool*> (rp) != nullptr) txt << (v > 0.5f ? "ON" : "OFF");
            else txt << rp->getCurrentValueAsText() << (rp->getLabel().isNotEmpty() ? " " + rp->getLabel() : String());
            if (rp->paramID == "power") txt = v > 0.5f ? "MASTERMIX ON" : "MASTERMIX BYPASS";
            showStatus (txt);
            if (! rp->paramID.startsWith ("mon_") && rp->paramID != "power") proc.presetDirty = true;
            facade = true;
        }
    }
    if (nhChanged > 2 || presetLoaded)   // changement de preset (flèches, menu, A / B, MIDI) : le nom du preset, pas un réglage, ni étoile « modifié »
    {
        proc.presetDirty = nhDirty0;
        if (nowS () - nhStatusT0 < 0.15) { status = nhStatus0; statusTime = nhStatusT0; }   // message voulu juste avant (A / B…)
        else statusTime = -10.0;
    }
    if (proc.glowIdx.load() != lastGlow) { lastGlow = proc.glowIdx.load(); facade = true; }
    if (proc.latencyNow.load() != lastLatency) { lastLatency = proc.latencyNow.load(); facade = true; }
    if (proc.selectedModule.load() != lastSelected) selectModule (proc.selectedModule.load());
    if (facade) { askRepaint (getLocalBounds()); chain.repaint(); }

    const int lp = proc.learnParam.load();
    if (lp >= 0) showStatus ("MIDI LEARN  " + proc.getParameters()[lp]->getName (40));
    const int ll = proc.lastLearnedCc.exchange (-1);
    if (ll >= 0) { const int pi = proc.ccMap[ll].load(); if (pi >= 0) showStatus ("CC " + String (ll) + "  " + proc.getParameters()[pi]->getName (40)); }

    const float na = t - statusTime < 2.5 && status.isNotEmpty() ? 1.0f : 0.0f;       // ligne d'état sans fondu ; ensuite le nom revient, jamais d'écran vide
    if (std::abs (na - statusAlpha) > 0.001f || (na > 0.0f && status != lastStatusDrawn)) { statusAlpha = na; lastStatusDrawn = status; askRepaint (pill().expanded (4).toNearestInt()); }
    const bool pw = proc.pv ("power") > 0.5f;
    const float pg = pw ? jmin (1.0f, powerGlow + 0.45f) : jmax (0.0f, powerGlow - 0.28f);
    if (std::abs (pg - powerGlow) > 0.001f) { powerGlow = pg; askRepaint (powerRect().expanded (powerRect().getWidth()).toNearestInt()); }

    // macro « Glue » : opto (peak reduction) ou Vari-Mu (seuil)
    {
        auto* want = mp (proc.pv ("comp_type") > 0.5f ? "vmu_thresh" : "comp_peak");
        if (macros[2]->param != want) { macros[2]->attach (want); macros[2]->bipolar = false; }
    }

    chain.tick();
    meters.tick();
    if (auto* pg2 = pageFor (proc.selectedModule.load())) pg2->tick();
    for (auto& k : macros) k->tick();
    inKnob.tick(); ceilKnob.tick();
    pills.update();
    for (auto& c : chips) { const bool on = c->isOn ? c->isOn() : false; if (on != c->lastOn || c->textFn) c->repaint(); }
}

String MasterMixEditor::moduleName (int m) const
{
    static const char* n[MasterMixProcessor::numModules] = { "Entrée", "Console", "EQ", "Compression", "Multibande", "Stéréo", "Bande", "Limiteur", "Sortie" };
    return String::fromUTF8 (n[jlimit (0, (int) MasterMixProcessor::numModules - 1, m)]);
}

//==============================================================================
//  Rapport PDF et sauvegarde du mastering
//==============================================================================
void MasterMixEditor::saveReportPdf()
{
    auto dir = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Nine Hands DSP").getChildFile ("MasterMix Rapports");
    dir.createDirectory();
    const String title = proc.reportTitle();
    const auto def = dir.getChildFile (File::createLegalFileName (title + " - " + Time::getCurrentTime().formatted ("%d-%m-%Y %Hh%M")) + ".pdf");
    chooser = std::make_unique<FileChooser> (String::fromUTF8 ("Enregistrer le rapport de séance"), def, "*.pdf");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting, [this, title] (const FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == File()) return;
        f = NineHandsSettings::withExtension (f, "pdf");
        const auto pdf = proc.buildReportPdf (title);
        if (f.replaceWithData (pdf.getData(), pdf.getSize())) showStatus (String::fromUTF8 ("RAPPORT ENREGISTRÉ : ") + f.getFileName().toUpperCase());
        else showStatus (String::fromUTF8 ("IMPOSSIBLE D'ÉCRIRE LE RAPPORT"));
    });
}

void MasterMixEditor::loadMasterPdf()
{
    auto dir = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Nine Hands DSP").getChildFile ("MasterMix Rapports");
    chooser = std::make_unique<FileChooser> (String::fromUTF8 ("Charger un master MasterMix (PDF)"), dir, "*.pdf");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f.existsAsFile()) openLoadDialog (f);
    });
}

bool MasterMixEditor::isInterestedInFileDrag (const StringArray& files)
{
    return files.size() == 1 && File (files[0]).hasFileExtension ("pdf");
}

void MasterMixEditor::filesDropped (const StringArray& files, int, int)
{
    if (! files.isEmpty()) openLoadDialog (File (files[0]));
}

namespace
{
    // choix de ce qui est remis : tout, ou une sélection de modules et d'éléments
    class LoadDialog : public Component
    {
    public:
        LoadDialog (MasterMixEditor& e, ValueTree s, String name) : ed (e), save (std::move (s)), fileName (std::move (name))
        {
            for (int i = 0; i < MasterMixProcessor::kNumLoadGroups; ++i) { checked[i] = available (i); }
        }
        bool available (int i) const
        {
            if (i == 9) return save.getChildWithName ("OTHER").isValid();
            if (i == 10) return File (save.getProperty ("reference").toString()).existsAsFile();
            if (i == 11) return save.getProperty ("album").toString().isNotEmpty();
            return true;
        }
        Rectangle<float> panel() const { const float s = ed.sc(); return Rectangle<float> (420 * s, 300 * s).withCentre (getLocalBounds().toFloat().getCentre()); }
        Rectangle<float> box (int i) const
        {
            const auto p = panel(); const float s = ed.sc();
            return { p.getX() + (20 + (i / 6) * 192) * s, p.getY() + (74 + (i % 6) * 26) * s, 184 * s, 22 * s };
        }
        Rectangle<float> button (int k) const { const auto p = panel(); const float s = ed.sc(); return { p.getX() + (20 + k * 130) * s, p.getBottom() - 42 * s, 120 * s, 26 * s }; }

        void paint (Graphics& g) override
        {
            const float s = ed.sc();
            g.fillAll (Colours::black.withAlpha (0.55f));
            const auto p = panel();
            g.setColour (Colour (0xff12161c)); g.fillRoundedRectangle (p, 10 * s);
            g.setColour (MmUi::col::accent.withAlpha (0.6f)); g.drawRoundedRectangle (p.reduced (0.5f), 10 * s, 1.2f);
            g.setColour (MmUi::col::text); g.setFont (ed.font (2, 13 * s));
            g.drawText (String::fromUTF8 ("Charger un master"), p.withHeight (34 * s).reduced (20 * s, 0).translated (0, 10 * s), Justification::centredLeft, false);
            g.setColour (MmUi::col::dim); g.setFont (ed.font (0, 8.4f * s));
            const String ver = save.getProperty ("version").toString();
            g.drawText (fileName + (ver.isNotEmpty() ? String::fromUTF8 ("   ·   MasterMix ") + ver : String()), p.withHeight (14 * s).reduced (20 * s, 0).translated (0, 42 * s), Justification::centredLeft, true);
            for (int i = 0; i < MasterMixProcessor::kNumLoadGroups; ++i)
            {
                const auto b = box (i);
                const bool av = available (i);
                const auto cb = Rectangle<float> (12 * s, 12 * s).withCentre ({ b.getX() + 8 * s, b.getCentreY() });
                g.setColour (av && checked[i] ? MmUi::col::accent : Colour (0xff2a313b)); g.fillRoundedRectangle (cb, 3 * s);
                if (av && checked[i])
                {
                    Path t; t.startNewSubPath (cb.getX() + 2.8f * s, cb.getCentreY()); t.lineTo (cb.getX() + 5.2f * s, cb.getBottom() - 3 * s); t.lineTo (cb.getRight() - 2.5f * s, cb.getY() + 3 * s);
                    g.setColour (Colours::white); g.strokePath (t, PathStrokeType (1.6f * s, PathStrokeType::curved, PathStrokeType::rounded));
                }
                g.setColour (av ? MmUi::col::text : MmUi::col::label); g.setFont (ed.font (1, 9 * s));
                String n = String::fromUTF8 (MasterMixProcessor::loadGroupName (i));
                if (i == 10 && ! av) n += String::fromUTF8 (" (fichier introuvable)");
                if (i == 9 && ! av) n += String::fromUTF8 (" (un seul réglage)");
                g.drawText (n, b.withTrimmedLeft (20 * s), Justification::centredLeft, true);
            }
            const char* bt[3] = { "Tout remettre", "Remettre la sélection", "Annuler" };
            for (int k = 0; k < 3; ++k) MmUi::paintChip (g, button (k), String::fromUTF8 (bt[k]), k == 0, s, ed.font (1, 8.6f * s), ed.glow(), MmUi::col::accent);
        }
        void mouseDown (const MouseEvent& e) override
        {
            for (int i = 0; i < MasterMixProcessor::kNumLoadGroups; ++i)
                if (box (i).contains (e.position) && available (i)) { checked[i] = ! checked[i]; repaint(); return; }
            int mask = 0;
            for (int i = 0; i < MasterMixProcessor::kNumLoadGroups; ++i) if (checked[i] && available (i)) mask |= 1 << i;
            if (button (0).contains (e.position)) { int all = 0; for (int i = 0; i < MasterMixProcessor::kNumLoadGroups; ++i) if (available (i)) all |= 1 << i; done (all); return; }
            if (button (1).contains (e.position)) { if (mask != 0) done (mask); return; }
            if (button (2).contains (e.position) || ! panel().contains (e.position)) { close(); return; }
        }
    private:
        void done (int mask)
        {
            ed.proc.applySave (save, mask, fileName);
            ed.showStatus (String::fromUTF8 ("MASTER CHARGÉ : ") + fileName.toUpperCase());
            close();
        }
        void close()
        {
            auto* edp = &ed;
            MessageManager::callAsync ([edp, sp = Component::SafePointer<MasterMixEditor> (&ed)] { if (sp != nullptr) { sp->loadDialog.reset(); sp->repaint(); } });
        }
        MasterMixEditor& ed;
        ValueTree save;
        String fileName;
        bool checked[MasterMixProcessor::kNumLoadGroups] {};
    };
}

namespace
{
    // informations de la fiche de master, à remplir avant l'enregistrement du PDF
    class InfoDialog : public Component
    {
    public:
        explicit InfoDialog (MasterMixEditor& e) : ed (e)
        {
            auto& i = ed.proc.info;
            const String num = "MM-" + Time::getCurrentTime().formatted ("%Y%m%d-%H%M");
            const String val[kN] = { num, ed.proc.reportTitle(), i.artist, ed.proc.albumName == String::fromUTF8 ("Album") ? String() : ed.proc.albumName,
                                     i.label, i.engineer.isNotEmpty() ? i.engineer : MasterMixProcessor::savedEngineer() };
            for (int k = 0; k < kN; ++k)
            {
                auto& t = field[k];
                t.setText (val[k], false);
                t.setColour (TextEditor::backgroundColourId, Colour (0xff1b2029));
                t.setColour (TextEditor::outlineColourId, Colour (0xff2a313b));
                t.setColour (TextEditor::focusedOutlineColourId, MmUi::col::accent);
                t.setColour (TextEditor::textColourId, MmUi::col::text);
                t.setColour (TextEditor::highlightColourId, MmUi::col::accent.withAlpha (0.35f));
                t.setColour (CaretComponent::caretColourId, MmUi::col::accent);
                t.setTextToShowWhenEmpty (String::fromUTF8 (hint[k]), MmUi::col::label);
                t.onReturnKey = [this] { done(); };
                t.onEscapeKey = [this] { close(); };
                addAndMakeVisible (t);
            }
        }
        Rectangle<float> panel() const { const float s = ed.sc(); return Rectangle<float> (460 * s, 352 * s).withCentre (getLocalBounds().toFloat().getCentre()); }
        Rectangle<float> row (int k) const
        {
            const auto p = panel(); const float s = ed.sc();
            return { p.getX() + 20 * s, p.getY() + (76 + k * 38) * s, p.getWidth() - 40 * s, 30 * s };
        }
        Rectangle<float> button (int k) const { const auto p = panel(); const float s = ed.sc(); return { p.getRight() - (20 + (2 - k) * 150 - 10) * s, p.getBottom() - 42 * s, 140 * s, 26 * s }; }
        void resized() override
        {
            const float s = ed.sc();
            for (int k = 0; k < kN; ++k)
            {
                field[k].setBounds (row (k).withTrimmedLeft (150 * s).toNearestInt());
                field[k].setFont (ed.font (1, 10.5f * s));
                field[k].setIndents ((int) (8 * s), (int) (8 * s));
                field[k].applyFontToAllText (ed.font (1, 10.5f * s));
            }
        }
        void paint (Graphics& g) override
        {
            const float s = ed.sc();
            g.fillAll (Colours::black.withAlpha (0.55f));
            const auto p = panel();
            g.setColour (Colour (0xff12161c)); g.fillRoundedRectangle (p, 10 * s);
            g.setColour (MmUi::col::accent.withAlpha (0.6f)); g.drawRoundedRectangle (p.reduced (0.5f), 10 * s, 1.2f);
            g.setColour (MmUi::col::text); g.setFont (ed.font (2, 13 * s));
            g.drawText (String::fromUTF8 ("Fiche de master"), p.withHeight (34 * s).reduced (20 * s, 0).translated (0, 10 * s), Justification::centredLeft, false);
            g.setColour (MmUi::col::dim); g.setFont (ed.font (0, 8.4f * s));
            g.drawText (String::fromUTF8 ("Ces informations figurent sur la fiche PDF. Le nom de l'ingénieur est gardé pour les prochaines fiches."),
                        p.withHeight (14 * s).reduced (20 * s, 0).translated (0, 42 * s), Justification::centredLeft, true);
            for (int k = 0; k < kN; ++k)
            {
                g.setColour (MmUi::col::label); g.setFont (ed.font (1, 8.6f * s));
                g.drawText (String::fromUTF8 (label[k]).toUpperCase(), row (k).withWidth (140 * s), Justification::centredLeft, false);
            }
            MmUi::paintChip (g, button (0), String::fromUTF8 ("Annuler"), false, s, ed.font (1, 8.6f * s), ed.glow(), MmUi::col::accent);
            MmUi::paintChip (g, button (1), String::fromUTF8 ("Enregistrer le PDF…"), true, s, ed.font (1, 8.6f * s), ed.glow(), MmUi::col::accent);
        }
        void mouseDown (const MouseEvent& e) override
        {
            if (button (1).contains (e.position)) { done(); return; }
            if (button (0).contains (e.position) || ! panel().contains (e.position)) close();
        }
    private:
        static constexpr int kN = 6;
        static constexpr const char* label[kN] = { "N° de fiche", "Titre", "Artiste", "Album", "Label", "Ingénieur de mastering" };
        static constexpr const char* hint[kN]  = { "", "Titre du morceau", "Nom de l'artiste ou du groupe", "Album, EP ou single", "Label ou autoproduction", "Votre nom" };
        void done()
        {
            auto& i = ed.proc.info;
            i.number = field[0].getText().trim(); i.title = field[1].getText().trim(); i.artist = field[2].getText().trim();
            i.album = field[3].getText().trim(); i.label = field[4].getText().trim(); i.engineer = field[5].getText().trim();
            if (i.engineer.isNotEmpty()) MasterMixProcessor::setSavedEngineer (i.engineer);
            auto* edp = &ed;
            MessageManager::callAsync ([edp, sp = Component::SafePointer<MasterMixEditor> (&ed)] { if (sp != nullptr) { sp->loadDialog.reset(); sp->repaint(); edp->saveReportPdf(); } });
        }
        void close()
        {
            MessageManager::callAsync ([sp = Component::SafePointer<MasterMixEditor> (&ed)] { if (sp != nullptr) { sp->loadDialog.reset(); sp->repaint(); } });
        }
        MasterMixEditor& ed;
        TextEditor field[kN];
    };
}

void MasterMixEditor::openInfoDialog()
{
    loadDialog = std::make_unique<InfoDialog> (*this);
    addAndMakeVisible (*loadDialog);
    loadDialog->setBounds (getLocalBounds());
    loadDialog->toFront (true);
}

void MasterMixEditor::openLoadDialog (const File& pdf)
{
    String err;
    const auto save = MasterMixProcessor::readSaveFromPdf (pdf, err);
    if (! save.isValid()) { showStatus (err.toUpperCase()); return; }
    loadDialog = std::make_unique<LoadDialog> (*this, save, pdf.getFileNameWithoutExtension());
    addAndMakeVisible (*loadDialog);
    loadDialog->setBounds (getLocalBounds());
    loadDialog->toFront (true);
}
