#pragma once
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>
#include "DynModel.h"
#include "LinearEngine.h"

//==============================================================================
//  Dynamique spectrale de QMix
//
//  Une bande spectrale n'agit pas d'un bloc : son étendue est découpée en petites zones, et seules celles qui dépassent
//  le seuil bougent. À chaque pas du moteur Linear Phase :
//  - transformée de Fourier (fenêtre de Hann) du signal de détection, le canal le plus fort l'emporte raie par raie ;
//  - niveau pondéré par la forme de la bande, pente de +3 dB par octave (Tilt), lecture du plus fort dans chaque zone ;
//  - dépassement au-dessus du seuil, borné par la plage ; le gain (en amplitude) de chaque zone suit avec l'attaque et le retour ;
//  - Dynamics Auto : le seuil suit la zone la plus forte de la bande (retour très lent).
//  Le gain de chaque raie est ensuite 1 + forme (gain - 1), ou son inverse pour une hausse, appliqué par le filtre à phase linéaire.
//==============================================================================
namespace qmix
{
    inline bool hasSpectral (int type) { return hasGain (type); }

    class SpectralBand
    {
    public:
        static constexpr double kLowest = 3.3, kHigh = 24000.0;

        struct Settings
        {
            int type = bell; double freq = 1000, q = 1, slope = 12, range = 0;       // plage signée (dB)
            double density = 0.5; bool tilt = true, autoThresh = false; double thresh = -20;
            double attack = 0.5, release = 0.5;
            double gain = 0;                                                          // gain fixe de la bande : la forme de l'action en dépend
        };

        // un exemplaire par bande ; N : longueur du filtre à phase linéaire
        void prepare (double rate, int filterLength, int maxChannels)
        {
            fs = rate; N = filterLength; H = linearHop (rate); M = std::min (2048 * linearRateFactor (rate), N / 4);
            fft = std::make_unique<juce::dsp::FFT> ((int) std::round (std::log2 ((double) M)));
            win.resize ((size_t) M); for (int i = 0; i < M; ++i) win[(size_t) i] = (float) ((1.0 - std::cos (2.0 * kPi * i / M)) * 2.0 / M);     // sinus d'amplitude 1 -> 1
            input.assign ((size_t) maxChannels, std::vector<float> ((size_t) (M + H), 0.0f));
            buf.assign ((size_t) M * 2, 0.0f); power.assign ((size_t) M / 2 + 1, 0.0f); 
            shape.assign ((size_t) N / 2 + 1, 0.0f); curve.assign ((size_t) N / 2 + 1, 1.0f); zoneOf.assign ((size_t) N / 2 + 1, -1); mag.assign ((size_t) N / 2 + 1, 1.0); still = mag;
            zones.assign (kMaxZones, {}); kernel.assign ((size_t) (M / 2 + 1) * 4 + kMaxZones * 6, 0.0f);
            histLen = N / H / 2 + 6; hist.assign ((size_t) histLen * kMaxZones, 0.0f); level.assign (kMaxZones, 0.0f);
            built = {}; built.freq = -1; reset();
        }
        void reset()
        {
            for (auto& v : input) std::fill (v.begin(), v.end(), 0.0f);
            for (auto& z : zones) z.gain = 0.0;
            std::fill (hist.begin(), hist.end(), 0.0f); std::fill (level.begin(), level.end(), -200.0f); loudest = -200.0f; peak = 0.0; fill = 0; histPos = 0; hops = 0; quiet = 0; primed = false;
        }
        bool active() const { return primed; }

        // signal de détection : au plus le reste du pas en cours
        void push (const double* const* x, int channels, int n)
        {
            count = std::min (channels, (int) input.size());
            for (int c = 0; c < count; ++c) for (int i = 0; i < n; ++i) input[(size_t) c][(size_t) (M + fill + i)] = (float) x[c][i];
            fill += n; primed = true;
        }

