// Contour engine: runs a Model (16 module slots, up to 3 bands each, curve-driven parameters).
#pragma once
#include "Dsp.h"
#include "Model.h"
#include <atomic>
#include <memory>

namespace ct {

constexpr int kCtl = 16;    // control-rate block (curves evaluated every 16 samples, interpolated in between)

// ---------------------------------------------------------------- per-section curve player
struct SectionPlayer
{
    float value = 1, prev = 1, smooth = 1;     // y (-1..1) after smoothing
    double freePhase = 0, trigPhase = 0;
    bool triggered = false, oneShotDone = true;
    Follower fol; OnePole folHp, folLp;
    float envAmt = 0;
};

struct Clock
{
    double ppq = 0, bpm = 120; bool playing = false;
};

inline float speedMult (const Lfo& l)
{
    if (l.speed <= 0.0f || std::fabs (l.speed - 0.5f) < 1e-4f) return 1.0f;
    return std::exp2 ((l.speed - 0.5f) * 4.0f);
}

// ---------------------------------------------------------------- band units
struct TimeUnit
{
    Ring rl, rr; float cur = 0, old = 0, fade = 1.0f; bool allocated = false;
    void prepare() { if (! allocated) { rl.alloc (1 << 19); rr.alloc (1 << 19); allocated = true; } }
    void clear() { if (allocated) { rl.clear(); rr.clear(); } cur = old = 0; fade = 1; }
};
struct CrushUnit { float holdL = 0, holdR = 0, ph = 0; OnePole tl, tr, dl, dr; Rng rng; };
struct FilterUnit { Svf l[4], r[4]; OnePole ol, orr; Ring cl, cr; bool combAlloc = false; };
struct PanUnit { Ring dl, dr; };
struct ReverbUnit { Fdn fdn; bool ready = false; Follower gate; };
struct DelayUnit { Ring l, r; OnePole fl, fr; };
struct NoiseUnit { Rng rng { 777 }, rng2 { 4242 }; float pinkL[7] {}, pinkR[7] {}, brownL = 0, brownR = 0; Svf hpL, hpR, lpL, lpR, colL, colR; float crackle = 0, ph = 0, ph2 = 0, burst = 0; };
struct DriveUnit { OnePole grip, toneL, toneR, gripR; Follower acc; };
struct DynUnit { Follower det; float gr = 1; };
struct LiquidUnit { Ring l, r; Svf apL[12], apR[12]; float fbL = 0, fbR = 0; };
struct PitchUnit { Ring l, r; float ph = 0; };

struct BandState
{
    SectionPlayer sec[kSections];
    TimeUnit time; CrushUnit crush; FilterUnit filt; PanUnit pan; ReverbUnit rev; DelayUnit del; NoiseUnit noise;
    DriveUnit drive; DynUnit dyn; LiquidUnit liq; PitchUnit pitch;
};

struct ModuleState
{
    BandState band[kBands];
    LR4 xLowL, xLowR, xHighL, xHighR;
    float lastLow = -1, lastHigh = -1;
};

class Engine
{
public:
    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        if (! states) states = std::make_unique<ModuleState[]> (kModules);
        for (int m = 0; m < kModules; ++m)
            for (int b = 0; b < kBands; ++b)
            {
                BandState& s = states[m].band[b];
                if (m == mTime) s.time.prepare();
                if (m == mFilter && ! s.filt.combAlloc) { s.filt.cl.alloc (1 << 12); s.filt.cr.alloc (1 << 12); s.filt.combAlloc = true; }
                if (m == mPan) { s.pan.dl.alloc (1 << 12); s.pan.dr.alloc (1 << 12); }
                if (m == mReverb) { s.rev.fdn.prepare (sr); s.rev.ready = true; }
                if (m == mDelay) { s.del.l.alloc (1 << 18); s.del.r.alloc (1 << 18); }
                if (m == mLiquid) { s.liq.l.alloc (1 << 12); s.liq.r.alloc (1 << 12); }
                if (m == mPitch) { s.pitch.l.alloc (1 << 14); s.pitch.r.alloc (1 << 14); }
            }
        for (auto& b : bufL) b.assign (kCtl, 0.0f);
        for (auto& b : bufR) b.assign (kCtl, 0.0f);
        limEnv = 0;
    }

    void reset()
    {
        if (! states) return;
        for (int m = 0; m < kModules; ++m)
            for (int b = 0; b < kBands; ++b)
            {
                BandState& s = states[m].band[b];
                s.time.clear();
                if (s.rev.ready) s.rev.fdn.clear();
                s.del.l.clear(); s.del.r.clear();
            }
    }

    // the model is swapped in from another thread; the engine only ever reads it
    void setModel (const Model* m) { model.store (m, std::memory_order_release); }

    void setClock (bool playing, double ppq, double bpm)
    {
        clk.bpm = bpm > 1 ? bpm : 120;
        if (playing) { clk.ppq = ppq; clk.playing = true; }
        else clk.playing = false;
    }
    void midiTrigger() { midiTrig = true; }

    float mainValue[kModules] {};       // for the visuals: current y of each module's first active section
    float headPhase[kModules] {};       // playhead phase of each module's first active section

