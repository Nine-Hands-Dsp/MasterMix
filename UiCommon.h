#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginEditor.h"

// Dessin commun de l'interface de MasterMix (thème Graphite de la série QMix / LMix)
namespace MmUi
{
    using namespace juce;

    inline double nowS() { return Time::getMillisecondCounterHiRes() * 0.001; }
    inline String dbStr (double d) { return (d > 0.0049 ? "+" : "") + String (d, std::abs (d) < 10.0 ? 1 : 1) + " dB"; }
    inline String hzStr (double f) { return f >= 1000.0 ? String (f / 1000.0, f >= 10000.0 ? 1 : 2) + " kHz" : String ((int) std::round (f)) + " Hz"; }

    // lumière d'ambiance de la façade : source sur la diagonale haut gauche (45°)
    inline void paintFacade (Graphics& g, Rectangle<float> r)
    {
        g.setColour (col::bg); g.fillRect (r);
        const float d = r.getWidth() + r.getHeight();
        ColourGradient lit (Colours::white.withAlpha (0.045f), r.getX(), r.getY(), Colours::black.withAlpha (0.12f), r.getX() + d * 0.5f, r.getY() + d * 0.5f, false);
        g.setGradientFill (lit); g.fillRect (r);
        const float c = d * 0.36f;
        ColourGradient sat (Colours::transparentWhite, r.getX() + c * 0.5f - d * 0.08f, r.getY() + c * 0.5f - d * 0.08f,
                            Colours::transparentWhite, r.getX() + c * 0.5f + d * 0.08f, r.getY() + c * 0.5f + d * 0.08f, false);
        sat.addColour (0.5, Colours::white.withAlpha (0.03f));
        g.setGradientFill (sat); g.fillRect (r);
    }

    inline void paintPanel (Graphics& g, Rectangle<float> r, float s, Colour top = col::panelTop, Colour bottom = col::panelBottom)
    {
        g.setColour (Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.translated (1.5f * s, 2.0f * s), 7.0f * s);
        ColourGradient bg (top, r.getX(), r.getY(), bottom, r.getRight(), r.getBottom(), false);
        g.setGradientFill (bg);
        g.fillRoundedRectangle (r, 7.0f * s);
        g.setColour (col::panelBorder);
        g.drawRoundedRectangle (r.reduced (0.5f), 7.0f * s, 1.0f);
        g.setColour (Colours::white.withAlpha (0.04f));
        g.drawLine (r.getX() + 8 * s, r.getY() + 1.0f, r.getRight() - 8 * s, r.getY() + 1.0f, 1.0f);
    }

    inline void paintChip (Graphics& g, Rectangle<float> r, const String& t, bool on, float s, const Font& f, float glow, Colour accent)
    {
        g.setColour (col::segBg);
        g.fillRoundedRectangle (r, 4.0f * s);
        if (on)
        {
            g.setColour (accent.withAlpha (0.12f * glow)); g.fillRoundedRectangle (r.expanded (2.0f * s), 5.5f * s);
            g.setColour (col::segBg.interpolatedWith (accent, 0.16f)); g.fillRoundedRectangle (r, 4.0f * s);
        }
        g.setColour (on ? accent : col::segBorder);
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f * s, 1.0f);
        g.setColour (on ? Colours::white : Colour (0xffc3cad3));
        g.setFont (f);
        g.drawFittedText (t, r.toNearestInt(), Justification::centred, 1, 0.75f);
    }

    inline Path dashed (const Path& p, float dash, float gap, float thickness)
    {
        Path out; const float d[2] = { dash, gap };
        PathStrokeType (thickness).createDashedStroke (out, p, d, 2);
        return out;
    }

    // goniomètre (vectorscope) : M vers le haut, S horizontal
    inline void paintScope (Graphics& g, Rectangle<float> r, const std::vector<std::pair<float, float>>& pts, int pos, float s, Colour c, float alpha)
    {
        g.setColour (col::screen); g.fillRoundedRectangle (r, 5.0f * s);
        g.setColour (col::panelBorder); g.drawRoundedRectangle (r.reduced (0.5f), 5.0f * s, 1.0f);
        const auto ct = r.getCentre(); const float R = r.getWidth() * 0.46f;
        g.setColour (col::grid);
        g.drawLine (ct.x, r.getY() + 4 * s, ct.x, r.getBottom() - 4 * s, 1.0f);
        g.drawLine (r.getX() + 4 * s, ct.y, r.getRight() - 4 * s, ct.y, 1.0f);
        g.drawLine (ct.x - R * 0.7f, ct.y - R * 0.7f, ct.x + R * 0.7f, ct.y + R * 0.7f, 1.0f);
        g.drawLine (ct.x + R * 0.7f, ct.y - R * 0.7f, ct.x - R * 0.7f, ct.y + R * 0.7f, 1.0f);
        float mx = 1e-4f;
        for (auto& p : pts) mx = jmax (mx, std::abs (p.first), std::abs (p.second));
        const float k = R / jmax (0.25f, mx);
        const int n = (int) pts.size();
        const float dotR = jmax (0.6f, 0.75f * s);
        for (int i = 0; i < n; ++i)
        {
            const auto& p = pts[(size_t) ((pos + i) % n)];
            const float m = (p.first + p.second) * 0.7071f, sd = (p.first - p.second) * 0.7071f;
            const float x = ct.x - sd * k, y = ct.y - m * k;
            if (! r.reduced (2 * s).contains (x, y)) continue;
            g.setColour (c.withAlpha (alpha * (0.25f + 0.75f * (float) i / (float) n)));
            g.fillRect (x - dotR * 0.5f, y - dotR * 0.5f, dotR, dotR);
        }
        g.setFont (Font (FontOptions (8.0f * s)));
        g.setColour (col::label);
        g.drawText ("M", Rectangle<float> (ct.x + 3 * s, r.getY() + 2 * s, 10 * s, 9 * s), Justification::centredLeft, false);
        g.drawText ("L", Rectangle<float> (r.getX() + 4 * s, r.getY() + 2 * s, 10 * s, 9 * s), Justification::centredLeft, false);
        g.drawText ("R", Rectangle<float> (r.getRight() - 12 * s, r.getY() + 2 * s, 10 * s, 9 * s), Justification::centredLeft, false);
    }
}
