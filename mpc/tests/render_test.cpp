// Offline: every preset through the engine; stability, level and CPU report; optional demo WAVs.
#include "../src/core/SbxImport.h"
#include "../src/core/Engine.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
static void wav (const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    FILE* f = std::fopen (path.c_str(), "wb"); if (! f) return;
    const uint32_t n = (uint32_t) L.size(), data = n * 4, riff = 36 + data, br = sr * 4, fl = 16; const uint16_t ch = 2, bits = 16, fmt = 1, ba = 4;
    std::fwrite ("RIFF", 1, 4, f); std::fwrite (&riff, 4, 1, f); std::fwrite ("WAVEfmt ", 1, 8, f); std::fwrite (&fl, 4, 1, f); std::fwrite (&fmt, 2, 1, f);
    std::fwrite (&ch, 2, 1, f); std::fwrite (&sr, 4, 1, f); std::fwrite (&br, 4, 1, f); std::fwrite (&ba, 2, 1, f); std::fwrite (&bits, 2, 1, f);
    std::fwrite ("data", 1, 4, f); std::fwrite (&data, 4, 1, f);
    for (uint32_t i = 0; i < n; ++i) { int16_t a = (int16_t) std::clamp (L[i] * 32767.0f, -32767.0f, 32767.0f), b = (int16_t) std::clamp (R[i] * 32767.0f, -32767.0f, 32767.0f); std::fwrite (&a, 2, 1, f); std::fwrite (&b, 2, 1, f); }
    std::fclose (f);
}
int main (int argc, char** argv)
{
    const int sr = 44100, len = sr * 4;
    // test loop at 120 bpm: kick + hat + a saw chord
    std::vector<float> inL (len), inR (len);
    std::mt19937 rng (1); std::uniform_real_distribution<float> u (-1, 1);
    for (int i = 0; i < len; ++i)
    {
        const double t = (double) i / sr, beat = t * 2.0, fb = beat - std::floor (beat);
        const double kick = std::sin (2 * M_PI * (50 + 120 * std::exp (-fb * 30)) * fb * 0.5) * std::exp (-fb * 8) * 0.6;
        const double h8 = beat * 2 - std::floor (beat * 2);
        const double hat = u (rng) * std::exp (-h8 * 40) * 0.15;
        double chord = 0; for (double f : { 220.0, 277.18, 329.63 }) chord += (2 * std::fmod (t * f, 1.0) - 1) * 0.08;
        inL[i] = (float) (kick + hat + chord); inR[i] = (float) (kick + hat * 0.8 + chord);
    }
    std::string demoDir = argc > 2 && std::string (argv[1]) == "--demo" ? argv[2] : "";
    int first = demoDir.empty() ? 1 : 3;
    int ok = 0, skipped = 0, hot = 0, silent = 0, bad = 0; double worst = 0; std::string worstName;
    double total = 0;
    for (int a = first; a < argc; ++a)
    {
        std::ifstream f (argv[a], std::ios::binary);
        std::vector<uint8_t> d ((std::istreambuf_iterator<char> (f)), {});
        ct::Model m;
        if (! ct::importShaperBox (d.data(), d.size(), m, argv[a]).empty()) { ++skipped; continue; }
        ct::Engine e; e.prepare (sr); e.setModel (&m);
        std::vector<float> L (inL), R (inR);
        auto t0 = std::chrono::steady_clock::now();
        for (int p = 0; p < len; p += 256)
        {
            const int n = std::min (256, len - p);
            e.setClock (true, p / (double) sr * 2.0, 120.0);
            e.process (&L[p], &R[p], n);
        }
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        total += ms;
        float peak = 0; double rms = 0; bool nan = false;
        for (int i = 0; i < len; ++i) { if (! std::isfinite (L[i]) || ! std::isfinite (R[i])) nan = true; peak = std::max (peak, std::max (std::fabs (L[i]), std::fabs (R[i]))); rms += 0.5 * (L[i] * L[i] + R[i] * R[i]); }
        rms = std::sqrt (rms / len);
        if (nan) { ++bad; std::printf ("NAN %s\n", argv[a]); continue; }
        if (peak > 4.0f) { ++hot; if (hot < 15) std::printf ("HOT %.1f %s\n", peak, argv[a]); }
        if (rms < 1e-4) { ++silent; if (silent < 12) std::printf ("SILENT %s\n", argv[a]); }
        if (ms > worst) { worst = ms; worstName = argv[a]; }
        ++ok;
        if (! demoDir.empty())
        {
            std::string n = argv[a]; n = n.substr (n.find_last_of ('/') + 1); n = n.substr (0, n.find_last_of ('.'));
            wav (demoDir + "/" + n + ".wav", L, R, sr);
        }
    }
    std::printf ("ok %d skipped %d nan %d hot %d silent %d | avg cpu %.2f%% worst %.2f%% (%s)\n", ok, skipped, bad, hot, silent,
                 ok ? total / ok / 40.0 : 0.0, worst / 40.0, worstName.c_str());
    if (! demoDir.empty()) wav (demoDir + "/_dry_input.wav", inL, inR, sr);
}