    void process (float* L, float* R, int n)
    {
        const Model* m = model.load (std::memory_order_acquire);
        if (! m || ! states) return;
        int pos = 0;
        while (pos < n)
        {
            const int k = std::min (kCtl, n - pos);
            block (*m, L + pos, R + pos, k);
            pos += k;
            const double beats = (double) k / sr * clk.bpm / 60.0;
            clk.ppq += beats;            // advances between host updates (and free-runs when stopped)
        }
    }

private:
    float sr = 44100;
    std::atomic<const Model*> model { nullptr };
    std::unique_ptr<ModuleState[]> states;
    Clock clk;
    bool midiTrig = false;
    Follower trigDet; bool trigArmed = true;
    std::vector<float> bufL[kBands], bufR[kBands];
    float dryL[kCtl], dryR[kCtl];
    float limEnv = 0;

    // ------------------------------------------------ curve value at the current clock
    float sectionTarget (const Lfo& l, SectionPlayer& sp, bool audioTrig, int k)
    {
        const double beats = lengthBeats (l.length);
        double ph;
        if (l.trigger == 0)
        {
            if (l.timing == 1)
            {
                const double hz = 0.05 * std::pow (1000.0, std::clamp ((double) l.speed, 0.0, 1.0));
                sp.freePhase += hz * k / sr;
                sp.freePhase -= std::floor (sp.freePhase);
                ph = sp.freePhase;
            }
            else
            {
                ph = clk.ppq * speedMult (l) / beats;
                ph -= std::floor (ph);
            }
        }
        else
        {
            const bool fire = l.trigSource == 1 ? (midiTrig || audioTrig) : audioTrig;   // the MPC sends no MIDI to effects: MIDI triggers fall back to audio
            if (fire) { sp.trigPhase = 0; sp.oneShotDone = false; }
            const double inc = l.timing == 1 ? 0.05 * std::pow (1000.0, std::clamp ((double) l.speed, 0.0, 1.0)) * k / sr
                                             : (double) k / sr * clk.bpm / 60.0 * speedMult (l) / beats;
            if (l.trigger == 2)
            {
                if (! sp.oneShotDone) { sp.trigPhase += inc; if (sp.trigPhase >= l.oneShotEnd) { sp.trigPhase = l.oneShotEnd; sp.oneShotDone = true; } }
                else sp.trigPhase = l.oneShotEnd;
                ph = sp.trigPhase;
            }
            else { sp.trigPhase += inc; sp.trigPhase -= std::floor (sp.trigPhase); ph = sp.trigPhase; }
        }
        sp.trigPhase = std::max (0.0, sp.trigPhase);
        lastPhase = (float) ph;
        return evalCurve (l.pts, (float) ph);
    }
    float lastPhase = 0;

    void updateSection (const Section& s, SectionPlayer& sp, bool audioTrig, int k, const float* inL, const float* inR)
    {
        float y = sectionTarget (s.lfo, sp, audioTrig, k);
        if (s.env.active)
        {
            const EnvF& e = s.env;
            sp.fol.set (1.0f + 200.0f * e.attack * e.attack, 10.0f + 1500.0f * e.release * e.release, 500.0f * e.hold, sr);
            float pk = 0;
            for (int i = 0; i < k; ++i) pk = std::max (pk, sp.fol.tick (0.5f * (inL[i] + inR[i])));
            const float thr = -60.0f + 60.0f * e.threshold;
            const float e01 = std::clamp ((gainToDb (pk) - thr) / 30.0f, 0.0f, 1.0f);
            const float depth = (float) (1 << std::clamp (e.depth, 0, 2));
            if (e.mode == 1) y = -1.0f + (y + 1.0f) * e01;                                    // curve follows the input level
            else y = std::clamp (y + (e.amount * 2.0f - 1.0f) * 2.0f * depth * e01, -1.0f, 1.0f);   // input pushes the curve
        }
        // smoothing (one pole, per control block)
        const float tau = 0.00025f * std::pow (200.0f, std::clamp (s.lfo.smoothing, 0.0f, 1.0f));
        const float a = 1.0f - std::exp (-(float) k / (tau * sr));
        sp.prev = sp.smooth;
        sp.smooth += a * (y - sp.smooth);
        sp.value = sp.smooth;
    }

    // ------------------------------------------------ one control block through every module
    void block (const Model& m, float* L, float* R, int k)
    {
        // audio trigger detection (shared)
        bool audioTrig = false;
        trigDet.set (0.5f, 60.0f, 0.0f, sr);
        float pk = 0;
        for (int i = 0; i < k; ++i) pk = std::max (pk, trigDet.tick (0.5f * (L[i] + R[i])));
        const float thr = std::max (0.005f, m.trigThreshold);
        if (pk > thr && trigArmed) { audioTrig = true; trigArmed = false; }
        else if (pk < thr * 0.5f) trigArmed = true;

        for (int i = 0; i < k; ++i) { dryL[i] = L[i]; dryR[i] = R[i]; }
        for (int oi = 0; oi < kModules; ++oi)
        {
            const int mi = m.order[(size_t) oi];
            const Module& mo = m.mod[(size_t) mi];
            if (! mo.on || mi == mScope || mi == mShift) continue;
            runModule (mi, mo, states[mi], L, R, k, audioTrig);
        }
        midiTrig = false;
        const float mm = std::clamp (m.masterMix, 0.0f, 1.0f);
        for (int i = 0; i < k; ++i)
        {
            float l = dryL[i] + (L[i] - dryL[i]) * mm, r = dryR[i] + (R[i] - dryR[i]) * mm;
            if (! std::isfinite (l) || ! std::isfinite (r)) { l = r = 0; reset(); }
            L[i] = l; R[i] = r;
        }
    }

