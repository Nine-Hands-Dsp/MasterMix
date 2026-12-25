#pragma once
// PreMix 1.1.3 : mesure et ballistique du VU-mètre
//  - LevelTap : le thread audio ajoute l'énergie de chaque bloc à un total (jamais remis à zéro) ;
//    l'interface lit les totaux et en déduit la moyenne quadratique exacte sur l'intervalle entre deux images,
//    quelle que soit la taille des blocs (plus de lecture trop haute avec des petits buffers).
//  - VuNeedle : aiguille de VU normalisée (IEC 60268-17) : système du second ordre sur la tension,
//    99 % de la déviation en 300 ms, dépassement ~1,5 %, intégré par pas de 1 ms sur le temps réel écoulé.
#include <atomic>
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace pmvu
{
struct LevelTap
{
    std::atomic<double>  energy  { 0.0 };   // somme des carrés (moyenne des canaux)
    std::atomic<int64_t> samples { 0 };
    // thread audio uniquement (un seul écrivain)
    void add (double sumSquares, int n) noexcept
    {
        energy.store (energy.load (std::memory_order_relaxed) + sumSquares, std::memory_order_relaxed);
        samples.store (samples.load (std::memory_order_relaxed) + n, std::memory_order_release);
    }
};

// lecteur côté interface : moyenne quadratique depuis la lecture précédente
struct LevelReader
{
    int64_t lastN = 0; double lastE = 0.0, rms = 0.0, idle = 0.0;
    void sync (const LevelTap& t) noexcept { lastN = t.samples.load (std::memory_order_acquire); lastE = t.energy.load (std::memory_order_relaxed); }
    // renvoie la valeur efficace ; garde la dernière valeur quelques images sans audio, puis 0 (lecture arrêtée)
    double read (const LevelTap& t, double dt) noexcept
    {
        const int64_t n = t.samples.load (std::memory_order_acquire);
        const double  e = t.energy.load (std::memory_order_relaxed);
        if (n > lastN)
        {
            rms = std::sqrt (std::max (0.0, e - lastE) / (double) (n - lastN));
            idle = 0.0;
        }
        else if ((idle += dt) > 0.165) rms = 0.0;
        lastN = n; lastE = e;
        return rms;
    }
};

struct VuNeedle
{
    static constexpr double zeta = 0.80, wn = 13.1;          // 99 % en 300 ms, dépassement 1,5 %
    static constexpr double ref  = 0.125892541 / 1.41421356;   // 0 VU = sinus à -18 dBFS (valeur efficace 0,0890)
    double p = 0.0, v = 0.0;                                  // position (tension relative à 0 VU) et vitesse
    void step (double rms, double dt) noexcept
    {
        const double target = rms / ref;
        dt = std::clamp (dt, 0.0, 0.1);                       // après un gel de l'interface : pas de saut violent
        const int k = std::max (1, (int) std::ceil (dt / 0.001));
        const double h = dt / k;
        for (int i = 0; i < k; ++i)
        {
            const double a = wn * wn * (target - p) - 2.0 * zeta * wn * v;
            v += a * h; p += v * h;
        }
        if (p < 0.0) { p = 0.0; if (v < 0.0) v = 0.0; }        // butée gauche
        if (p > 2.5) { p = 2.5; if (v > 0.0) v = 0.0; }        // butée droite (+8 VU)
    }
    float vu() const noexcept { return (float) (20.0 * std::log10 (std::max (p, 1.0e-3))); }   // -60 VU au repos
};
}