        // fin d'un pas : nouvelle action de chaque zone
        void analyse (const Settings& s)
        {
            fill = 0;
            if (s.type != built.type || s.freq != built.freq || s.q != built.q || s.slope != built.slope || s.range != built.range || s.density != built.density || s.tilt != built.tilt || s.gain != built.gain) build (s);
            auto c = [this] (double ms) { return ms <= 0.0 ? 1.0 : 1.0 - std::exp (-1000.0 * H / (ms * fs)); };
            const double cA = c (attackMs (s.attack, centre)), cR = c (releaseMs (s.release, centre)), cM = c (4369.0);

            // fenêtres de Hann à moitié recouvertes ; le lissage, lui, avance à chaque pas
            if (++hops % (M / (2 * H)) == 0) listen();
            const double R = std::abs (s.range);
            double t = s.thresh;
            if (s.autoThresh)
            {
                const double u = std::pow (10.0, loudest / 20.0);
                if (u > peak) peak = u; else peak += (u - peak) * cM;
                t = 20.0 * std::log10 (std::max (peak, kAutoFloor)) - R;
            }
            else peak = 0.0;
            // gain de chaque zone, en écart d'amplitude : 10^(-r / 20) - 1
            for (int z = 0; z < numZones; ++z)
            {
                auto& q = zones[(size_t) z];
                const double r = std::clamp ((double) level[(size_t) z] - t, 0.0, R);
                const double goal = r > 0.0 ? std::pow (10.0, -r / 20.0) - 1.0 : 0.0;
                q.gain += (goal - q.gain) * (goal < q.gain ? cA : cR);
                if (q.gain > -1.0e-5) q.gain = 0.0;
            }
            for (int ch = 0; ch < count; ++ch) { auto& v = input[(size_t) ch]; std::copy (v.begin() + H, v.end(), v.begin()); }
            histPos = (histPos + 1) % histLen;
            float* now = hist.data() + (size_t) histPos * kMaxZones;
            bool any = false;
            for (int z = 0; z < kMaxZones; ++z) { now[z] = z < numZones ? (float) zones[(size_t) z].gain : 0.0f; any = any || now[z] < 0.0f; }
            quiet = any ? 0 : std::min (quiet + 1, histLen + 1);
        }

        static constexpr int kMaxZones = 128;

    private:
        // niveau de chaque zone sur les M derniers échantillons
        void listen()
        {
            std::fill (power.begin(), power.end(), 0.0f);
            for (int ch = 0; ch < count; ++ch)
            {
                juce::FloatVectorOperations::multiply (buf.data(), input[(size_t) ch].data() + H, win.data(), M);
                std::fill (buf.begin() + M, buf.end(), 0.0f);
                fft->performRealOnlyForwardTransform (buf.data(), true);
                for (int k = 0; k <= M / 2; ++k) power[(size_t) k] = std::max (power[(size_t) k], buf[(size_t) (2 * k)] * buf[(size_t) (2 * k)] + buf[(size_t) (2 * k + 1)] * buf[(size_t) (2 * k + 1)]);
            }
            loudest = -200.0f;
            for (int z = 0; z < numZones; ++z)
            {
                const auto& q = zones[(size_t) z];
                float p = 0.0f; const float* w = kernel.data() + q.at;
                for (int k = q.first; k <= q.end; ++k) p = std::max (p, power[(size_t) k] * w[k - q.first]);
                level[(size_t) z] = p > 1.0e-16f ? 10.0f * std::log10 (p) + q.tilt : -200.0f;
                loudest = std::max (loudest, level[(size_t) z]);
            }
        }