    void runModule (int mi, const Module& mo, ModuleState& ms, float* L, float* R, int k, bool audioTrig)
    {
        const bool hasLow = mo.lowX > 0.0005f, hasHigh = mo.highX < 0.9995f;
        // split
        if (hasLow || hasHigh)
        {
            const float lowHz = normToHz (mo.lowX), highHz = std::max (lowHz * 1.05f, normToHz (mo.highX));
            if (lowHz != ms.lastLow) { ms.xLowL.set (lowHz, sr); ms.xLowR.set (lowHz, sr); ms.lastLow = lowHz; }
            if (highHz != ms.lastHigh) { ms.xHighL.set (highHz, sr); ms.xHighR.set (highHz, sr); ms.lastHigh = highHz; }
            for (int i = 0; i < k; ++i)
            {
                float lo = 0, rest = L[i], loR = 0, restR = R[i];
                if (hasLow) { ms.xLowL.split (L[i], lo, rest); ms.xLowR.split (R[i], loR, restR); }
                float mid = rest, hi = 0, midR = restR, hiR = 0;
                if (hasHigh) { ms.xHighL.split (rest, mid, hi); ms.xHighR.split (restR, midR, hiR); }
                bufL[0][i] = lo; bufR[0][i] = loR; bufL[1][i] = mid; bufR[1][i] = midR; bufL[2][i] = hi; bufR[2][i] = hiR;
            }
        }
        else for (int i = 0; i < k; ++i) { bufL[1][i] = L[i]; bufR[1][i] = R[i]; }

        bool first = true;
        for (int b = 0; b < kBands; ++b)
        {
            if ((b == 0 && ! hasLow) || (b == 2 && ! hasHigh)) continue;
            const Band& band = mo.band[(size_t) b];
            BandState& bs = ms.band[b];
            float* bl = bufL[b].data(); float* br = bufR[b].data();
            const int ns = numSections (mi);
            float y0[kSections], y1[kSections];
            for (int s = 0; s < ns; ++s)
            {
                updateSection (band.sec[(size_t) s], bs.sec[s], audioTrig, k, bl, br);
                y0[s] = bs.sec[s].prev; y1[s] = bs.sec[s].value;
                if (s == 0 && (b == 1 || first)) { mainValue[mi] = y1[0]; headPhase[mi] = lastPhase; }
            }
            first = false;
            const float mix = std::clamp (band.mix * mo.userMix, 0.0f, 1.0f);
            if (mix <= 0.0001f && mi != mTime && mi != mReverb && mi != mDelay) continue;
            float wl[kCtl], wr[kCtl];
            for (int i = 0; i < k; ++i) { wl[i] = bl[i]; wr[i] = br[i]; }
            unit (mi, band, bs, wl, wr, k, y0, y1);
            if (mi == mNoise) for (int i = 0; i < k; ++i) { bl[i] += (wl[i] - bl[i]) * mix; br[i] += (wr[i] - br[i]) * mix; }
            else for (int i = 0; i < k; ++i) { bl[i] += (wl[i] - bl[i]) * mix; br[i] += (wr[i] - br[i]) * mix; }
        }
        // sum
        for (int i = 0; i < k; ++i)
        {
            float l = bufL[1][i], r = bufR[1][i];
            if (hasLow) { l += bufL[0][i]; r += bufR[0][i]; }
            if (hasHigh) { l += bufL[2][i]; r += bufR[2][i]; }
            L[i] = l; R[i] = r;
        }
    }

    static float u01 (float y) { return 0.5f * (std::clamp (y, -1.0f, 1.0f) + 1.0f); }

