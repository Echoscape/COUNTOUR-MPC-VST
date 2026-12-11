// Reads ShaperBox 3 presets (.fst / .fxp holding "#zip#" + zlib JUCE ValueTree state) into a Contour Model.
// Clean-room reader of the saved parameter layout; no Cableguys code or assets are used.
#pragma once
#include "Inflate.h"
#include "Model.h"
#include <cstdio>
#include <memory>
#include <string>

namespace ct {

struct VNode
{
    std::string type;
    struct Prop { std::string key; int kind; double num; std::string str; };   // kind: 0 none, 1 number, 2 string
    std::vector<Prop> props;
    std::vector<std::unique_ptr<VNode>> kids;

    const Prop* prop (const char* k) const { for (auto& p : props) if (p.key == k) return &p; return nullptr; }
    std::string id() const { const Prop* p = prop ("id"); return p && p->kind == 2 ? p->str : std::string(); }
    const VNode* child (const char* idv) const { for (auto& c : kids) if (c->id() == idv) return c.get(); return nullptr; }
    const VNode* childType (const char* t) const { for (auto& c : kids) if (c->type == t) return c.get(); return nullptr; }
    double num (double def = 0) const { const Prop* p = prop ("value"); return p && p->kind == 1 ? p->num : def; }
    std::string text() const { const Prop* p = prop ("value"); return p && p->kind == 2 ? p->str : std::string(); }
    double childNum (const char* idv, double def = 0) const { const VNode* c = child (idv); return c ? c->num (def) : def; }
};

class VTParser
{
public:
    VTParser (const uint8_t* d, size_t n) : d (d), n (n) {}
    std::unique_ptr<VNode> parse() { auto r = node (0); return bad ? nullptr : std::move (r); }

private:
    const uint8_t* d; size_t n; size_t at = 0; bool bad = false;
    long long cint()
    {
        if (at >= n) { bad = true; return 0; }
        int k = d[at++]; const bool neg = k & 0x80; k &= 0x7f;
        if (k > 8 || at + (size_t) k > n) { bad = true; return 0; }
        unsigned long long v = 0;
        for (int i = 0; i < k; ++i) v |= (unsigned long long) d[at + (size_t) i] << (8 * i);
        at += (size_t) k;
        return neg ? -(long long) v : (long long) v;
    }
    std::string cstr()
    {
        size_t e = at;
        while (e < n && d[e]) ++e;
        if (e >= n) { bad = true; return {}; }
        std::string s ((const char*) d + at, e - at); at = e + 1; return s;
    }
    void var (VNode::Prop& p)
    {
        const long long size = cint();
        if (bad || size < 0 || at + (size_t) size > n) { bad = true; return; }
        p.kind = 0;
        if (size == 0) return;
        const uint8_t t = d[at]; const uint8_t* b = d + at + 1; const size_t bl = (size_t) size - 1;
        if (t == 1 && bl >= 4) { int32_t v; std::memcpy (&v, b, 4); p.kind = 1; p.num = v; }
        else if (t == 2) { p.kind = 1; p.num = 1; }
        else if (t == 3) { p.kind = 1; p.num = 0; }
        else if (t == 4 && bl >= 8) { double v; std::memcpy (&v, b, 8); p.kind = 1; p.num = v; }
        else if (t == 6 && bl >= 8) { int64_t v; std::memcpy (&v, b, 8); p.kind = 1; p.num = (double) v; }
        else if (t == 5) { size_t l = bl; while (l && b[l - 1] == 0) --l; p.kind = 2; p.str.assign ((const char*) b, l); }
        at += (size_t) size;
    }
    std::unique_ptr<VNode> node (int depth)
    {
        if (depth > 40) { bad = true; return nullptr; }
        auto v = std::make_unique<VNode>();
        v->type = cstr();
        const long long np = cint();
        if (bad || np < 0 || np > 4096) { bad = true; return v; }
        for (long long i = 0; i < np && ! bad; ++i) { VNode::Prop p; p.key = cstr(); var (p); v->props.push_back (std::move (p)); }
        const long long nk = cint();
        if (bad || nk < 0 || nk > 100000) { bad = true; return v; }
        for (long long i = 0; i < nk && ! bad; ++i) { auto c = node (depth + 1); if (c) v->kids.push_back (std::move (c)); }
        return v;
    }
};

// ---------------------------------------------------------------- mapping
inline int sectionIndex (int m, const std::string& s)
{
    switch (m)
    {
        case mTime: return s == "time" ? 0 : -1;
        case mCrush: return s == "bits" ? 0 : s == "decimate" ? 1 : -1;
        case mFilter: return s == "cutoff" ? 0 : s == "resonance" ? 1 : -1;
        case mPan: return s == "pan" ? 0 : -1;
        case mReverb: return s == "send" ? 0 : s == "volume" ? 1 : -1;
        case mVolume: return s == "volume" ? 0 : -1;
        case mDelay: return s == "time" ? 0 : s == "feed" ? 1 : s == "send" ? 2 : s == "volume" ? 3 : -1;
        case mWidth: return s == "width" ? 0 : -1;
        case mNoise: return s == "volume" ? 0 : s == "pitch" ? 1 : -1;
        case mDrive: return s == "drive" ? 0 : -1;
        case mDynamics: return s == "dynamics" ? 0 : -1;
        case mLiquid: return s == "center" ? 0 : s == "feedback" ? 1 : -1;
        case mPitch: return s == "pitch" ? 0 : s == "formant" ? 1 : -1;
        case mShift: return s == "shift" ? 0 : s == "feedback" ? 1 : -1;
        default: return -1;
    }
}

inline int moduleFromState (const std::string& t)
{
    static const char* n[kModules] = { "TimeState", "CrushState", "FilterState", "PanState", "ReverbState", "VolumeState", "DelayState",
                                       "WidthState", "NoiseState", "DriveState", "DynamicsState", "LiquidState", "OscilloscopeState",
                                       "ShiftState", "LimiterState", "PitchState" };
    for (int i = 0; i < kModules; ++i) if (t == n[i]) return i;
    return -1;
}

// noise sources are re-synthesised by category (no sample files are used)
inline int noiseKind (const std::string& f)
{
    auto has = [&] (const char* s) { return f.find (s) != std::string::npos; };
    if (f.empty() || has ("Off 0")) return 0;
    if (has ("1 NOISE/1 Basic")) return has ("Pink") ? 2 : has ("Brown") ? 3 : 1;
    if (has ("1 NOISE/2")) return 5;
    if (has ("1 NOISE/3")) return 4;
    if (has ("1 NOISE/4")) return 6;
    if (has ("ORGANIC/4")) return 7;
    if (has ("ORGANIC/3") || has ("ORGANIC/5")) return 8;
    if (has ("ORGANIC")) return 9;
    if (has ("Vinyl")) return 10;
    if (has ("Tape")) return 11;
    if (has ("Hum")) return 12;
    if (has ("ANALOGUE")) return 13;
    if (has ("CYMBAL")) return 14;
    if (has ("PERCUSSION")) return 15;
    return 1;
}

inline int reverbKind (const std::string& f)
{
    auto has = [&] (const char* s) { return f.find (s) != std::string::npos; };
    if (f.empty() || has ("Off 0")) return 0;
    if (has ("02 EPIC")) return 2;
    if (has ("03 SPECIAL")) return 3;
    if (has ("04 MECHANICAL")) return 4;
    if (has ("05 ROOM")) return 5;
    return 1;
}

inline float neutralY (int m, int s)
{
    switch (m)
    {
        case mFilter: return s == 1 ? -1.0f : 1.0f;
        case mPan: case mWidth: case mLiquid: case mPitch: case mDelay: return 0.0f;
        case mNoise: return s == 1 ? 0.0f : 1.0f;
        case mDrive: case mShift: return -1.0f;
        default: return 1.0f;
    }
}

inline void readLfo (const VNode* l, Lfo& o, float emptyY)
{
    if (! l) return;
    o.pts.clear();
    if (const VNode* w = l->child ("wave"))
        if (const VNode* pts = w->child ("points"))
            for (auto& p : pts->kids)
            {
                if ((int) o.pts.size() >= kMaxPoints) break;
                Point q;
                q.x = (float) std::clamp (p->childNum ("x") / 8192.0, 0.0, 1.0);
                q.y = (float) std::clamp (p->childNum ("y", 1.0), -1.0, 1.0);
                q.f = (uint8_t) std::clamp ((int) p->childNum ("factor", 3), 1, 3);
                o.pts.push_back (q);
            }
    if (o.pts.empty()) o.pts.push_back ({ 0.0f, emptyY, 3 });
    std::stable_sort (o.pts.begin(), o.pts.end(), [] (const Point& a, const Point& b) { return a.x < b.x; });
    o.length = std::clamp ((int) l->childNum ("length", 15), 0, 23);
    o.speed = (float) l->childNum ("speed", 0.5);
    o.timing = (int) l->childNum ("timingMode", 0);
    o.trigger = (int) l->childNum ("triggerMode", 0);
    o.trigSource = (int) l->childNum ("triggerSource", 0);
    o.smoothing = (float) l->childNum ("smoothing", 0.0);
    o.oneShotEnd = (float) l->childNum ("oneShotEndPhase", 0.9844);
}

inline void readEnv (const VNode* e, EnvF& o)
{
    if (! e) return;
    o.active = e->childNum ("active") > 0.5;
    o.mode = (int) e->childNum ("mode"); o.depth = (int) e->childNum ("depth");
    o.threshold = (float) e->childNum ("threshold"); o.amount = (float) e->childNum ("amount", 0.5);
    o.attack = (float) e->childNum ("attack", 0.1); o.hold = (float) e->childNum ("hold");
    o.release = (float) e->childNum ("release", 0.2); o.knee = (float) e->childNum ("knee");
    o.offset = (float) e->childNum ("offset", 0.5); o.makeup = (float) e->childNum ("makeup");
    o.autoRelease = e->childNum ("autoRelease", 1) > 0.5; o.autoMakeup = e->childNum ("autoMakeup") > 0.5;
    o.hp = (float) e->childNum ("hpCutoff"); o.lp = (float) e->childNum ("lpCutoff", 1);
}

inline void readScalars (int m, const VNode* b, Band& o)
{
    auto g = [&] (const char* k, double def) { return (float) b->childNum (k, def); };
    switch (m)
    {
        case mTime: o.p[tMaxDelay] = g ("delayTimeMax", 0); o.p[tStepMode] = g ("stepMode", 0); break;
        case mCrush: o.p[cDither] = g ("dither", 0); o.p[cJitter] = g ("jitter", 0); o.p[cDamp] = g ("damp", 0); o.p[cDcOffset] = g ("bitsDcOffset", 0); o.p[cTreble] = g ("treble", 1); break;
        case mFilter: o.p[fType] = g ("typeWithoutBypass", 2); o.p[fDrive] = g ("drive", 0.18); o.p[fStereo] = g ("stereoOffset", 0.5); o.p[fClip] = g ("clippingCurve", 0); break;
        case mPan: o.p[panMode] = g ("panMode", 0); o.p[panHaasMix] = g ("haasMix", 0); o.p[panHaasTime] = g ("haasTime", 0.36); break;
        case mReverb:
        {
            o.p[rDecay] = g ("decayTime", 1); o.p[rPre] = g ("delayTime", 0); o.p[rStretch] = g ("stretchFactor", 0.5); o.p[rWidth] = g ("width", 0.5);
            o.p[rGated] = g ("gatedMode", 0);
            const VNode* f = b->child ("impulseResponseFile");
            o.p[rKind] = (float) reverbKind (f ? f->text() : std::string());
            break;
        }
        case mVolume: o.p[vGain] = g ("gain", 0.5); break;
        case mDelay: o.p[dTime] = g ("delayTimeCenter", 7); o.p[dFeedback] = g ("feedback", 0.5); o.p[dPingPong] = g ("pingPong", 0); o.p[dStereo] = g ("stereoOffset", 0.5); o.p[dMod] = g ("modulationIntensity", 0.5); break;
        case mWidth: o.p[wGain] = g ("gain", 0.5); break;
        case mNoise:
        {
            const VNode* f = b->child ("file");
            o.p[nType] = (float) noiseKind (f ? f->text() : std::string());
            o.p[nGain] = g ("gain", 0.8); o.p[nHp] = g ("hpCutoff", 0.25); o.p[nLp] = g ("lpCutoff", 1); o.p[nMono] = g ("isMono", 1); o.p[nPitch] = g ("pitch", 0.5);
            break;
        }
        case mDrive: o.p[gStyle] = g ("style", 0); o.p[gIn] = g ("inputGain", 0.5); o.p[gOut] = g ("outputGain", 0.5); o.p[gTone] = g ("tone", 0.5);
                     o.p[gAccent] = g ("accent", 0.5); o.p[gPush] = g ("push", 0); o.p[gGrip] = g ("grip", 0); break;
        case mLiquid: o.p[lType] = g ("typeWithBypass", 1); o.p[lMode] = g ("mode", 0); o.p[lStages] = g ("phaserStages", 2); o.p[lStereo] = g ("stereoOffset", 0.5); break;
        case mPitch: o.p[piGrain] = g ("grainSizeCyclic", 0.5); o.p[piFill] = g ("fillGaps", 0); break;
        default: break;
    }
}

// Returns an empty string on success, otherwise a short reason.
inline std::string importShaperBox (const uint8_t* data, size_t size, Model& out, const std::string& name)
{
    static const char tag[] = "#zip#";
    const uint8_t* hit = nullptr;
    for (size_t i = 0; i + 6 <= size; ++i) if (std::memcmp (data + i, tag, 5) == 0 && data[i + 5] == 0) { hit = data + i + 6; break; }
    if (! hit) return "not a ShaperBox preset";
    std::vector<uint8_t> raw;
    if (! Inflater::zlib (hit, size - (size_t) (hit - data), raw, 16u << 20) || raw.empty()) return "damaged data";
    auto root = VTParser (raw.data(), raw.size()).parse();
    if (! root || root->type != "PluginState") return "unreadable state";
    if (const VNode* meta = root->child ("metaData"))
        if (const VNode* pn = meta->child ("productName"))
            if (pn->text() != "ShaperBox3") return "ShaperBox 2 preset (not supported)";

    Model m;
    m.name = name;
    for (auto& c : root->kids)
    {
        if (c->id() == "masterMix") m.masterMix = (float) c->num (1.0);
        if (c->id() == "audioTriggering") m.trigThreshold = (float) c->childNum ("threshold", 0.088);
        if (c->id() == "moduleSlots")
        {
            int k = 0; bool seen[kModules] = {};
            for (auto& s : c->kids)
            {
                const int v = (int) s->num (-1);
                if (v >= 0 && v < kModules && k < kModules && ! seen[v]) { m.order[(size_t) k++] = v; seen[v] = true; }
            }
            for (int v = 0; v < kModules; ++v) if (! seen[v] && k < kModules) m.order[(size_t) k++] = v;
        }
        const int mi = moduleFromState (c->type);
        if (mi < 0) continue;
        Module& mo = m.mod[(size_t) mi];
        mo.on = c->childNum ("on") > 0.5;
        if (const VNode* sp = c->child ("split"))
        {
            mo.lowX = (float) sp->childNum ("lowFrequencyParameter", 0); mo.highX = (float) sp->childNum ("highFrequencyParameter", 1);
            mo.lowSlope = (int) sp->childNum ("lowSlope"); mo.highSlope = (int) sp->childNum ("highSlope");
        }
        const VNode* bands = c->child ("bands");
        if (! bands) continue;
        int bi = 0;
        for (auto& b : bands->kids)
        {
            if (bi >= kBands) break;
            Band& bo = mo.band[(size_t) bi++];
            bo.mix = (float) b->childNum ("mix", 1.0);
            readScalars (mi, b.get(), bo);
            for (auto& s : b->kids)
            {
                if (s->type != "SectionState" && s->type != "SectionEnvState") continue;
                const int si = sectionIndex (mi, s->id());
                if (si < 0 || si >= kSections) continue;
                readLfo (s->childType ("LfoState"), bo.sec[(size_t) si].lfo, neutralY (mi, si));
                readEnv (s->childType ("ShaperBoxEnvelopeFollowerState"), bo.sec[(size_t) si].env);
            }
        }
    }
    out = std::move (m);
    return {};
}

} // namespace ct
