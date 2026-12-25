#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include "EqMath.h"

//==============================================================================
//  Canaux de QMix : du mono au 9.1.6
//  Les canaux sont rangés en groupes : une paire gauche / droite, ou un canal seul (Center, LFE).
//  Une bande agit sur les groupes choisis par son réglage Speakers. Son emplacement (Left, Right, Mid, Side)
//  s'applique à chaque paire ; un canal seul compte comme du Mid.
//==============================================================================
namespace qmix
{
    constexpr int kMaxChannels = 16;

    enum SpeakerBits : unsigned
    {
        spkFront = 1u, spkCenter = 2u, spkLfe = 4u, spkSide = 8u, spkRear = 16u, spkWide = 32u, spkTopFront = 64u, spkTopMiddle = 128u, spkTopRear = 256u,
        spkOther = 512u, spkSurround = 1024u, spkFrontCenter = 2048u, spkCenterSurround = 4096u, spkAll = 8191u
    };

    struct ChannelGroup { int a = 0, b = -1; unsigned speaker = spkFront; bool pair() const { return b >= 0; } };

    struct ChannelLayout
    {
        ChannelGroup g[kMaxChannels];
        int groups = 1, channels = 2;
        unsigned present = spkFront;

        void setStereo (int n) { groups = 1; channels = n; g[0] = { 0, n > 1 ? 1 : -1, spkFront }; present = spkFront; }

        void set (const juce::AudioChannelSet& s)
        {
            using A = juce::AudioChannelSet;
            const int n = std::min (kMaxChannels, s.size());
            if (n <= 2 || s.isDiscreteLayout())
            {
                setStereo (std::max (1, n));
                for (int c = 2; c < n; c += 2) g[groups++] = { c, c + 1 < n ? c + 1 : -1, spkOther };        // canaux sans nom : par paires
                channels = std::max (1, n); if (n > 2) present |= spkOther;
                return;
            }
            static const struct { A::ChannelType l, r; unsigned bit; } pairs[] = {
                { A::left, A::right, spkFront }, { A::leftCentre, A::rightCentre, spkFrontCenter }, { A::wideLeft, A::wideRight, spkWide },
                { A::leftSurround, A::rightSurround, spkSurround }, { A::leftSurroundSide, A::rightSurroundSide, spkSide }, { A::leftSurroundRear, A::rightSurroundRear, spkRear },
                { A::topFrontLeft, A::topFrontRight, spkTopFront }, { A::topSideLeft, A::topSideRight, spkTopMiddle }, { A::topRearLeft, A::topRearRight, spkTopRear } };
            bool done[kMaxChannels] = {};
            groups = 0; channels = n; present = 0;
            auto put = [&] (int a, int b, unsigned bit) { g[groups++] = { a, b, bit }; done[a] = true; if (b >= 0) done[b] = true; present |= bit; };
            for (const auto& p : pairs)
            {
                const int l = s.getChannelIndexForType (p.l), r = s.getChannelIndexForType (p.r);
                if (l >= 0 && r >= 0 && l < n && r < n) put (l, r, p.bit);
            }
            for (int c = 0; c < n; ++c)
                if (! done[c])
                {
                    const auto t = s.getTypeOfChannel (c);
                    put (c, -1, t == A::centre ? spkCenter : (t == A::LFE || t == A::LFE2) ? spkLfe : t == A::centreSurround || t == A::surround ? spkCenterSurround
                                : t == A::topFrontCentre ? spkTopFront : t == A::topMiddle ? spkTopMiddle : t == A::topRearCentre ? spkTopRear : spkOther);
                }
        }
    };

    //------------------------------------------------------------------ réglage Speakers d'une bande
    struct SpeakerChoice { const char* name; const char* brief; unsigned mask; };
    constexpr int kNumSpeakerChoices = 15;
    inline const SpeakerChoice& speakerChoice (int i)
    {
        static const SpeakerChoice c[kNumSpeakerChoices] = {
            { "All Speakers", "ALL", spkAll }, { "All (excl. LFE)", "NO LFE", spkAll & ~spkLfe }, { "LFE", "LFE", spkLfe }, { "Center", "C", spkCenter },
            { "L/R (Front)", "L/R", spkFront }, { "Lc/Rc (Front Center)", "LC/RC", spkFrontCenter }, { "Lss/Rss (Surround Side)", "LSS/RSS", spkSide },
            { "Ls/Rs (Surround)", "LS/RS", spkSurround }, { "Lsr/Rsr (Surround Rear)", "LSR/RSR", spkRear }, { "Cs or S (Center Surround)", "CS", spkCenterSurround },
            { "Lts/Rts (Top Surround)", "LTS/RTS", spkTopMiddle }, { "L/C/R (Front + Center)", "L/C/R", spkFront | spkCenter }, { "Lw/Rw (Wide)", "LW/RW", spkWide },
            { "Ltf/Rtf (Top Surround Front)", "LTF/RTF", spkTopFront }, { "Ltr/Rtr (Top Surround Rear)", "LTR/RTR", spkTopRear } };
        return c[std::clamp (i, 0, kNumSpeakerChoices - 1)];
    }
    inline unsigned speakerMask (int i) { return speakerChoice (i).mask; }

    // la bande agit-elle sur ce groupe ? Un canal seul compte comme du Mid (sauf sur une piste mono, où l'emplacement ne compte pas)
    inline bool actsOn (const ChannelGroup& g, unsigned speakers, int place)
    {
        if (! (g.speaker & speakers)) return false;
        return g.pair() || g.speaker == spkFront || place == stereo || place == mid;
    }
}