    public:
        // gain de chaque raie du filtre, avec l'action de l'instant où ce filtre servira ; faux : aucune action
        bool makeCurve (double mix)
        {
            const int ago = N / H / 2 - M / (2 * H);
            if (quiet > histLen) { deepest = 0.0f; std::fill (shown, shown + kMaxZones, 1.0f); return false; }
            const float* from = hist.data() + (size_t) ((histPos - ago + 2 * histLen) % histLen) * kMaxZones;
            float a[kMaxZones], most = 0.0f;
            for (int z = 0; z < numZones; ++z)
            {
                a[z] = mix == 1.0 ? from[z] : (float) (std::pow (1.0 + from[z], mix) - 1.0);
                most = std::min (most, a[z]); shown[z] = built.range < 0.0 ? 1.0f + a[z] : 1.0f / (1.0f + a[z]);
            }
            const bool lower = built.range < 0.0;                                        // une hausse est l'inverse exact de la baisse
            deepest = (lower ? 20.0f : -20.0f) * std::log10 (std::max (1.0e-3f, 1.0f + most));
            if (most == 0.0f) return false;
            for (int k = 0; k <= N / 2; ++k)
            {
                const int z = zoneOf[(size_t) k]; const float d = shape[(size_t) k];
                const float v = z < 0 ? 1.0f : 1.0f + std::abs (d) * a[z];
                curve[(size_t) k] = (d >= 0.0f) == lower ? v : 1.0f / v;
            }
            return true;
        }
        // zones vues par l'interface : gain (amplitude) de chacune, bornes de la bande ; renvoie leur nombre
        int copyZones (std::atomic<float>* gain, float& low, float& high) const
        {
            for (int z = 0; z < numZones; ++z) gain[z].store (shown[z], std::memory_order_relaxed);
            low = (float) lowEdge; high = (float) highEdge;
            return numZones;
        }
        const float* data() const { return curve.data(); }
        float deepestAction() const { return deepest; }

        // temps d'attaque et de retour (ms) : position du réglage (0..1) ; plus longs quand la bande est dans le grave
        static double slower (double centre)                      { return 1.0 - 0.2118 * std::log (centre / 1000.0); }
        static double attackMs (double v, double centre)          { return 110.0 * slower (centre) * v * v * v; }
        static double releaseMs (double v, double centre)
        {
            static const double x[5] = { 0.0, 0.25, 0.5, 0.75, 1.0 }, y[5] = { 43.0, 107.0, 280.0, 511.0, 945.0 };
            return slower (centre) * monoInterp (x, y, 5, v);
        }

        // étendue où la bande peut agir : celle de la dynamique pour une cloche, élargie du côté libre pour un plateau
        static DynSpan reachOf (int type, double hz, double q, double slope)
        {
            auto s = dynSpan (type, hz, q);
            if (type == bell)
            {
                const double steep = std::exp (0.02 * std::clamp ((slope - 12.0) / 36.0, 0.0, 1.0));
                s.low /= steep; s.high = std::min (s.high * steep, kHigh); return s;
            }
            const double side = std::exp (std::asinh (0.70710678 * std::pow (std::clamp (q, 0.025, 40.0), -kShelfQExp)));
            s.low = type == highShelf ? std::max (kLowest, hz / side) : kLowest;
            s.high = type == lowShelf ? std::min (kHigh, hz * side) : kHigh;
            if (s.high < s.low) s.high = s.low;
            return s;
        }
        // nombre de zones : leur largeur (en octaves) baisse avec la densité, et quand la bande est dans l'aigu ; 128 au plus
        static int zoneCount (int type, const DynSpan& s, double density)
        {
            const double low = type == bell || type == highShelf ? s.low : 3.03, d = std::clamp (density, 0.0, 1.0);
            const double x = std::log (std::sqrt (low * s.high) / 20.0) / std::log (1000.0);                  // 0 à 20 Hz, 1 à 20 kHz
            const double width = 0.310850 - 0.301012 * x - d * (0.233616 - 0.226411 * x);
            return std::clamp ((int) (std::log2 (std::max (1.0, s.high / low)) / std::max (width, 1.0e-3)), 1, kMaxZones);
        }