    // ------------------------------------------------ module DSP (one band, one control block)
    void unit (int mi, const Band& b, BandState& s, float* L, float* R, int k, const float* y0, const float* y1)
    {
        const float invK = 1.0f / (float) k;
        auto lerp = [&] (int sec, int i) { return y0[sec] + (y1[sec] - y0[sec]) * ((float) (i + 1) * invK); };
        switch (mi)
        {
            case mVolume:
            {
                const float g = dbToGain ((b.p[vGain] - 0.5f) * 48.0f);
                for (int i = 0; i < k; ++i) { const float u = u01 (lerp (0, i)); const float a = u * g; L[i] *= a; R[i] *= a; }
                break;
            }
            case mTime:
            {
                TimeUnit& t = s.time;
                const Lfo& l = b.sec[0].lfo;
                static const float mult[8] = { 1, 2, 4, 0.5f, 0.25f, 8, 16, 0.125f };
                const float rangeBeats = (float) (lengthBeats (l.length) / speedMult (l)) * mult[std::clamp ((int) b.p[tMaxDelay], 0, 7)];
                const float spb = sr * 60.0f / (float) clk.bpm;
                const float maxD = (float) (t.rl.mask - 8);
                for (int i = 0; i < k; ++i)
                {
                    t.rl.push (L[i]); t.rr.push (R[i]);
                    float d = std::min (maxD, (1.0f - u01 (lerp (0, i))) * rangeBeats * spb);
                    if (std::fabs (d - t.cur) > 48.0f) { t.old = t.cur; t.fade = 0.0f; }   // a jump: crossfade instead of a click
                    t.cur = d;
                    float l0 = t.rl.read (t.cur + 1.0f), r0 = t.rr.read (t.cur + 1.0f);
                    if (t.fade < 1.0f)
                    {
                        const float l1 = t.rl.read (t.old + 1.0f), r1 = t.rr.read (t.old + 1.0f);
                        l0 = l1 + (l0 - l1) * t.fade; r0 = r1 + (r0 - r1) * t.fade;
                        t.fade = std::min (1.0f, t.fade + 1.0f / (0.004f * sr));
                    }
                    L[i] = l0; R[i] = r0;
                }
                break;
            }
            case mFilter: filter (b, s.filt, L, R, k, y0, y1); break;
            case mPan:
            {
                const int mode = (int) b.p[panMode];
                const float hm = b.p[panHaasMix], ht = 0.0005f * sr + b.p[panHaasTime] * 0.03f * sr;
                for (int i = 0; i < k; ++i)
                {
                    const float p = std::clamp (lerp (0, i), -1.0f, 1.0f);
                    float l = L[i], r = R[i];
                    s.pan.dl.push (l); s.pan.dr.push (r);
                    if (mode == 1 || mode == 3)
                    {   // stereo pan: move the whole image
                        const float a = (p + 1.0f) * 0.25f * kPi;
                        const float m = 0.5f * (l + r);
                        const float nl = (p < 0 ? l + r * (-p) : l * (1.0f - p)), nr = (p > 0 ? r + l * p : r * (1.0f + p));
                        l = mode == 3 ? m * std::cos (a) * 1.414f : nl; r = mode == 3 ? m * std::sin (a) * 1.414f : nr;
                    }
                    else
                    {   // balance, equal power
                        const float a = (p + 1.0f) * 0.25f * kPi;
                        l *= std::cos (a) * 1.414f; r *= std::sin (a) * 1.414f;
                    }
                    if (hm > 0.001f)
                    {   // Haas: delay the side opposite the pan
                        if (p > 0) l += (s.pan.dl.read (ht * p) - l) * hm;
                        else if (p < 0) r += (s.pan.dr.read (ht * -p) - r) * hm;
                    }
                    L[i] = l; R[i] = r;
                }
                break;
            }
            case mWidth:
            {
                const float g = dbToGain ((b.p[wGain] - 0.5f) * 24.0f);
                for (int i = 0; i < k; ++i)
                {
                    const float w = u01 (lerp (0, i)) * 2.0f;
                    const float m = 0.5f * (L[i] + R[i]), sd = 0.5f * (L[i] - R[i]) * w;
                    L[i] = (m + sd) * g; R[i] = (m - sd) * g;
                }
                break;
            }
            case mCrush:
            {
                CrushUnit& c = s.crush;
                const float tre = b.p[cTreble];
                const float tHz = tre >= 0.99f ? 22000.0f : 1500.0f * std::pow (14.0f, tre);
                c.tl.setHz (tHz, sr); c.tr.setHz (tHz, sr);
                for (int i = 0; i < k; ++i)
                {
                    const float bu = u01 (lerp (0, i)), du = u01 (lerp (1, i));
                    const float rate = du >= 0.999f ? sr : 120.0f * std::pow (sr / 120.0f, du);
                    c.ph += rate / sr * (1.0f + b.p[cJitter] * 0.8f * c.rng.next());
                    if (c.ph >= 1.0f) { c.ph -= std::floor (c.ph); c.holdL = L[i]; c.holdR = R[i]; }
                    float l = du >= 0.999f ? L[i] : c.holdL, r = du >= 0.999f ? R[i] : c.holdR;
                    if (bu < 0.999f)
                    {
                        const float bits = 1.0f + 15.0f * bu * bu;
                        const float q = std::exp2 (bits - 1.0f);
                        const float dc = b.p[cDcOffset] * 0.5f / q;
                        const float dith = b.p[cDither] > 0.5f ? (c.rng.next() + c.rng.next()) * 0.5f / q : 0.0f;
                        l = std::round ((l + dc + dith) * q) / q - dc; r = std::round ((r + dc + dith) * q) / q - dc;
                    }
                    if (tHz < 21000.0f) { l = c.tl.lp (l); r = c.tr.lp (r); }
                    L[i] = l; R[i] = r;
                }
                break;
            }
            case mDrive:
            {
                DriveUnit& d = s.drive;
                const int style = std::clamp ((int) b.p[gStyle], 0, 11);
                const float inG = dbToGain ((b.p[gIn] - 0.5f) * 24.0f), outG = dbToGain ((b.p[gOut] - 0.5f) * 24.0f);
                const float tone = b.p[gTone], bias = b.p[gPush] * 0.4f;
                d.toneL.setHz (800.0f * std::pow (25.0f, tone), sr); d.toneR.setHz (800.0f * std::pow (25.0f, tone), sr);
                d.grip.setHz (20.0f + 380.0f * b.p[gGrip], sr); d.gripR.setHz (20.0f + 380.0f * b.p[gGrip], sr);
                for (int i = 0; i < k; ++i)
                {
                    const float u = u01 (lerp (0, i));
                    const float drv = dbToGain (u * 36.0f);
                    const float comp = 1.0f / std::sqrt (drv);
                    float l = L[i] * inG, r = R[i] * inG;
                    if (b.p[gGrip] > 0.01f) { l = d.grip.hp (l); r = d.gripR.hp (r); }
                    l = shape (style, l * drv + bias) - shape (style, bias); r = shape (style, r * drv + bias) - shape (style, bias);
                    l *= comp * outG; r *= comp * outG;
                    if (tone < 0.48f) { l = d.toneL.lp (l); r = d.toneR.lp (r); }
                    else if (tone > 0.52f) { l += (l - d.toneL.lp (l)) * (tone - 0.5f); r += (r - d.toneR.lp (r)) * (tone - 0.5f); }
                    L[i] = l; R[i] = r;
                }
                break;
            }
            case mReverb:
            {
                ReverbUnit& rv = s.rev;
                const int kind = (int) b.p[rKind];
                if (kind == 0 || ! rv.ready) break;
                const float decay = 0.3f + 9.7f * b.p[rDecay] * b.p[rDecay];
                rv.fdn.set (kind, decay, b.p[rStretch], 0.6f, b.p[rWidth] * 2.0f, b.p[rPre] * 500.0f);
                for (int i = 0; i < k; ++i)
                {
                    const float send = u01 (lerp (0, i)), ret = u01 (lerp (1, i));
                    float wl, wr;
                    rv.fdn.tick (L[i] * send, R[i] * send, wl, wr);
                    if (b.p[rGated] > 0.5f) { const float g = std::min (1.0f, rv.gate.tick (L[i] + R[i]) * 8.0f); wl *= g; wr *= g; }
                    L[i] = L[i] * 0.0f + wl * ret * 2.0f; R[i] = wr * ret * 2.0f;
                }
                // reverb returns wet only; band mix blends it with the dry signal
                break;
            }
            case mDelay:
            {
                DelayUnit& dl = s.del;
                const float spb = sr * 60.0f / (float) clk.bpm;
                const float t = (float) lengthBeats ((int) b.p[dTime]) * spb;
                dl.fl.setHz (6000.0f, sr); dl.fr.setHz (6000.0f, sr);
                for (int i = 0; i < k; ++i)
                {
                    const float tm = t * (0.5f + u01 (lerp (0, i))), fb = b.p[dFeedback] * u01 (lerp (1, i)) * 0.95f;
                    const float send = u01 (lerp (2, i)), ret = u01 (lerp (3, i));
                    const float ol = dl.l.read (tm), orr = dl.r.read (tm * (0.75f + 0.5f * b.p[dStereo]));
                    if (b.p[dPingPong] > 0.5f) { dl.l.push (L[i] * send + dl.fr.lp (orr) * fb); dl.r.push (dl.fl.lp (ol) * fb); }
                    else { dl.l.push (L[i] * send + dl.fl.lp (ol) * fb); dl.r.push (R[i] * send + dl.fr.lp (orr) * fb); }
                    L[i] += ol * ret; R[i] += orr * ret;
                }
                break;
            }
            case mNoise: noise (b, s.noise, L, R, k, y0, y1); break;
            case mDynamics:
            {
                DynUnit& d = s.dyn;
                const EnvF& e = b.sec[0].env;
                d.det.set (0.1f + 100.0f * e.attack * e.attack, 10.0f + 1000.0f * e.release * e.release, 300.0f * e.hold, sr);
                const float thr = -60.0f + 60.0f * e.threshold, knee = 1.0f + 23.0f * e.knee;
                float makeup = 24.0f * e.makeup;
                for (int i = 0; i < k; ++i)
                {
                    const float u = u01 (lerp (0, i));
                    const float ratio = 1.0f + 19.0f * e.amount * u;
                    const float lv = gainToDb (d.det.tick (std::max (std::fabs (L[i]), std::fabs (R[i]))));
                    float over = lv - thr, grDb = 0;
                    if (e.mode == 1) { if (over < 0) grDb = over * (ratio - 1.0f) * 0.5f; }                 // expand below threshold
                    else
                    {
                        if (over > knee * 0.5f) grDb = -over * (1.0f - 1.0f / ratio);
                        else if (over > -knee * 0.5f) { const float x = over + knee * 0.5f; grDb = -(1.0f - 1.0f / ratio) * x * x / (2.0f * knee); }
                    }
                    if (e.autoMakeup) makeup = -thr * (1.0f - 1.0f / ratio) * 0.5f;
                    const float g = dbToGain (std::max (-60.0f, grDb) + makeup);
                    L[i] *= g; R[i] *= g;
                }
                break;
            }
            case mLiquid: liquid (b, s.liq, L, R, k, y0, y1); break;
            case mPitch:
            {
                PitchUnit& p = s.pitch;
                const float win = (0.025f + 0.08f * b.p[piGrain]) * sr;
                for (int i = 0; i < k; ++i)
                {
                    const float semis = std::clamp (lerp (0, i), -1.0f, 1.0f) * 12.0f;
                    const float ratio = std::exp2 (semis / 12.0f);
                    p.l.push (L[i]); p.r.push (R[i]);
                    p.ph += (1.0f - ratio) / win;
                    p.ph -= std::floor (p.ph);
                    const float ph2 = p.ph + 0.5f - std::floor (p.ph + 0.5f);
                    const float g1 = std::sin (kPi * p.ph), g2 = std::sin (kPi * ph2);
                    L[i] = p.l.read (2.0f + p.ph * win) * g1 + p.l.read (2.0f + ph2 * win) * g2;
                    R[i] = p.r.read (2.0f + p.ph * win) * g1 + p.r.read (2.0f + ph2 * win) * g2;
                }
                break;
            }
            case mLimiter:
            {
                for (int i = 0; i < k; ++i)
                {
                    const float pk = std::max (std::fabs (L[i]), std::fabs (R[i]));
                    limEnv = pk > limEnv ? pk : limEnv + (pk - limEnv) * 0.0005f;
                    const float g = limEnv > 0.98f ? 0.98f / limEnv : 1.0f;
                    L[i] *= g; R[i] *= g;
                }
                break;
            }
            default: break;
        }
    }

