// Contour data model: 16 module slots x 3 bands x up to 4 curve sections, mirroring the layout of
// ShaperBox 3 state so its presets load 1:1. Also Contour's own compact binary save format.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ct {

enum ModuleId { mTime, mCrush, mFilter, mPan, mReverb, mVolume, mDelay, mWidth, mNoise, mDrive, mDynamics, mLiquid,
                mScope, mShift, mLimiter, mPitch, kModules };

constexpr int kBands = 3, kSections = 4, kScalars = 12, kMaxPoints = 256;

struct Point { float x, y; uint8_t f; };     // x 0..1 (one cycle), y -1..1, f = segment shape (1 smooth, 2 hold, 3 linear)

struct Lfo
{
    std::vector<Point> pts { { 0.0f, 1.0f, 3 } };
    int length = 15;              // ShaperBox length index (15 = 1 bar)
    float speed = 0.5f;
    int timing = 0;               // 0 synced, 1 free (Hz)
    int trigger = 0;              // 0 free-running, 1 retrigger, 2 one-shot
    int trigSource = 0;           // 0 audio, 1 MIDI
    float smoothing = 0.0f, oneShotEnd = 0.9844f;
};

struct EnvF
{
    bool active = false; int mode = 0, depth = 0;
    float threshold = 0, amount = 0.5f, attack = 0.1f, hold = 0, release = 0.2f, knee = 0, offset = 0.5f, makeup = 0;
    bool autoRelease = true, autoMakeup = false;
    float hp = 0, lp = 1;
};

struct Section { Lfo lfo; EnvF env; };

struct Band
{
    float mix = 1.0f;
    std::array<Section, kSections> sec;
    std::array<float, kScalars> p {};    // module-specific scalars, see the k* indices below
};

struct Module
{
    bool on = false;
    float lowX = 0.0f, highX = 1.0f;     // normalised crossover (0 = no low band, 1 = no high band)
    int lowSlope = 0, highSlope = 0;
    std::array<Band, kBands> band;
    float userMix = 1.0f;                // Contour's per-module mix macro
};

// scalar indices per module
enum { tMaxDelay = 0, tStepMode };
enum { cDither = 0, cJitter, cDamp, cDcOffset, cTreble };
enum { fType = 0, fDrive, fStereo, fClip };
enum { panMode = 0, panHaasMix, panHaasTime };
enum { rDecay = 0, rPre, rStretch, rWidth, rGated, rKind };
enum { vGain = 0 };
enum { dTime = 0, dFeedback, dPingPong, dStereo, dMod };
enum { wGain = 0 };
enum { nType = 0, nGain, nHp, nLp, nMono, nPitch };
enum { gStyle = 0, gIn, gOut, gTone, gAccent, gPush, gGrip };
enum { lType = 0, lMode, lStages, lStereo };
enum { piMode = 0, piGrain, piFill };

struct Model
{
    std::array<Module, kModules> mod;
    std::array<int, kModules> order;
    float masterMix = 1.0f;
    float trigThreshold = 0.088f;
    std::string name = "Init";
    Model() { for (int i = 0; i < kModules; ++i) order[(size_t) i] = i; }
};

// ---------------------------------------------------------------- names
inline const char* moduleName (int m)
{
    static const char* n[kModules] = { "Time", "Crush", "Filter", "Pan", "Reverb", "Volume", "Delay", "Width", "Noise", "Drive",
                                       "Dynamics", "Liquid", "Scope", "Shift", "Limiter", "Pitch" };
    return (m >= 0 && m < kModules) ? n[m] : "?";
}
inline int numSections (int m)
{
    switch (m)
    {
        case mCrush: case mFilter: case mReverb: case mNoise: case mLiquid: case mPitch: case mShift: return 2;
        case mDelay: return 4;
        default: return 1;
    }
}
inline const char* sectionName (int m, int s)
{
    switch (m)
    {
        case mTime: return "Time";
        case mCrush: return s ? "Rate" : "Bits";
        case mFilter: return s ? "Resonance" : "Cutoff";
        case mPan: return "Pan";
        case mReverb: return s ? "Return" : "Send";
        case mVolume: return "Volume";
        case mDelay: { static const char* d[4] = { "Time", "Feedback", "Send", "Return" }; return d[s & 3]; }
        case mWidth: return "Width";
        case mNoise: return s ? "Pitch" : "Level";
        case mDrive: return "Drive";
        case mDynamics: return "Amount";
        case mLiquid: return s ? "Feedback" : "Center";
        case mPitch: return s ? "Formant" : "Pitch";
        case mShift: return s ? "Feedback" : "Shift";
        default: return "-";
    }
}