    private:
        static constexpr double kAutoFloor = 1.0e-3;
        struct Zone { int first = 0, end = -1, at = 0; float tilt = 0.0f; double gain = 0; };
        std::unique_ptr<juce::dsp::FFT> fft;
        double fs = 48000.0, peak = 0.0, centre = 1000.0;
        int N = 8192, H = 512, M = 2048, count = 0, hops = 0, fill = 0, numZones = 0, histLen = 14, histPos = 0, quiet = 0;
        float deepest = 0.0f, loudest = -200.0f, shown[kMaxZones] = {};
        double lowEdge = 20.0, highEdge = 20000.0;
        bool primed = false;
        std::vector<float> win, buf, power, shape, curve, kernel, hist, level;
        std::vector<std::vector<float>> input;
        std::vector<int> zoneOf;
        std::vector<double> mag, still;
        std::vector<Zone> zones;
        Settings built;

        // forme de la bande : ce que sa plage ajoute à son gain fixe, rapporté à la plage ; signé pour les tilts
        void bandShape (const Settings& s, double df, float* d, int n)
        {
            for (auto* v : { &mag, &still }) std::fill (v->begin(), v->begin() + n, 1.0);
            multiplyAnalogMag (designAnalog (s.type, s.freq, std::clamp (s.gain + s.range, -30.0, 30.0), s.q, s.slope), df, mag.data(), n);
            multiplyAnalogMag (designAnalog (s.type, s.freq, s.gain, s.q, s.slope), df, still.data(), n);
            const double inv = std::abs (s.range) > 1.0e-6 ? 20.0 / s.range : 0.0;
            for (int k = 0; k < n; ++k) d[k] = (float) std::clamp (inv * std::log10 (std::max (1.0e-9, mag[(size_t) k] / std::max (1.0e-9, still[(size_t) k]))), -1.0, 1.0);
        }

        void build (const Settings& s)
        {
            const auto span = reachOf (s.type, s.freq, s.q, s.slope);
            const int count0 = numZones;
            centre = std::sqrt (span.low * span.high);
            lowEdge = span.low; highEdge = span.high;
            const double width = std::log (span.high / span.low);
            numZones = zoneCount (s.type, span, s.density);
            const double zone = width / numZones;
            if (numZones != count0) for (auto& z : zones) z.gain = 0.0;
            const double bin = fs / M, df = fs / N, ref = centre;
            bandShape (s, df, shape.data(), N / 2 + 1);
            int at = 0;
            constexpr double flat = 0.39, reach = 1.6;                                    // zone lue : plate au centre, bords en cosinus
            for (int z = 0; z < numZones; ++z)
            {
                auto& q = zones[(size_t) z];
                const double e = span.low * std::exp (zone * z), c = e * std::exp (0.5 * zone);
                const double h1 = reach * zone, h0 = flat * zone;
                q.first = std::max (1, (int) (c * std::exp (-h1) / bin)); q.end = std::min (M / 2, (int) (c * std::exp (h1) / bin) + 1);
                q.at = at; q.tilt = s.tilt ? (float) (3.0 * std::log2 (e / ref)) : 0.0f;
                q.end = std::min (q.end, q.first + (int) kernel.size() - at - 1);              // jamais atteint : garde-fou
                const double d = shape[(size_t) std::clamp ((int) std::ceil (e / df), 0, N / 2)];       // poids de la zone : la forme de la bande à sa première raie
                for (int k = q.first; k <= q.end; ++k)
                {
                    const double u = std::clamp ((std::abs (std::log (k * bin / c)) - h0) / (h1 - h0), 0.0, 1.0), w = std::cos (0.5 * kPi * u);
                    kernel[(size_t) at++] = (float) (w * w * d * d);
                }
            }
            for (int k = 0; k <= N / 2; ++k)
            {
                const double f = k * df;
                zoneOf[(size_t) k] = f <= span.low || f >= span.high ? -1 : std::min (numZones - 1, (int) (std::log (f / span.low) / zone));
            }
            built = s;
        }
    };
}