    static float shape (int style, float x)
    {
        switch (style)
        {
            case 0: return softClip (x);                                                     // warm
            case 1: return x / (1.0f + std::fabs (x));                                       // soft
            case 2: return std::clamp (x, -1.0f, 1.0f);                                      // hard
            case 3: { const float t = (x + 1.0f) * 0.25f; return 4.0f * std::fabs (t - std::floor (t) - 0.5f) - 1.0f; }   // fold (triangle)
            case 4: return x > 0 ? softClip (x) : softClip (x * 0.4f) * 1.2f;               // diode (asymmetric)
            case 5: return softClip (std::fabs (x) * 1.2f) * 0.9f - 0.2f;                    // rectify
            case 6: return std::sin (std::clamp (x, -4.0f, 4.0f) * 1.2f);                    // sine shaper
            case 7: return softClip (x * 0.8f + 0.15f * x * x * (x > 0 ? 1.0f : -1.0f));     // tape
            case 8: return std::clamp (x * 3.0f, -1.0f, 1.0f) * 0.8f;                        // fuzz
            case 9: { const float c = std::clamp (x, -1.5f, 1.5f); return c - c * c * c / 6.75f; }   // overdrive
            case 10: return std::tanh (x) * 0.6f + std::sin (x * 3.0f) * 0.2f;               // grit
            default: return x > 0 ? std::min (x, 0.8f) : std::max (x * 0.7f, -1.0f);        // crunch
        }
    }