// beats per ShaperBox length index (0 = 1/32T ... 15 = 1 bar ... 23 = 16 bars)
inline double lengthBeats (int idx)
{
    static const double t[24] = { 1.0 / 12, 0.125, 0.1875, 1.0 / 6, 0.25, 0.375, 1.0 / 3, 0.5, 0.75, 2.0 / 3, 1.0, 1.5, 4.0 / 3, 2.0, 3.0,
                                  4.0, 6.0, 8.0, 12.0, 16.0, 24.0, 32.0, 48.0, 64.0 };
    return t[std::clamp (idx, 0, 23)];
}
inline const char* lengthName (int idx)
{
    static const char* t[24] = { "1/32T", "1/32", "1/32D", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D",
                                 "1/2T", "1/2", "1/2D", "1 Bar", "1.5 Bars", "2 Bars", "3 Bars", "4 Bars", "6 Bars", "8 Bars", "12 Bars", "16 Bars" };
    return t[std::clamp (idx, 0, 23)];
}

// ---------------------------------------------------------------- curve evaluation
// phase 0..1; points sorted by x; equal-x pairs make vertical steps (the later point wins from x on).
inline float evalCurve (const std::vector<Point>& pts, float ph)
{
    const size_t n = pts.size();
    if (n == 0) return 1.0f;
    if (n == 1) return pts[0].y;
    // find last point with x <= ph
    size_t lo = 0, hi = n;
    while (lo < hi) { const size_t mid = (lo + hi) / 2; if (pts[mid].x <= ph) lo = mid + 1; else hi = mid; }
    const Point* a; const Point* b; float xa, xb;
    if (lo == 0) { a = &pts[n - 1]; b = &pts[0]; xa = a->x - 1.0f; xb = b->x; }
    else if (lo == n) { a = &pts[n - 1]; b = &pts[0]; xa = a->x; xb = b->x + 1.0f; }
    else { a = &pts[lo - 1]; b = &pts[lo]; xa = a->x; xb = b->x; }
    const float w = xb - xa;
    if (w <= 1e-7f) return b->y;
    float t = std::clamp ((ph - xa) / w, 0.0f, 1.0f);
    switch (a->f)
    {
        case 2: t = 0.0f; break;                                      // hold
        case 1: t = t * t * (3.0f - 2.0f * t); break;                 // smooth
        default: break;                                               // linear
    }
    return a->y + (b->y - a->y) * t;
}

// ---------------------------------------------------------------- Contour binary format ("CTM1")
struct Writer
{
    std::vector<uint8_t>& o;
    void u8 (uint8_t v) { o.push_back (v); }
    void i32 (int32_t v) { const uint8_t* p = (const uint8_t*) &v; o.insert (o.end(), p, p + 4); }
    void f32 (float v) { const uint8_t* p = (const uint8_t*) &v; o.insert (o.end(), p, p + 4); }
    void str (const std::string& s) { i32 ((int32_t) s.size()); o.insert (o.end(), s.begin(), s.end()); }
};
struct Reader
{
    const uint8_t* d; size_t n, at = 0; bool bad = false;
    bool need (size_t k) { if (at + k > n) { bad = true; return false; } return true; }
    uint8_t u8() { if (! need (1)) return 0; return d[at++]; }
    int32_t i32() { int32_t v = 0; if (need (4)) { std::memcpy (&v, d + at, 4); at += 4; } return v; }
    float f32() { float v = 0; if (need (4)) { std::memcpy (&v, d + at, 4); at += 4; } return std::isfinite (v) ? v : 0.0f; }
    std::string str() { const int32_t k = i32(); if (k < 0 || k > 4096 || ! need ((size_t) k)) { bad = true; return {}; } std::string s ((const char*) d + at, (size_t) k); at += (size_t) k; return s; }
};

