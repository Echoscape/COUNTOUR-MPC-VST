// Contour DSP building blocks (all original ECHOSCAPE code).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ct {

constexpr float kPi = 3.14159265358979f;
inline float dbToGain (float db) { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) { return 20.0f * std::log10 (std::max (g, 1e-9f)); }
inline float flush (float x) { return std::fabs (x) < 1e-18f ? 0.0f : x; }
inline float normToHz (float n) { return 20.0f * std::pow (1000.0f, std::clamp (n, 0.0f, 1.0f)); }
inline float softClip (float x) { if (x > 3.0f) return 1.0f; if (x < -3.0f) return -1.0f; const float x2 = x * x; return x * (27.0f + x2) / (27.0f + 9.0f * x2); }

struct Rng
{
    uint32_t s = 22222;
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (int32_t) s * (1.0f / 2147483648.0f); }   // -1..1
    float uni() { return 0.5f * (next() + 1.0f); }
};

// Topology-preserving SVF, safe to modulate every sample
struct Svf
{
    float ic1 = 0, ic2 = 0, g = 0.1f, k = 1.4f, a1 = 0, a2 = 0, a3 = 0;
    void set (float hz, float q, float sr)
    {
        hz = std::clamp (hz, 10.0f, sr * 0.49f);
        g = std::tan (kPi * hz / sr); k = 1.0f / std::max (0.05f, q);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void reset() { ic1 = ic2 = 0; }
    // returns lp; bp/hp via refs
    float tick (float v0, float& bp, float& hp)
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = flush (2.0f * v1 - ic1); ic2 = flush (2.0f * v2 - ic2);
        bp = v1; hp = v0 - k * v1 - v2;
        return v2;
    }
};

struct OnePole
{
    float z = 0, a = 0.5f;
    void setHz (float hz, float sr) { a = 1.0f - std::exp (-2.0f * kPi * std::clamp (hz, 1.0f, sr * 0.49f) / sr); }
    float lp (float x) { z = flush (z + a * (x - z)); return z; }
    float hp (float x) { return x - lp (x); }
};

// Linkwitz-Riley 4th order (two cascaded Butterworth SVF stages)
struct LR4
{
    Svf l1, l2, h1, h2;
    void set (float hz, float sr) { for (Svf* s : { &l1, &l2, &h1, &h2 }) s->set (hz, 0.70710678f, sr); }
    void split (float x, float& lo, float& hi)
    {
        float bp, hp;
        lo = l2.tick (l1.tick (x, bp, hp), bp, hp);
        float b2, h; h1.tick (x, b2, h); float h3; h2.tick (h, b2, h3);
        hi = h3;
    }
};

struct Ring
{
    std::vector<float> b; size_t mask = 0, w = 0;
    void alloc (size_t pow2) { b.assign (pow2, 0.0f); mask = pow2 - 1; w = 0; }
    void clear() { std::fill (b.begin(), b.end(), 0.0f); }
    void push (float x) { b[w] = x; w = (w + 1) & mask; }
    // delay in samples (>= 1)
    float read (float d) const
    {
        d = std::clamp (d, 1.0f, (float) (mask - 4));
        const float pos = (float) w - d;
        const float fl = std::floor (pos);
        const float t = pos - fl;
        const size_t i0 = (size_t) ((long long) fl & (long long) mask);
        const size_t im = (i0 - 1) & mask, i1 = (i0 + 1) & mask, i2 = (i0 + 2) & mask;
        const float y0 = b[im], y1 = b[i0], y2 = b[i1], y3 = b[i2];   // 4-point Hermite
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }
};

// Envelope follower used by sections and Dynamics
struct Follower
{
    float env = 0, atk = 0.01f, rel = 0.001f, hold = 0; int holdLeft = 0, holdN = 0;
    void set (float atkMs, float relMs, float holdMs, float sr)
    {
        atk = 1.0f - std::exp (-1.0f / (std::max (0.05f, atkMs) * 0.001f * sr));
        rel = 1.0f - std::exp (-1.0f / (std::max (1.0f, relMs) * 0.001f * sr));
        holdN = (int) (holdMs * 0.001f * sr);
    }
    float tick (float x)
    {
        x = std::fabs (x);
        if (x > env) { env += atk * (x - env); holdLeft = holdN; }
        else if (holdLeft > 0) --holdLeft;
        else env += rel * (x - env);
        env = flush (env);
        return env;
    }
};

// 8-line feedback delay network reverb with character presets
struct Fdn
{
    static constexpr int N = 8;
    Ring line[N]; Ring pre; float len[N] {}; float fb = 0.8f; OnePole damp[N]; float sr = 44100;
    Svf apL[2], apR[2]; float wet = 0, width = 1;
    void prepare (float s)
    {
        sr = s;
        for (auto& l : line) l.alloc (1 << 15);
        pre.alloc (1 << 15);
    }
    void clear() { for (auto& l : line) l.clear(); pre.clear(); }
    void set (int kind, float decaySec, float size, float bright, float w, float preMs)
    {
        static const float base[N] = { 0.0297f, 0.0371f, 0.0411f, 0.0437f, 0.0533f, 0.0617f, 0.0673f, 0.0773f };
        float scale = 1.0f, br = bright;
        switch (kind)
        {
            case 2: scale = 1.6f; br = std::min (1.0f, bright + 0.2f); break;   // epic
            case 3: scale = 0.7f; break;                                        // special
            case 4: scale = 0.35f; br = std::min (1.0f, bright + 0.3f); break;  // spring / mechanical
            case 5: scale = 0.45f; decaySec = std::min (decaySec, 1.2f); break; // room
            default: break;
        }
        scale *= 0.5f + size;
        for (int i = 0; i < N; ++i) len[i] = std::clamp (base[i] * scale * sr, 64.0f, 32000.0f);
        const float avg = 0.053f * scale;
        fb = std::pow (10.0f, -3.0f * avg / std::max (0.1f, decaySec));
        fb = std::min (fb, 0.985f);
        for (auto& d : damp) d.setHz (1500.0f + 16000.0f * br * br, sr);
        width = w;
        preD = std::clamp (preMs * 0.001f * sr, 1.0f, 30000.0f);
    }
    float preD = 1;
    void tick (float inL, float inR, float& oL, float& oR)
    {
        pre.push (0.5f * (inL + inR));
        const float x = pre.read (preD);
        float o[N];
        for (int i = 0; i < N; ++i) o[i] = line[i].read (len[i]);
        float sum = 0; for (float v : o) sum += v;
        sum *= 2.0f / N;
        for (int i = 0; i < N; ++i)
        {
            const float v = damp[i].lp ((o[i] - sum) * fb) + (i & 1 ? x : -x) * 0.35f;
            line[i].push (flush (v));
        }
        const float l = o[0] + o[2] + o[4] + o[6], r = o[1] + o[3] + o[5] + o[7];
        const float m = 0.5f * (l + r), s = 0.5f * (l - r) * width;
        oL = (m + s) * 0.5f; oR = (m - s) * 0.5f;
    }
};

} // namespace ct