    void filter (const Band& b, FilterUnit& f, float* L, float* R, int k, const float* y0, const float* y1)
    {
        const int type = std::clamp ((int) b.p[fType], 0, 26);
        const float drive = 1.0f + b.p[fDrive] * 4.0f;
        const float st = (b.p[fStereo] - 0.5f) * 2.0f;          // +-1 octave stereo offset
        int stages = 2, kind = 0;                               // kind: 0 lp 1 hp 2 bp 3 notch 4 peak 5 comb+ 6 comb- 7 formant
        if (type <= 4) { kind = 0; stages = type == 0 ? 0 : std::min (4, type == 1 ? 1 : type - 0); if (type == 2) stages = 2; if (type == 3) stages = 3; if (type == 4) stages = 4; }
        else if (type <= 9) { kind = 1; stages = type == 5 ? 0 : std::min (4, type - 5); }
        else if (type <= 12) { kind = 2; stages = type - 9; }
        else if (type == 13) kind = 3;
        else if (type == 14) kind = 4;
        else if (type == 15 || type == 16) kind = 4;
        else if (type == 17) kind = 5;
        else if (type == 18) kind = 6;
        else if (type == 19) kind = 7;
        else { kind = 0; stages = 2; }
        float safe = 1.0f;
        for (int i = 0; i < k; i += 4)
        {
            const float t = (float) std::min (k, i + 4) / (float) k;
            const float cu = u01 (y0[0] + (y1[0] - y0[0]) * t), ru = u01 (y0[1] + (y1[1] - y0[1]) * t);
            const float hz = normToHz (cu);
            const float q = 0.5f + 11.0f * ru * ru;
            safe = 1.0f / (1.0f + 0.09f * std::max (0.0f, q - 0.8f));
            const float hzL = hz * std::exp2 (-st), hzR = hz * std::exp2 (st);
            for (int s = 0; s < 4; ++s) { f.l[s].set (hzL, s == 0 ? q : 0.7071f, sr); f.r[s].set (hzR, s == 0 ? q : 0.7071f, sr); }
            f.ol.setHz (hzL, sr); f.orr.setHz (hzR, sr);
            const int e = std::min (k, i + 4);
            for (int j = i; j < e; ++j)
            {
                float l = drive > 1.01f ? softClip (L[j] * drive) / std::sqrt (drive) : L[j];
                float r = drive > 1.01f ? softClip (R[j] * drive) / std::sqrt (drive) : R[j];
                float bp, hp, bp2, hp2;
                switch (kind)
                {
                    case 0:
                        if (stages == 0) { l = f.ol.lp (l); r = f.orr.lp (r); }
                        else for (int s = 0; s < stages; ++s) { l = f.l[s].tick (l, bp, hp); r = f.r[s].tick (r, bp2, hp2); }
                        l *= safe; r *= safe;
                        break;
                    case 1:
                        if (stages == 0) { l = f.ol.hp (l); r = f.orr.hp (r); }
                        else for (int s = 0; s < stages; ++s) { f.l[s].tick (l, bp, hp); f.r[s].tick (r, bp2, hp2); l = hp; r = hp2; }
                        l *= safe; r *= safe;
                        break;
                    case 2: for (int s = 0; s < stages; ++s) { f.l[s].tick (l, bp, hp); f.r[s].tick (r, bp2, hp2); l = bp * f.l[s].k; r = bp2 * f.r[s].k; } break;
                    case 3: { const float lp = f.l[0].tick (l, bp, hp); const float lp2 = f.r[0].tick (r, bp2, hp2); l = lp + hp; r = lp2 + hp2; break; }
                    case 4: { f.l[0].tick (l, bp, hp); f.r[0].tick (r, bp2, hp2); l += bp * f.l[0].k * 2.0f * ru; r += bp2 * f.r[0].k * 2.0f * ru; break; }
                    case 5: case 6:
                    {
                        const float sign = kind == 5 ? 1.0f : -1.0f, fb = 0.2f + 0.75f * ru;
                        const float dL = std::clamp (sr / hzL, 2.0f, 4000.0f), dR = std::clamp (sr / hzR, 2.0f, 4000.0f);
                        const float cl = f.cl.read (dL), cr = f.cr.read (dR);
                        f.cl.push (l + sign * fb * cl); f.cr.push (r + sign * fb * cr);
                        l = 0.5f * (l + sign * cl); r = 0.5f * (r + sign * cr);
                        break;
                    }
                    default:
                    {   // formant: two band-passes around the cutoff
                        f.l[0].tick (l, bp, hp); f.l[1].tick (l, bp2, hp2); const float a = bp * f.l[0].k + bp2 * f.l[1].k * 0.6f;
                        float b3, h3, b4, h4; f.r[0].tick (r, b3, h3); f.r[1].tick (r, b4, h4); const float c = b3 * f.r[0].k + b4 * f.r[1].k * 0.6f;
                        l = a * 1.5f; r = c * 1.5f;
                        break;
                    }
                }
                L[j] = l; R[j] = r;
            }
        }
    }