inline void saveModel (const Model& m, std::vector<uint8_t>& out)
{
    Writer w { out };
    out.insert (out.end(), { 'C', 'T', 'M', '1' });
    w.str (m.name); w.f32 (m.masterMix); w.f32 (m.trigThreshold);
    for (int i = 0; i < kModules; ++i) w.u8 ((uint8_t) m.order[(size_t) i]);
    for (const Module& mo : m.mod)
    {
        w.u8 (mo.on); w.f32 (mo.lowX); w.f32 (mo.highX); w.u8 ((uint8_t) mo.lowSlope); w.u8 ((uint8_t) mo.highSlope); w.f32 (mo.userMix);
        for (const Band& b : mo.band)
        {
            w.f32 (b.mix);
            for (float v : b.p) w.f32 (v);
            for (const Section& s : b.sec)
            {
                const Lfo& l = s.lfo;
                w.i32 ((int32_t) l.pts.size());
                for (const Point& p : l.pts) { w.f32 (p.x); w.f32 (p.y); w.u8 (p.f); }
                w.u8 ((uint8_t) l.length); w.f32 (l.speed); w.u8 ((uint8_t) l.timing); w.u8 ((uint8_t) l.trigger); w.u8 ((uint8_t) l.trigSource);
                w.f32 (l.smoothing); w.f32 (l.oneShotEnd);
                const EnvF& e = s.env;
                w.u8 (e.active); w.u8 ((uint8_t) e.mode); w.u8 ((uint8_t) e.depth);
                for (float v : { e.threshold, e.amount, e.attack, e.hold, e.release, e.knee, e.offset, e.makeup, e.hp, e.lp }) w.f32 (v);
                w.u8 (e.autoRelease); w.u8 (e.autoMakeup);
            }
        }
    }
}

inline bool loadModel (const uint8_t* d, size_t n, Model& m)
{
    if (n < 4 || std::memcmp (d, "CTM1", 4) != 0) return false;
    Reader r { d, n, 4 };
    Model t;
    t.name = r.str(); t.masterMix = r.f32(); t.trigThreshold = r.f32();
    for (int i = 0; i < kModules; ++i) t.order[(size_t) i] = std::clamp ((int) r.u8(), 0, kModules - 1);
    for (Module& mo : t.mod)
    {
        mo.on = r.u8(); mo.lowX = r.f32(); mo.highX = r.f32(); mo.lowSlope = r.u8(); mo.highSlope = r.u8(); mo.userMix = r.f32();
        for (Band& b : mo.band)
        {
            b.mix = r.f32();
            for (float& v : b.p) v = r.f32();
            for (Section& s : b.sec)
            {
                Lfo& l = s.lfo;
                const int np = r.i32();
                if (np < 0 || np > kMaxPoints || r.bad) return false;
                l.pts.resize ((size_t) np);
                for (Point& p : l.pts) { p.x = r.f32(); p.y = r.f32(); p.f = r.u8(); }
                l.length = r.u8(); l.speed = r.f32(); l.timing = r.u8(); l.trigger = r.u8(); l.trigSource = r.u8();
                l.smoothing = r.f32(); l.oneShotEnd = r.f32();
                EnvF& e = s.env;
                e.active = r.u8(); e.mode = r.u8(); e.depth = r.u8();
                for (float* v : { &e.threshold, &e.amount, &e.attack, &e.hold, &e.release, &e.knee, &e.offset, &e.makeup, &e.hp, &e.lp }) *v = r.f32();
                e.autoRelease = r.u8(); e.autoMakeup = r.u8();
            }
        }
    }
    if (r.bad) return false;
    m = std::move (t);
    return true;
}

} // namespace ct
