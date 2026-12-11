// Contour factory presets: original ECHOSCAPE shapes built in code (no third-party content).
#pragma once
#include "Model.h"
#include <functional>

namespace ct {

// helpers ------------------------------------------------------------------
inline std::vector<Point> curveFrom (int n, const std::function<float (float)>& f, uint8_t shape = 3)
{
    std::vector<Point> v;
    for (int i = 0; i < n; ++i) { const float x = (float) i / n; v.push_back ({ x, std::clamp (f (x), -1.0f, 1.0f), shape }); }
    return v;
}
inline std::vector<Point> steps (const std::vector<float>& ys)      // hold steps, ys in -1..1
{
    std::vector<Point> v;
    const int n = (int) ys.size();
    for (int i = 0; i < n; ++i) v.push_back ({ (float) i / n, ys[(size_t) i], 2 });
    return v;
}
inline std::vector<Point> pump (float floorY, float knee = 0.35f)   // sidechain-style duck per cycle
{
    return { { 0.0f, floorY, 1 }, { knee, 1.0f, 3 }, { 0.999f, 1.0f, 3 } };
}
inline std::vector<Point> gate (int n, const std::vector<int>& on, float duty = 0.6f)
{
    std::vector<Point> v;
    for (int i = 0; i < n; ++i)
    {
        const float x0 = (float) i / n, x1 = x0 + duty / n;
        const bool o = on[(size_t) (i % (int) on.size())] != 0;
        v.push_back ({ x0, o ? 1.0f : -1.0f, 3 }); v.push_back ({ x0 + 0.002f, o ? 1.0f : -1.0f, 3 });
        v.push_back ({ x1, o ? 1.0f : -1.0f, 3 }); v.push_back ({ x1 + 0.002f, -1.0f, 3 });
    }
    return v;
}
inline Module& use (Model& m, int id) { m.mod[(size_t) id].on = true; return m.mod[(size_t) id]; }
inline Lfo& lfo (Model& m, int id, int sec = 0, int band = 1) { return m.mod[(size_t) id].band[(size_t) band].sec[(size_t) sec].lfo; }

inline Model baseModel (const char* name)
{
    Model m; m.name = name;
    // neutral defaults per module (curves at "no effect")
    for (int b = 0; b < kBands; ++b)
    {
        m.mod[mFilter].band[(size_t) b].p[fType] = 2; m.mod[mFilter].band[(size_t) b].p[fDrive] = 0.18f; m.mod[mFilter].band[(size_t) b].p[fStereo] = 0.5f;
        m.mod[mFilter].band[(size_t) b].sec[1].lfo.pts = { { 0, -1.0f, 3 } };
        m.mod[mDrive].band[(size_t) b].sec[0].lfo.pts = { { 0, -1.0f, 3 } };
        for (int k : { gIn, gOut, gTone, gAccent }) m.mod[mDrive].band[(size_t) b].p[(size_t) k] = 0.5f;
        m.mod[mVolume].band[(size_t) b].p[vGain] = 0.5f; m.mod[mWidth].band[(size_t) b].p[wGain] = 0.5f;
        m.mod[mWidth].band[(size_t) b].sec[0].lfo.pts = { { 0, 0.0f, 3 } };
        m.mod[mPan].band[(size_t) b].sec[0].lfo.pts = { { 0, 0.0f, 3 } }; m.mod[mPan].band[(size_t) b].p[panHaasTime] = 0.36f;
        m.mod[mPitch].band[(size_t) b].sec[0].lfo.pts = { { 0, 0.0f, 3 } }; m.mod[mPitch].band[(size_t) b].p[piGrain] = 0.5f;
        m.mod[mNoise].band[(size_t) b].sec[1].lfo.pts = { { 0, 0.0f, 3 } };
        m.mod[mNoise].band[(size_t) b].p[nGain] = 0.8f; m.mod[mNoise].band[(size_t) b].p[nHp] = 0.25f; m.mod[mNoise].band[(size_t) b].p[nLp] = 1.0f;
        m.mod[mNoise].band[(size_t) b].p[nMono] = 1; m.mod[mNoise].band[(size_t) b].p[nPitch] = 0.5f;
        m.mod[mReverb].band[(size_t) b].p[rDecay] = 0.6f; m.mod[mReverb].band[(size_t) b].p[rStretch] = 0.5f; m.mod[mReverb].band[(size_t) b].p[rWidth] = 0.5f;
        m.mod[mReverb].band[(size_t) b].mix = 0.25f;
        m.mod[mLiquid].band[(size_t) b].p[lType] = 1; m.mod[mLiquid].band[(size_t) b].p[lStereo] = 0.5f; m.mod[mLiquid].band[(size_t) b].p[lStages] = 2;
        m.mod[mLiquid].band[(size_t) b].sec[0].lfo.pts = { { 0, 0.0f, 3 } }; m.mod[mLiquid].band[(size_t) b].sec[1].lfo.pts = { { 0, 0.0f, 3 } };
        m.mod[mCrush].band[(size_t) b].p[cTreble] = 1.0f;
        for (auto& s : m.mod[mDynamics].band[(size_t) b].sec) s.env.threshold = 0.5f;
    }
    // default processing order: time first, then tone, then space
    const int ord[kModules] = { mTime, mPitch, mFilter, mDrive, mCrush, mLiquid, mVolume, mDynamics, mPan, mWidth, mNoise, mDelay, mReverb, mLimiter, mScope, mShift };
    for (int i = 0; i < kModules; ++i) m.order[(size_t) i] = ord[i];
    return m;
}

inline std::vector<Model> factoryPresets()
{
    std::vector<Model> out;
    auto sine = [] (float x) { return std::sin (6.2831853f * x); };
    { Model m = baseModel ("Init"); out.push_back (m); }
    { Model m = baseModel ("Pump 1/4"); use (m, mVolume); lfo (m, mVolume) = Lfo(); lfo (m, mVolume).pts = pump (-1.0f); lfo (m, mVolume).length = 10; out.push_back (m); }
    { Model m = baseModel ("Pump Soft 1/4"); use (m, mVolume); lfo (m, mVolume).pts = pump (-0.2f, 0.5f); lfo (m, mVolume).length = 10; lfo (m, mVolume).smoothing = 0.4f; out.push_back (m); }
    { Model m = baseModel ("Trance Gate 1/16"); use (m, mVolume); lfo (m, mVolume).pts = gate (16, { 1, 0, 1, 1, 0, 1, 1, 0, 1, 0, 1, 1, 1, 0, 1, 0 }, 0.7f); lfo (m, mVolume).length = 15; lfo (m, mVolume).smoothing = 0.3f; out.push_back (m); }
    { Model m = baseModel ("Chip Arp Gate");
      use (m, mVolume); lfo (m, mVolume).pts = gate (8, { 1 }, 0.45f); lfo (m, mVolume).length = 13;
      use (m, mCrush); lfo (m, mCrush, 0).pts = { { 0, 0.15f, 3 } }; lfo (m, mCrush, 1).pts = { { 0, 0.55f, 3 } };
      use (m, mPitch); lfo (m, mPitch).pts = steps ({ 0, 0, 7.0f / 12, 7.0f / 12, 1.0f, 1.0f, 7.0f / 12, 4.0f / 12 }); lfo (m, mPitch).length = 15;
      out.push_back (m); }
    { Model m = baseModel ("Wobble Filter 1/8"); use (m, mFilter); lfo (m, mFilter).pts = curveFrom (32, [&] (float x) { return -0.1f + 0.75f * sine (x); }, 3);
      lfo (m, mFilter).length = 7; lfo (m, mFilter, 1).pts = { { 0, 0.2f, 3 } }; out.push_back (m); }
    { Model m = baseModel ("Bar Sweep Up"); use (m, mFilter); lfo (m, mFilter).pts = { { 0, -0.6f, 1 }, { 0.98f, 1.0f, 3 } }; lfo (m, mFilter).length = 19;
      lfo (m, mFilter, 1).pts = { { 0, 0.1f, 3 } }; out.push_back (m); }
    { Model m = baseModel ("Tape Stop 1 Bar"); use (m, mTime); lfo (m, mTime).pts = { { 0, 1.0f, 3 }, { 0.5f, 1.0f, 1 }, { 0.999f, -0.2f, 3 } }; lfo (m, mTime).length = 15; out.push_back (m); }
    { Model m = baseModel ("Stutter 1/8"); use (m, mTime);
      lfo (m, mTime).pts = { { 0, 1, 3 }, { 0.5f, 1, 3 }, { 0.5f, 0.875f, 3 }, { 0.625f, 1.0f, 3 }, { 0.625f, 0.875f, 3 }, { 0.75f, 1.0f, 3 }, { 0.75f, 0.75f, 3 }, { 0.875f, 0.875f, 3 }, { 0.875f, 1, 3 } };
      out.push_back (m); }
    { Model m = baseModel ("Half-Time Flow"); use (m, mTime); lfo (m, mTime).pts = { { 0, 1.0f, 3 }, { 0.999f, 0.0f, 3 } }; lfo (m, mTime).length = 13; lfo (m, mTime).smoothing = 0.2f; out.push_back (m); }
    { Model m = baseModel ("Ping Pan 1/8"); use (m, mPan); lfo (m, mPan).pts = steps ({ -0.8f, 0.8f }); lfo (m, mPan).length = 10; lfo (m, mPan).smoothing = 0.45f; out.push_back (m); }
    { Model m = baseModel ("Orbit Pan"); use (m, mPan); lfo (m, mPan).pts = curveFrom (32, sine); lfo (m, mPan).length = 17; m.mod[mPan].band[1].p[panHaasMix] = 0.35f; out.push_back (m); }
    { Model m = baseModel ("Width Breathe"); use (m, mWidth); lfo (m, mWidth).pts = curveFrom (24, [&] (float x) { return 0.5f * sine (x - 0.25f); }); lfo (m, mWidth).length = 17; out.push_back (m); }
    { Model m = baseModel ("Liquid Flange"); use (m, mLiquid); lfo (m, mLiquid).pts = curveFrom (32, [&] (float x) { return 0.1f + 0.7f * sine (x); }); lfo (m, mLiquid).length = 19;
      lfo (m, mLiquid, 1).pts = { { 0, 0.6f, 3 } }; out.push_back (m); }
    { Model m = baseModel ("Phase Ripple"); use (m, mLiquid); m.mod[mLiquid].band[1].p[lType] = 2; m.mod[mLiquid].band[1].p[lStages] = 3;
      lfo (m, mLiquid).pts = curveFrom (32, [&] (float x) { return 0.6f * sine (x); }); lfo (m, mLiquid).length = 15; lfo (m, mLiquid, 1).pts = { { 0, 0.5f, 3 } }; out.push_back (m); }
    { Model m = baseModel ("Drive Pulse"); use (m, mDrive); m.mod[mDrive].band[1].p[gStyle] = 7;
      lfo (m, mDrive).pts = { { 0, 0.4f, 1 }, { 0.3f, -0.8f, 3 }, { 0.999f, -0.8f, 3 } }; lfo (m, mDrive).length = 10; out.push_back (m); }
    { Model m = baseModel ("Lo-fi Dust"); use (m, mCrush); lfo (m, mCrush, 0).pts = { { 0, 0.35f, 3 } }; lfo (m, mCrush, 1).pts = { { 0, 0.62f, 3 } };
      m.mod[mCrush].band[1].p[cTreble] = 0.5f;
      use (m, mNoise); m.mod[mNoise].band[1].p[nType] = 10; lfo (m, mNoise).pts = { { 0, 0.3f, 3 } };
      use (m, mFilter); lfo (m, mFilter).pts = { { 0, 0.55f, 3 } }; out.push_back (m); }
    { Model m = baseModel ("Reverb Swell"); use (m, mReverb); m.mod[mReverb].band[1].p[rKind] = 2; m.mod[mReverb].band[1].p[rDecay] = 0.8f; m.mod[mReverb].band[1].mix = 0.45f;
      lfo (m, mReverb, 0).pts = { { 0, -1.0f, 1 }, { 0.9f, 1.0f, 3 }, { 0.999f, 1.0f, 3 } }; lfo (m, mReverb, 0).length = 19; out.push_back (m); }
    { Model m = baseModel ("Pitch Dive"); use (m, mPitch); lfo (m, mPitch).pts = { { 0, 0.0f, 3 }, { 0.75f, 0.0f, 1 }, { 0.999f, -1.0f, 3 } }; lfo (m, mPitch).length = 15; out.push_back (m); }
    { Model m = baseModel ("Split Bass Pump"); Module& v = use (m, mVolume); v.lowX = 0.33f;
      m.mod[mVolume].band[0].sec[0].lfo.pts = pump (-1.0f, 0.4f); m.mod[mVolume].band[0].sec[0].lfo.length = 10; out.push_back (m); }
    { Model m = baseModel ("Hyperpop Glitch");
      use (m, mTime); lfo (m, mTime).pts = { { 0, 1, 3 }, { 0.75f, 1, 3 }, { 0.75f, 0.9375f, 3 }, { 0.8125f, 1.0f, 3 }, { 0.8125f, 0.9375f, 3 }, { 0.875f, 1, 3 }, { 0.875f, 0.75f, 3 }, { 0.999f, 0.5f, 3 } };
      use (m, mCrush); lfo (m, mCrush, 1).pts = steps ({ 1, 1, 1, 1, 1, 1, 0.3f, 1 });
      use (m, mVolume); lfo (m, mVolume).pts = gate (16, { 1, 1, 1, 0 }, 0.8f);
      out.push_back (m); }
    { Model m = baseModel ("Vinyl Sidechain"); use (m, mVolume); lfo (m, mVolume).pts = pump (-0.6f); lfo (m, mVolume).length = 10;
      use (m, mNoise); m.mod[mNoise].band[1].p[nType] = 10; lfo (m, mNoise).pts = { { 0, 0.5f, 3 } }; out.push_back (m); }
    { Model m = baseModel ("Comp Glue"); use (m, mDynamics); auto& s = m.mod[mDynamics].band[1].sec[0]; s.env.threshold = 0.6f; s.env.amount = 0.25f; s.env.attack = 0.3f; s.env.release = 0.4f;
      s.env.autoMakeup = true; s.lfo.pts = { { 0, 1.0f, 3 } }; out.push_back (m); }
    return out;
}

} // namespace ct