    void noise (const Band& b, NoiseUnit& n, float* L, float* R, int k, const float* y0, const float* y1)
    {
        const int kind = (int) b.p[nType];
        if (kind == 0) return;
        const float gain = dbToGain (-48.0f + 54.0f * b.p[nGain]);
        n.hpL.set (normToHz (b.p[nHp]), 0.7071f, sr); n.hpR.set (normToHz (b.p[nHp]), 0.7071f, sr);
        n.lpL.set (normToHz (b.p[nLp]), 0.7071f, sr); n.lpR.set (normToHz (b.p[nLp]), 0.7071f, sr);
        const bool mono = b.p[nMono] > 0.5f;
        for (int i = 0; i < k; ++i)
        {
            const float t = (float) (i + 1) / (float) k;
            const float lu = u01 (y0[0] + (y1[0] - y0[0]) * t);
            const float pu = u01 (y0[1] + (y1[1] - y0[1]) * t);
            const float pitch = std::exp2 ((pu - 0.5f) * 4.0f) * std::exp2 ((b.p[nPitch] - 0.5f) * 2.0f);
            float nl = gen (kind, n, n.rng, n.pinkL, n.brownL, pitch, true);
            float nr = mono ? nl : gen (kind, n, n.rng2, n.pinkR, n.brownR, pitch, false);
            float bp, hp;
            n.hpL.tick (nl, bp, hp); nl = n.lpL.tick (hp, bp, hp);
            n.hpR.tick (nr, bp, hp); nr = n.lpR.tick (hp, bp, hp);
            const float a = lu * lu * gain;
            L[i] += nl * a; R[i] += nr * a;
        }
    }

    float gen (int kind, NoiseUnit& n, Rng& r, float* pk, float& br, float pitch, bool left)
    {
        const float w = r.next();
        auto pink = [&] () {
            pk[0] = 0.99886f * pk[0] + w * 0.0555179f; pk[1] = 0.99332f * pk[1] + w * 0.0750759f; pk[2] = 0.96900f * pk[2] + w * 0.1538520f;
            pk[3] = 0.86650f * pk[3] + w * 0.3104856f; pk[4] = 0.55000f * pk[4] + w * 0.5329522f; pk[5] = -0.7616f * pk[5] - w * 0.0168980f;
            const float o = (pk[0] + pk[1] + pk[2] + pk[3] + pk[4] + pk[5] + pk[6] + w * 0.5362f) * 0.11f; pk[6] = w * 0.115926f; return o; };
        switch (kind)
        {
            case 1: return w * 0.5f;
            case 2: return pink();
            case 3: br = flush (0.98f * br + w * 0.06f); return br * 2.0f;
            case 4: return std::round (w * 3.0f) / 3.0f * 0.4f * (r.uni() < 0.3f * pitch ? 1.0f : 0.3f);          // rough static
            case 5: { if (left) n.ph += 0.3f * pitch / sr; return pink() * (0.6f + 0.4f * std::sin (6.283f * n.ph)); }   // modulated
            case 6: { if (left && r.uni() < 0.0005f * pitch) n.burst = 1.0f; if (left) n.burst *= 0.9995f; return w * n.burst * 0.8f; }  // broken
            case 7:
            {   // bubbling water: random resonant chirps
                if (left) { n.ph2 += (300.0f + 1200.0f * n.crackle) * pitch / sr; if (r.uni() < 0.0004f * pitch) n.crackle = r.uni(); n.burst *= 0.9993f; if (r.uni() < 0.0004f * pitch) n.burst = 0.6f; }
                return std::sin (6.283f * n.ph2) * n.burst * 0.6f + pink() * 0.1f;
            }
            case 8: { const float c = r.uni() < 0.0015f * pitch ? r.next() : 0.0f; return pink() * 0.35f + c * 0.9f; }   // outdoors: soft bed + drops
            case 9: { const float c = r.uni() < 0.01f * pitch ? r.next() : 0.0f; return c * 0.7f + w * 0.05f; }           // fizzy / scrape
            case 10: { const float c = r.uni() < 0.0008f * pitch ? r.next() * 1.2f : 0.0f; return c + pink() * 0.08f; }  // vinyl
            case 11: { if (left) n.ph += 0.7f / sr; return pink() * 0.25f * (0.8f + 0.2f * std::sin (6.283f * n.ph)); }    // tape hiss
            case 12: { if (left) n.ph += 50.0f * pitch / sr; n.ph -= std::floor (n.ph); return (std::sin (6.283f * n.ph) + 0.5f * std::sin (12.566f * n.ph) + 0.25f * std::sin (18.85f * n.ph)) * 0.3f; }  // hum
            case 13: { if (left) n.ph += 60.0f / sr; n.ph -= std::floor (n.ph); return pink() * 0.2f + std::sin (6.283f * n.ph) * 0.05f; }  // preamp
            case 14: { if (left && r.uni() < 0.00012f * pitch) n.burst = 1.0f; if (left) n.burst *= 0.99985f; float bp, hp; n.colL.set (7000.0f, 2.0f, sr); n.colL.tick (w, bp, hp); return hp * n.burst * 0.8f; }  // cymbal
            default: { if (left && r.uni() < 0.0002f * pitch) n.burst = 1.0f; if (left) n.burst *= 0.9993f; return w * n.burst * 0.7f; }   // percussion
        }
    }

    void liquid (const Band& b, LiquidUnit& q, float* L, float* R, int k, const float* y0, const float* y1)
    {
        const int type = (int) b.p[lType];
        if (type == 0) return;
        const float st = (b.p[lStereo] - 0.5f);
        if (type == 1)
        {
            const bool chorus = b.p[lMode] > 0.5f;
            for (int i = 0; i < k; ++i)
            {
                const float t = (float) (i + 1) / (float) k;
                const float cu = u01 (y0[0] + (y1[0] - y0[0]) * t), fb = std::clamp (y0[1] + (y1[1] - y0[1]) * t, -1.0f, 1.0f) * (chorus ? 0.5f : 0.92f);
                const float base = chorus ? (0.005f + 0.03f * cu) : (0.0002f + 0.01f * cu * cu);
                const float dl = base * sr * (1.0f - st * 0.5f), dr = base * sr * (1.0f + st * 0.5f);
                const float wl = q.l.read (dl), wr = q.r.read (dr);
                q.l.push (flush (L[i] + wl * fb)); q.r.push (flush (R[i] + wr * fb));
                L[i] = 0.5f * (L[i] + wl); R[i] = 0.5f * (R[i] + wr);
            }
        }
        else
        {
            static const int stagesTab[4] = { 2, 4, 8, 12 };
            const int ns = stagesTab[std::clamp ((int) b.p[lStages], 0, 3)];
            for (int i = 0; i < k; i += 4)
            {
                const float t = (float) std::min (k, i + 4) / (float) k;
                const float cu = u01 (y0[0] + (y1[0] - y0[0]) * t), fb = std::clamp (y0[1] + (y1[1] - y0[1]) * t, -1.0f, 1.0f) * 0.85f;
                const float hz = 40.0f * std::pow (400.0f, cu);
                for (int s = 0; s < ns; ++s) { q.apL[s].set (hz * std::exp2 (-st), 0.6f, sr); q.apR[s].set (hz * std::exp2 (st), 0.6f, sr); }
                const int e = std::min (k, i + 4);
                for (int j = i; j < e; ++j)
                {
                    float l = L[j] + q.fbL * fb, r = R[j] + q.fbR * fb;
                    for (int s = 0; s < ns; ++s)
                    {
                        float bp, hp; const float lp = q.apL[s].tick (l, bp, hp); l = lp - q.apL[s].k * bp + hp;
                        float bp2, hp2; const float lp2 = q.apR[s].tick (r, bp2, hp2); r = lp2 - q.apR[s].k * bp2 + hp2;
                    }
                    q.fbL = flush (l); q.fbR = flush (r);
                    L[j] = 0.5f * (L[j] + l); R[j] = 0.5f * (R[j] + r);
                }
            }
        }
    }
};

} // namespace ct
