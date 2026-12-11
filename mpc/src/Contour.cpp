// CONTOUR for the MPC (standalone) by ECHOSCAPE - multi-band curve-shaping effect.
//
// Draw a curve, it moves a parameter in time with the beat: volume, time (stutter / tape stop / half-time),
// filter, pan, width, drive, crush, liquid (flanger / chorus / phaser), noise, reverb, pitch and dynamics,
// each split into up to three frequency bands. Loads ShaperBox 3 presets (.fst / .fxp) straight from the
// MPC drive, plus Contour's own presets (.ctm) and an original factory bank.

#include "mpc_plugin.h"
#include "core/Engine.h"
#include "core/Factory.h"
#include "core/SbxImport.h"
#include "PresetLib.h"
#include "Vis.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <dirent.h>
#include <memory>
#include <mutex>
#include <sys/stat.h>
#include <thread>

using namespace ct;

namespace {

constexpr int kEdit = 12, kNodes = 16, kCols = 32, kMaxPreset = 4096;
const int kEditMods[kEdit] = { mVolume, mTime, mFilter, mPan, mWidth, mDrive, mCrush, mLiquid, mNoise, mReverb, mPitch, mDynamics };

std::vector<std::string> numbers (int n) { std::vector<std::string> v; for (int i = 0; i < n; ++i) v.push_back (std::to_string (i)); return v; }

const std::vector<std::string>& filterTypeNames()
{
    static const std::vector<std::string> v = { "LP 6", "LP 12", "LP 24", "LP 36", "LP 48", "HP 6", "HP 12", "HP 24", "HP 36", "HP 48",
        "BP 12", "BP 24", "BP 36", "Notch", "Peak", "Shelf Low", "Shelf High", "Comb +", "Comb -", "Formant", "LP Ladder", "LP Warm",
        "LP Soft", "LP Deep", "LP Bright", "LP Vintage", "LP Mod" };
    return v;
}
const std::vector<std::string>& driveStyleNames()
{
    static const std::vector<std::string> v = { "Warm", "Soft", "Hard", "Fold", "Diode", "Rectify", "Sine", "Tape", "Fuzz", "Overdrive", "Grit", "Crunch" };
    return v;
}
const std::vector<std::string>& noiseNames()
{
    static const std::vector<std::string> v = { "Off", "White", "Pink", "Brown", "Static", "Swirl", "Broken", "Bubbles", "Outdoors", "Fizz",
                                                "Vinyl", "Tape Hiss", "Hum", "Preamp", "Cymbal", "Shaker" };
    return v;
}
const std::vector<std::string>& waveNames()
{
    static const std::vector<std::string> v = { "-", "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Pump", "Gate 1/16", "Ramp Up",
                                                "Ramp Down", "Random Steps", "Flat Top", "Flat Middle", "Flat Bottom", "Invert", "Reverse" };
    return v;
}

struct Entry { std::string path, name; int factory = -1; };
struct BankInfo { std::string name; std::vector<Entry> items; };

bool hasExt (const std::string& n, const char* e) { const std::string l = plib::lower (n); const size_t k = std::strlen (e); return l.size() > k && l.compare (l.size() - k, k, e) == 0; }

void scanBanks (const std::string& dir, const std::string& label, std::vector<BankInfo>& out, int depth = 0)
{
    if (depth > 4 || out.size() > 600) return;
    DIR* d = opendir (dir.c_str());
    if (! d) return;
    std::vector<std::string> files, dirs;
    while (dirent* e = readdir (d))
    {
        const std::string n = e->d_name;
        if (n.empty() || n[0] == '.' || n == "__MACOSX") continue;
        const std::string full = dir + "/" + n;
        struct stat st {};
        if (stat (full.c_str(), &st) != 0) continue;
        if (S_ISDIR (st.st_mode)) dirs.push_back (full);
        else if (hasExt (n, ".fst") || hasExt (n, ".fxp") || hasExt (n, ".ctm")) files.push_back (full);
    }
    closedir (d);
    std::sort (files.begin(), files.end(), plib::lessCI);
    std::sort (dirs.begin(), dirs.end(), plib::lessCI);
    if (! files.empty())
    {
        BankInfo b; b.name = label;
        for (auto& f : files) if ((int) b.items.size() < kMaxPreset) b.items.push_back ({ f, plib::stem (f) });
        out.push_back (std::move (b));
    }
    for (auto& s : dirs) scanBanks (s, plib::baseName (s), out, depth + 1);
}

} // namespace

class Contour : public mpc::Plugin
{
public:
    Contour() : mpc::Plugin (makeInfo())
    {
        factory = factoryPresets();
        BankInfo fb; fb.name = "Factory";
        for (int i = 0; i < (int) factory.size(); ++i) fb.items.push_back ({ std::string(), factory[(size_t) i].name, i });
        banks.push_back (std::move (fb));

        pPreset = addParam (mpc::intParam ("preset", "Preset", 0, kMaxPreset - 1, 0));
        pBank = addParam (mpc::intParam ("bank", "Bank", 0, 600, 0));
        pMaster = addParam (mpc::floatParam ("master_mix", "Master Mix", 0, 100, 100, "%", 0));
        pOutput = addParam (mpc::floatParam ("output", "Output", -24, 12, 0, "dB", 1));
        std::vector<std::string> mods; for (int m : kEditMods) mods.push_back (moduleName (m));
        pEditMod = addParam (mpc::choiceParam ("edit_module", "Edit Module", mods, 0));
        pEditBand = addParam (mpc::choiceParam ("edit_band", "Edit Band", { "Low", "Mid", "High" }, 1));
        pEditSec = addParam (mpc::intParam ("edit_section", "Edit Section", 0, kSections - 1, 0));
        pLowX = addParam (mpc::floatParam ("low_split", "Low Split", 0, 100, 0, "%", 0));
        pHighX = addParam (mpc::floatParam ("high_split", "High Split", 0, 100, 100, "%", 0));
        for (int i = 0; i < kEdit; ++i)
        {
            const std::string n = moduleName (kEditMods[i]);
            pOn[i] = addParam (mpc::boolParam (keep (plib::lower (n) + "_on"), keep (n + " On"), false));
            pMix[i] = addParam (mpc::floatParam (keep (plib::lower (n) + "_mix"), keep (n + " Mix"), 0, 100, 100, "%", 0));
        }
        // the curve being edited (Edit Module / Band / Section)
        pBandMix = addParam (mpc::floatParam ("band_mix", "Band Mix", 0, 100, 100, "%", 0));
        pLength = addParam (mpc::intParam ("length", "Length", 0, 23, 15));
        pSpeed = addParam (mpc::floatParam ("speed", "Speed", 0, 100, 50, "%", 0));
        pSync = addParam (mpc::choiceParam ("sync", "Sync", { "Tempo", "Free" }, 0));
        pTrigger = addParam (mpc::choiceParam ("trigger", "Trigger", { "Loop", "Retrigger", "One-Shot" }, 0));
        pTrigSrc = addParam (mpc::choiceParam ("trig_source", "Trig Source", { "Audio", "MIDI/Audio" }, 0));
        pSmooth = addParam (mpc::floatParam ("smooth", "Smooth", 0, 100, 0, "%", 0));
        pEnvOn = addParam (mpc::boolParam ("env_on", "Env On", false));
        pEnvMode = addParam (mpc::choiceParam ("env_mode", "Env Mode", { "Push", "Follow" }, 0));
        pEnvAmt = addParam (mpc::floatParam ("env_amount", "Env Amount", -100, 100, 0, "%", 0));
        pEnvThr = addParam (mpc::floatParam ("env_threshold", "Env Threshold", -60, 0, -60, "dB", 0));
        pEnvAtk = addParam (mpc::floatParam ("env_attack", "Env Attack", 0, 100, 10, "%", 0));
        pEnvRel = addParam (mpc::floatParam ("env_release", "Env Release", 0, 100, 20, "%", 0));
        pShape = addParam (mpc::choiceParam ("node_shape", "Node Shape", { "Step", "Linear", "Smooth" }, 1));
        pWave = addParam (mpc::choiceParam ("wave", "Wave", waveNames(), 0));
        for (int i = 0; i < kNodes; ++i) pNode[i] = addParam (mpc::intParam (keep ("node_" + std::to_string (i + 1)), keep ("Node " + std::to_string (i + 1)), 0, 16, 16));
        // module settings (Edit Band of each module)
        pFType = addParam (mpc::choiceParam ("filter_type", "Filter Type", filterTypeNames(), 2));
        pFDrive = addParam (mpc::floatParam ("filter_drive", "Filter Drive", 0, 100, 18, "%", 0));
        pFStereo = addParam (mpc::floatParam ("filter_stereo", "Filter Stereo", -100, 100, 0, "%", 0));
        pDStyle = addParam (mpc::choiceParam ("drive_style", "Drive Style", driveStyleNames(), 0));
        pDIn = addParam (mpc::floatParam ("drive_in", "Drive In", -12, 12, 0, "dB", 1));
        pDOut = addParam (mpc::floatParam ("drive_out", "Drive Out", -12, 12, 0, "dB", 1));
        pDTone = addParam (mpc::floatParam ("drive_tone", "Drive Tone", -100, 100, 0, "%", 0));
        pCTreble = addParam (mpc::floatParam ("crush_treble", "Crush Treble", 0, 100, 100, "%", 0));
        pCJitter = addParam (mpc::floatParam ("crush_jitter", "Crush Jitter", 0, 100, 0, "%", 0));
        pLType = addParam (mpc::choiceParam ("liquid_type", "Liquid Type", { "Off", "Flange/Chorus", "Phaser" }, 1));
        pLMode = addParam (mpc::choiceParam ("liquid_mode", "Liquid Mode", { "Flanger", "Chorus" }, 0));
        pLStages = addParam (mpc::choiceParam ("liquid_stages", "Liquid Stages", { "2", "4", "8", "12" }, 2));
        pLStereo = addParam (mpc::floatParam ("liquid_stereo", "Liquid Stereo", -100, 100, 0, "%", 0));
        pPanMode = addParam (mpc::choiceParam ("pan_mode", "Pan Mode", { "Balance", "Stereo", "Balance 2", "Mono Pan", "Balance 3" }, 0));
        pHaasMix = addParam (mpc::floatParam ("haas_mix", "Haas Mix", 0, 100, 0, "%", 0));
        pHaasTime = addParam (mpc::floatParam ("haas_time", "Haas Time", 0, 100, 36, "%", 0));
        pVolGain = addParam (mpc::floatParam ("volume_gain", "Volume Gain", -24, 24, 0, "dB", 1));
        pWidGain = addParam (mpc::floatParam ("width_gain", "Width Gain", -12, 12, 0, "dB", 1));
        pNType = addParam (mpc::choiceParam ("noise_type", "Noise Type", noiseNames(), 0));
        pNLevel = addParam (mpc::floatParam ("noise_level", "Noise Level", 0, 100, 80, "%", 0));
        pNHp = addParam (mpc::floatParam ("noise_hp", "Noise HP", 0, 100, 25, "%", 0));
        pNLp = addParam (mpc::floatParam ("noise_lp", "Noise LP", 0, 100, 100, "%", 0));
        pNMono = addParam (mpc::boolParam ("noise_mono", "Noise Mono", true));
        pRType = addParam (mpc::choiceParam ("reverb_type", "Reverb Type", { "Off", "Hall", "Epic", "Special", "Spring", "Room" }, 1));
        pRDecay = addParam (mpc::floatParam ("reverb_decay", "Reverb Decay", 0, 100, 60, "%", 0));
        pRPre = addParam (mpc::floatParam ("reverb_pre", "Reverb Pre", 0, 100, 0, "%", 0));
        pRSize = addParam (mpc::floatParam ("reverb_size", "Reverb Size", 0, 100, 50, "%", 0));
        pRWidth = addParam (mpc::floatParam ("reverb_width", "Reverb Width", 0, 100, 50, "%", 0));
        pRGate = addParam (mpc::boolParam ("reverb_gate", "Reverb Gate", false));
        pTRange = addParam (mpc::choiceParam ("time_range", "Time Range", { "x1", "x2", "x4", "x1/2", "x1/4", "x8", "x16", "x1/8" }, 0));
        pPGrain = addParam (mpc::floatParam ("pitch_grain", "Pitch Grain", 0, 100, 50, "%", 0));
        pSave = addParam (mpc::boolParam ("save", "Save Preset", false));
        // visuals (display only)
        auto vis = [&] (const std::string& id, const std::string& name, int steps)
        { auto p = mpc::choiceParam (keep (id), keep (name), numbers (steps), 0); p.automatable = false; return addParam (p); };
        pVisCol = vis ("vis_col_1", "Vis Col 1", 17);
        for (int i = 1; i < kCols; ++i) vis ("vis_col_" + std::to_string (i + 1), "Vis Col " + std::to_string (i + 1), 17);
        pVisHead = vis ("vis_head", "Vis Head", kCols + 1);
        pVisMod = vis ("vis_mod_1", "Vis Mod 1", 9);
        for (int i = 1; i < kEdit; ++i) vis ("vis_mod_" + std::to_string (i + 1), "Vis Mod " + std::to_string (i + 1), 9);
        pVisIn = vis ("vis_in", "Vis In", 16);
        pVisOut = vis ("vis_out", "Vis Out", 16);
        for (int& v : lastVis) v = -1;

        // start on the first factory preset
        work = factory[0];
        publish();
        shadow.assign ((size_t) numParams(), 0.0f);
        refreshSelection();
        snapshotShadow();
        worker = std::thread ([this] { workerLoop(); });
    }

    ~Contour() override
    {
        { std::lock_guard<std::mutex> l (wakeMutex); quit = true; }
        wake.notify_all();
        if (worker.joinable()) worker.join();
    }

    void prepare (double sampleRate, int) override
    {
        sr = sampleRate;
        engine.prepare (sr);
        limRel = (float) (1.0 - std::exp (-1.0 / (0.12 * sr))); limEnv = 0;
        mIn[0].prepare (sr); mIn[1].prepare (sr); mOut[0].prepare (sr); mOut[1].prepare (sr); clock.prepare (sr);
    }
    void reset() override { engine.reset(); clock.holdFor (sr, 2.0); }

    void process (mpc::ProcessContext& ctx) override
    {
        if (ctx.numOutputs < 2) return;
        const int n = ctx.numFrames;
        float* L = ctx.outputs[0]; float* R = ctx.outputs[1];
        const float* inL = (ctx.inputs && ctx.numInputs > 0 && ctx.inputs[0]) ? ctx.inputs[0] : L;
        const float* inR = (ctx.inputs && ctx.numInputs > 1 && ctx.inputs[1]) ? ctx.inputs[1] : inL;
        for (int i = 0; i < n; ++i) { const float l = inL[i], r = inR[i]; mIn[0].push (l); mIn[1].push (r); L[i] = l; R[i] = r; }
        const auto& t = ctx.transport;
        engine.setClock (t.valid && t.playing && t.ppqValid, t.ppqValid ? t.ppqPos : 0.0, (t.valid && t.tempoValid) ? t.bpm : 120.0);
        for (int e = 0; e < ctx.numMidiEvents; ++e) if (ctx.midi[e].isNoteOn()) engine.midiTrigger();
        engine.process (L, R, n);
        const float g = dbToGain (get (pOutput));
        for (int i = 0; i < n; ++i)
        {
            float l = L[i] * g, r = R[i] * g;
            const float pk = std::max (std::fabs (l), std::fabs (r));     // safety limiter: presets can stack gain
            limEnv = pk > limEnv ? pk : limEnv + (pk - limEnv) * limRel;
            if (limEnv > 0.97f) { const float k = 0.97f / limEnv; l *= k; r *= k; }
            L[i] = l; R[i] = r; mOut[0].push (l); mOut[1].push (r);
        }
        if (clock.tick (n)) updateVisuals();
    }

    void parameterChanged (int index, float) override { if (index < pVisCol) { lastPoke = std::chrono::steady_clock::now(); poke(); } }

    bool formatValue (int index, float plain, std::string& out) override
    {
        const int v = (int) std::lround (plain);
        if (index == pPreset)
        {
            std::lock_guard<std::mutex> l (libMutex);
            const int b = std::clamp (getInt (pBank), 0, (int) banks.size() - 1);
            const auto& it = banks[(size_t) b].items;
            if (it.empty()) { out = "-"; return true; }
            out = std::to_string (std::min (v, (int) it.size() - 1) + 1) + " " + it[(size_t) std::min (v, (int) it.size() - 1)].name;
            if (! status.empty()) out += "  (" + status + ")";
            return true;
        }
        if (index == pBank) { std::lock_guard<std::mutex> l (libMutex); out = banks[(size_t) std::clamp (v, 0, (int) banks.size() - 1)].name; return true; }
        if (index == pEditSec) { const int m = kEditMods[std::clamp (getInt (pEditMod), 0, kEdit - 1)]; out = v < numSections (m) ? sectionName (m, v) : "-"; return true; }
        if (index == pLength) { out = lengthName (v); return true; }
        if (index == pLowX || index == pHighX)
        {
            if ((index == pLowX && plain <= 0.05f) || (index == pHighX && plain >= 99.95f)) { out = "Off"; return true; }
            const float hz = normToHz (plain / 100.0f);
            char b[32]; std::snprintf (b, sizeof b, hz < 1000 ? "%.0f Hz" : "%.1f kHz", hz < 1000 ? hz : hz / 1000.0f); out = b; return true;
        }
        if (index == pSpeed) { char b[32]; std::snprintf (b, sizeof b, "x%.2f", std::exp2 ((plain / 100.0f - 0.5f) * 4.0f)); out = std::fabs (plain - 50) < 0.3f ? "x1" : b; return true; }
        if (index >= pNode[0] && index <= pNode[kNodes - 1]) { char b[16]; std::snprintf (b, sizeof b, "%+d%%", (int) std::lround ((plain / 8.0f - 1.0f) * 100)); out = b; return true; }
        return false;
    }

    void saveExtraState (std::vector<uint8_t>& out) override
    {
        std::lock_guard<std::mutex> l (workMutex);
        if (pendingState) { work = std::move (*pendingState); pendingState.reset(); publish(); snapshotShadow(); }
        step (true);                                   // bring the model up to date with the params
        out.assign ({ 'C', 'T', 'S', '1' });
        saveModel (work, out);
    }
    void loadExtraState (const uint8_t* d, size_t size) override
    {
        if (size < 8 || std::memcmp (d, "CTS1", 4) != 0) return;
        Model m;
        if (! loadModel (d + 4, size - 4, m)) return;
        {
            std::lock_guard<std::mutex> l (workMutex);
            pendingState = std::make_unique<Model> (std::move (m));
        }
        clock.holdFor (sr, 2.0);
        poke();
    }

    // offline tests
    void waitIdle() { for (int i = 0; i < 300 && busy.load(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (10)); std::this_thread::sleep_for (std::chrono::milliseconds (80)); }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = "Contour";
        info.vendor = "ECHOSCAPE";
        info.uniqueId = MPC_FOURCC ('E', 'C', 'c', 't');
        info.version = 1000;
        info.isInstrument = false;
        info.numInputs = 2; info.numOutputs = 2;
        info.wantsMidi = true;
        info.tailSamples = 44100 * 4;
        return info;
    }
    std::vector<std::unique_ptr<std::string>> strings;
    const char* keep (const std::string& s) { strings.push_back (std::make_unique<std::string> (s)); return strings.back()->c_str(); }

    void poke() { wake.notify_all(); }

    // -------------------------------------------------------- model publishing
    void publish()
    {
        auto p = std::make_shared<const Model> (work);
        engine.setModel (p.get());
        const auto now = std::chrono::steady_clock::now();
        live.push_back ({ p, now });
        // keep the last few (the audio thread may still be inside an older one for one block)
        while (live.size() > 1 && now - live.front().when > std::chrono::seconds (2)) live.erase (live.begin());
    }

    // -------------------------------------------------------- selection <-> params
    int editMod() { return kEditMods[std::clamp (getInt (pEditMod), 0, kEdit - 1)]; }
    int editBand() { return std::clamp (getInt (pEditBand), 0, 2); }
    int editSec() { return std::clamp (getInt (pEditSec), 0, numSections (editMod()) - 1); }
    Section& selSection() { return work.mod[(size_t) editMod()].band[(size_t) editBand()].sec[(size_t) editSec()]; }
    // the selection the user was looking at when the pending edits were made
    int tgtMod = mVolume, tgtBand = 1, tgtSec = 0;
    Section& tgtSection() { return work.mod[(size_t) tgtMod].band[(size_t) tgtBand].sec[(size_t) tgtSec]; }

    void setQuiet (int idx, float v) { set (idx, v); }

    void refreshSelection()
    {
        const int m = editMod(), b = editBand();
        const Module& mo = work.mod[(size_t) m];
        const Band& band = mo.band[(size_t) b];
        const Section& s = selSection();
        setQuiet (pLowX, mo.lowX * 100.0f); setQuiet (pHighX, mo.highX * 100.0f);
        setQuiet (pBandMix, band.mix * 100.0f);
        setQuiet (pLength, (float) s.lfo.length); setQuiet (pSpeed, (s.lfo.speed <= 0.0f ? 0.5f : s.lfo.speed) * 100.0f);
        setQuiet (pSync, (float) std::clamp (s.lfo.timing, 0, 1)); setQuiet (pTrigger, (float) std::clamp (s.lfo.trigger, 0, 2));
        setQuiet (pTrigSrc, (float) std::clamp (s.lfo.trigSource, 0, 1)); setQuiet (pSmooth, s.lfo.smoothing * 100.0f);
        setQuiet (pEnvOn, s.env.active ? 1.0f : 0.0f); setQuiet (pEnvMode, (float) std::clamp (s.env.mode, 0, 1));
        setQuiet (pEnvAmt, (s.env.amount * 2.0f - 1.0f) * 100.0f); setQuiet (pEnvThr, -60.0f + 60.0f * s.env.threshold);
        setQuiet (pEnvAtk, s.env.attack * 100.0f); setQuiet (pEnvRel, s.env.release * 100.0f);
        int holds = 0, smooths = 0;
        for (const Point& p : s.lfo.pts) { holds += p.f == 2; smooths += p.f == 1; }
        const int np = (int) s.lfo.pts.size();
        setQuiet (pShape, np > 1 && holds * 2 > np ? 0.0f : (np > 1 && smooths * 2 > np ? 2.0f : 1.0f));
        for (int i = 0; i < kNodes; ++i)
            setQuiet (pNode[i], (float) std::clamp ((int) std::lround ((evalCurve (s.lfo.pts, (i + 0.5f) / kNodes) + 1.0f) * 8.0f), 0, 16));
        for (int i = 0; i < kEdit; ++i)
        {
            setQuiet (pOn[i], work.mod[(size_t) kEditMods[i]].on ? 1.0f : 0.0f);
            setQuiet (pMix[i], work.mod[(size_t) kEditMods[i]].userMix * 100.0f);
        }
        setQuiet (pMaster, work.masterMix * 100.0f);
        // module settings for the Edit Band
        auto P = [&] (int mod, int k) { return work.mod[(size_t) mod].band[(size_t) b].p[(size_t) k]; };
        setQuiet (pFType, std::clamp (P (mFilter, fType), 0.0f, 26.0f)); setQuiet (pFDrive, P (mFilter, fDrive) * 100.0f); setQuiet (pFStereo, (P (mFilter, fStereo) - 0.5f) * 200.0f);
        setQuiet (pDStyle, std::clamp (P (mDrive, gStyle), 0.0f, 11.0f)); setQuiet (pDIn, (P (mDrive, gIn) - 0.5f) * 24.0f);
        setQuiet (pDOut, (P (mDrive, gOut) - 0.5f) * 24.0f); setQuiet (pDTone, (P (mDrive, gTone) - 0.5f) * 200.0f);
        setQuiet (pCTreble, P (mCrush, cTreble) * 100.0f); setQuiet (pCJitter, P (mCrush, cJitter) * 100.0f);
        setQuiet (pLType, std::clamp (P (mLiquid, lType), 0.0f, 2.0f)); setQuiet (pLMode, P (mLiquid, lMode) > 0.5f ? 1.0f : 0.0f);
        setQuiet (pLStages, std::clamp (P (mLiquid, lStages), 0.0f, 3.0f)); setQuiet (pLStereo, (P (mLiquid, lStereo) - 0.5f) * 200.0f);
        setQuiet (pPanMode, std::clamp (P (mPan, panMode), 0.0f, 4.0f)); setQuiet (pHaasMix, P (mPan, panHaasMix) * 100.0f); setQuiet (pHaasTime, P (mPan, panHaasTime) * 100.0f);
        setQuiet (pVolGain, (P (mVolume, vGain) - 0.5f) * 48.0f); setQuiet (pWidGain, (P (mWidth, wGain) - 0.5f) * 24.0f);
        setQuiet (pNType, std::clamp (P (mNoise, nType), 0.0f, 15.0f)); setQuiet (pNLevel, P (mNoise, nGain) * 100.0f);
        setQuiet (pNHp, P (mNoise, nHp) * 100.0f); setQuiet (pNLp, P (mNoise, nLp) * 100.0f); setQuiet (pNMono, P (mNoise, nMono) > 0.5f ? 1.0f : 0.0f);
        setQuiet (pRType, std::clamp (P (mReverb, rKind), 0.0f, 5.0f)); setQuiet (pRDecay, P (mReverb, rDecay) * 100.0f); setQuiet (pRPre, P (mReverb, rPre) * 100.0f);
        setQuiet (pRSize, P (mReverb, rStretch) * 100.0f); setQuiet (pRWidth, P (mReverb, rWidth) * 100.0f); setQuiet (pRGate, P (mReverb, rGated) > 0.5f ? 1.0f : 0.0f);
        setQuiet (pTRange, std::clamp (P (mTime, tMaxDelay), 0.0f, 7.0f)); setQuiet (pPGrain, P (mPitch, piGrain) * 100.0f);
        setQuiet (pWave, 0.0f); setQuiet (pSave, 0.0f);
        drawCurve();
        requestDisplayUpdate();
    }

    void snapshotShadow() { for (int i = 0; i < numParams(); ++i) shadow[(size_t) i] = get (i); }

    // the 32-column picture of the selected curve
    void drawCurve()
    {
        const Section& s = selSection();
        for (int c = 0; c < kCols; ++c)
            col[c] = std::clamp ((int) std::lround ((evalCurve (s.lfo.pts, (c + 0.5f) / kCols) + 1.0f) * 8.0f), 0, 16);
        colsDirty = true;
    }

    void applyNodes()
    {
        Section& s = tgtSection();
        const int shape = getInt (pShape);
        s.lfo.pts.clear();
        for (int i = 0; i < kNodes; ++i)
        {
            const float y = getInt (pNode[i]) / 8.0f - 1.0f;
            if (shape == 0) s.lfo.pts.push_back ({ (float) i / kNodes, y, 2 });
            else s.lfo.pts.push_back ({ (i + 0.5f) / kNodes, y, (uint8_t) (shape == 2 ? 1 : 3) });
        }
    }

    void applyWave (int w)
    {
        Section& s = tgtSection();
        auto& pts = s.lfo.pts;
        auto fill = [&] (int n, auto f, uint8_t sh) { pts.clear(); for (int i = 0; i < n; ++i) { const float x = (float) i / n; pts.push_back ({ x, std::clamp ((float) f (x), -1.0f, 1.0f), sh }); } };
        switch (w)
        {
            case 1: fill (32, [] (float x) { return std::sin (6.2831853f * x); }, 1); break;
            case 2: pts = { { 0, -1, 3 }, { 0.5f, 1, 3 } }; break;
            case 3: pts = { { 0, -1, 3 }, { 0.999f, 1, 3 } }; break;
            case 4: pts = { { 0, 1, 3 }, { 0.999f, -1, 3 } }; break;
            case 5: pts = { { 0, 1, 2 }, { 0.5f, -1, 2 } }; break;
            case 6: pts = { { 0, -1, 1 }, { 0.35f, 1, 3 }, { 0.999f, 1, 3 } }; break;
            case 7: pts = gate (16, { 1 }, 0.55f); break;
            case 8: pts = { { 0, -1, 1 }, { 0.999f, 1, 3 } }; break;
            case 9: pts = { { 0, 1, 1 }, { 0.999f, -1, 3 } }; break;
            case 10: { pts.clear(); uint32_t r = (uint32_t) std::chrono::steady_clock::now().time_since_epoch().count(); for (int i = 0; i < 16; ++i) { r = r * 1664525u + 1013904223u; pts.push_back ({ i / 16.0f, ((r >> 9) / 4194304.0f) * 2.0f - 1.0f, 2 }); } break; }
            case 11: pts = { { 0, 1, 3 } }; break;
            case 12: pts = { { 0, 0, 3 } }; break;
            case 13: pts = { { 0, -1, 3 } }; break;
            case 14: for (Point& p : pts) p.y = -p.y; break;
            case 15: { std::vector<Point> r; for (auto it = pts.rbegin(); it != pts.rend(); ++it) r.push_back ({ std::clamp (1.0f - it->x, 0.0f, 0.999f), it->y, it->f }); std::stable_sort (r.begin(), r.end(), [] (const Point& a, const Point& b) { return a.x < b.x; }); pts = r; break; }
            default: break;
        }
        if (pts.empty()) pts.push_back ({ 0, 1, 3 });
    }

    // writes edited params into the working model; returns what changed
    // truth = the params are authoritative (saving a project): edits go to the current selection and
    // nothing is written back to the params
    void applyEdits (bool truth, bool& selChanged, bool& modelChanged, bool& presetChanged)
    {
        auto changed = [&] (int i) { return get (i) != shadow[(size_t) i]; };
        if (changed (pPreset) || changed (pBank)) presetChanged = true;
        if (changed (pEditMod) || changed (pEditBand) || changed (pEditSec)) selChanged = true;
        if (truth) { tgtMod = editMod(); tgtBand = editBand(); tgtSec = editSec(); }
        else
        {
            tgtMod = kEditMods[std::clamp ((int) std::lround (shadow[(size_t) pEditMod]), 0, kEdit - 1)];
            tgtBand = std::clamp ((int) std::lround (shadow[(size_t) pEditBand]), 0, 2);
            tgtSec = std::clamp ((int) std::lround (shadow[(size_t) pEditSec]), 0, numSections (tgtMod) - 1);
        }
        Module& mo = work.mod[(size_t) tgtMod];
        Band& band = mo.band[(size_t) tgtBand];
        Section& s = tgtSection();
        const int b = tgtBand;
        auto setP = [&] (int mod, int k, float v) { work.mod[(size_t) mod].band[(size_t) b].p[(size_t) k] = v; modelChanged = true; };
        for (int i = 0; i < numParams(); ++i)
        {
            if (! changed (i) || i == pOutput || i >= pVisCol || i == pPreset || i == pBank || i == pEditMod || i == pEditBand || i == pEditSec) continue;
            const float v = get (i);
            modelChanged = true;
            if (i == pMaster) work.masterMix = v / 100.0f;
            else if (i == pLowX) mo.lowX = v / 100.0f;
            else if (i == pHighX) mo.highX = v / 100.0f;
            else if (i == pBandMix) band.mix = v / 100.0f;
            else if (i == pLength) s.lfo.length = getInt (i);
            else if (i == pSpeed) s.lfo.speed = v / 100.0f;
            else if (i == pSync) s.lfo.timing = getInt (i);
            else if (i == pTrigger) s.lfo.trigger = getInt (i);
            else if (i == pTrigSrc) s.lfo.trigSource = getInt (i);
            else if (i == pSmooth) s.lfo.smoothing = v / 100.0f;
            else if (i == pEnvOn) s.env.active = v > 0.5f;
            else if (i == pEnvMode) s.env.mode = getInt (i);
            else if (i == pEnvAmt) s.env.amount = (v / 100.0f + 1.0f) * 0.5f;
            else if (i == pEnvThr) s.env.threshold = (v + 60.0f) / 60.0f;
            else if (i == pEnvAtk) s.env.attack = v / 100.0f;
            else if (i == pEnvRel) s.env.release = v / 100.0f;
            else if (i == pWave) { if (getInt (i) > 0) { applyWave (getInt (i)); waveApplied = true; } }
            else if (i == pShape || (i >= pNode[0] && i <= pNode[kNodes - 1])) nodesTouched = true;
            else if (i == pFType) setP (mFilter, fType, (float) getInt (i));
            else if (i == pFDrive) setP (mFilter, fDrive, v / 100.0f);
            else if (i == pFStereo) setP (mFilter, fStereo, v / 200.0f + 0.5f);
            else if (i == pDStyle) setP (mDrive, gStyle, (float) getInt (i));
            else if (i == pDIn) setP (mDrive, gIn, v / 24.0f + 0.5f);
            else if (i == pDOut) setP (mDrive, gOut, v / 24.0f + 0.5f);
            else if (i == pDTone) setP (mDrive, gTone, v / 200.0f + 0.5f);
            else if (i == pCTreble) setP (mCrush, cTreble, v / 100.0f);
            else if (i == pCJitter) setP (mCrush, cJitter, v / 100.0f);
            else if (i == pLType) setP (mLiquid, lType, (float) getInt (i));
            else if (i == pLMode) setP (mLiquid, lMode, (float) getInt (i));
            else if (i == pLStages) setP (mLiquid, lStages, (float) getInt (i));
            else if (i == pLStereo) setP (mLiquid, lStereo, v / 200.0f + 0.5f);
            else if (i == pPanMode) setP (mPan, panMode, (float) getInt (i));
            else if (i == pHaasMix) setP (mPan, panHaasMix, v / 100.0f);
            else if (i == pHaasTime) setP (mPan, panHaasTime, v / 100.0f);
            else if (i == pVolGain) setP (mVolume, vGain, v / 48.0f + 0.5f);
            else if (i == pWidGain) setP (mWidth, wGain, v / 24.0f + 0.5f);
            else if (i == pNType) setP (mNoise, nType, (float) getInt (i));
            else if (i == pNLevel) setP (mNoise, nGain, v / 100.0f);
            else if (i == pNHp) setP (mNoise, nHp, v / 100.0f);
            else if (i == pNLp) setP (mNoise, nLp, v / 100.0f);
            else if (i == pNMono) setP (mNoise, nMono, v > 0.5f ? 1.0f : 0.0f);
            else if (i == pRType) setP (mReverb, rKind, (float) getInt (i));
            else if (i == pRDecay) setP (mReverb, rDecay, v / 100.0f);
            else if (i == pRPre) setP (mReverb, rPre, v / 100.0f);
            else if (i == pRSize) setP (mReverb, rStretch, v / 100.0f);
            else if (i == pRWidth) setP (mReverb, rWidth, v / 100.0f);
            else if (i == pRGate) setP (mReverb, rGated, v > 0.5f ? 1.0f : 0.0f);
            else if (i == pTRange) setP (mTime, tMaxDelay, (float) getInt (i));
            else if (i == pPGrain) setP (mPitch, piGrain, v / 100.0f);
            else if (i == pSave) { if (v > 0.5f) saveRequested = true; }
            else
            {
                bool hit = false;
                for (int k = 0; k < kEdit && ! hit; ++k)
                {
                    if (i == pOn[k]) { work.mod[(size_t) kEditMods[k]].on = v > 0.5f; hit = true; }
                    else if (i == pMix[k]) { work.mod[(size_t) kEditMods[k]].userMix = v / 100.0f; hit = true; }
                }
                (void) hit;
            }
        }
        if (nodesTouched && ! waveApplied) applyNodes();
    }
    bool nodesTouched = false, waveApplied = false, saveRequested = false;

    // -------------------------------------------------------- presets
    void loadPreset (bool moveEditor)
    {
        int b, idx;
        Entry e;
        {
            std::lock_guard<std::mutex> l (libMutex);
            b = std::clamp (getInt (pBank), 0, (int) banks.size() - 1);
            const auto& it = banks[(size_t) b].items;
            if (it.empty()) return;
            idx = std::clamp (getInt (pPreset), 0, (int) it.size() - 1);
            e = it[(size_t) idx];
        }
        std::string err;
        Model m;
        if (e.factory >= 0) m = factory[(size_t) e.factory];
        else
        {
            std::vector<uint8_t> d;
            if (FILE* f = std::fopen (e.path.c_str(), "rb"))
            {
                std::fseek (f, 0, SEEK_END); const long n = std::ftell (f); std::fseek (f, 0, SEEK_SET);
                if (n > 0 && n < (16 << 20)) { d.resize ((size_t) n); if (std::fread (d.data(), 1, (size_t) n, f) != (size_t) n) d.clear(); }
                std::fclose (f);
            }
            if (d.empty()) err = "can't read";
            else if (hasExt (e.path, ".ctm")) { if (! loadModel (d.data(), d.size(), m)) err = "damaged"; }
            else err = importShaperBox (d.data(), d.size(), m, e.name);
        }
        { std::lock_guard<std::mutex> l (libMutex); status = err; }
        if (! err.empty()) return;
        m.name = e.name;
        work = std::move (m);
        if (! moveEditor) return;
        // jump the editor to the first module the preset uses
        for (int k = 0; k < kEdit; ++k) if (work.mod[(size_t) kEditMods[k]].on) { setQuiet (pEditMod, (float) k); break; }
        int band = 1; const Module& mo = work.mod[(size_t) editMod()];
        if (mo.lowX > 0.0005f && mo.highX >= 0.9995f) band = 0;
        setQuiet (pEditBand, (float) band); setQuiet (pEditSec, 0.0f);
    }

    void savePreset()
    {
        const std::string root = plib::driveRoot();
        if (root.empty()) { status = "no drive"; return; }
        const std::string dir = root + "/Contour Presets";
        mkdir (dir.c_str(), 0775);
        const std::string udir = dir + "/User";
        mkdir (udir.c_str(), 0775);
        std::string name;
        for (int i = 1; i < 10000; ++i)
        {
            char b[64]; std::snprintf (b, sizeof b, "Contour %03d", i);
            struct stat st {};
            if (stat ((udir + "/" + b + ".ctm").c_str(), &st) != 0) { name = b; break; }
        }
        std::vector<uint8_t> blob; Model m = work; m.name = name; saveModel (m, blob);
        if (FILE* f = std::fopen ((udir + "/" + name + ".ctm").c_str(), "wb")) { std::fwrite (blob.data(), 1, blob.size(), f); std::fclose (f); }
        else { status = "save failed"; return; }
        std::lock_guard<std::mutex> l (libMutex);
        for (auto& bk : banks) if (bk.name == "User") { bk.items.push_back ({ udir + "/" + name + ".ctm", name }); status = "saved " + name; return; }
        BankInfo nb; nb.name = "User"; nb.items.push_back ({ udir + "/" + name + ".ctm", name });
        banks.push_back (nb);
        status = "saved " + name;
    }

    void scanLibrary()
    {
        std::vector<BankInfo> found;
        scanBanks (mpc::contentPath ("Presets"), "Contour", found);
        const std::string root = plib::driveRoot();
        if (! root.empty())
            for (const char* f : { "Contour Presets", "ShaperBox Presets", "ShaperBox 3 Presets", "Shaperbox Presets" })
                scanBanks (root + "/" + f, f, found);
        std::lock_guard<std::mutex> l (libMutex);
        for (auto& b : found) if (banks.size() < 600) banks.push_back (std::move (b));
    }

    // one pass over pending edits (worker thread, or the host thread when a project is saved)
    void step (bool truth)
    {
        bool sel = false, model = false, preset = false;
        nodesTouched = waveApplied = saveRequested = false;
        applyEdits (truth, sel, model, preset);
        if (preset)
        {
            loadPreset (! truth);
            publish();
            if (! truth) refreshSelection(); else drawCurve();
        }
        else
        {
            if (model) publish();
            if (sel && ! truth) refreshSelection();
            else if (model) { if (waveApplied && ! truth) refreshSelection(); else drawCurve(); }
            if (saveRequested) { savePreset(); if (! truth) setQuiet (pSave, 0.0f); requestDisplayUpdate(); }
        }
        snapshotShadow();
    }

    void workerLoop()
    {
        busy = true;
        scanLibrary();
        requestDisplayUpdate();
        busy = false;
        while (true)
        {
            {
                std::unique_lock<std::mutex> lk (wakeMutex);
                wake.wait_for (lk, std::chrono::milliseconds (30));
                if (quit) return;
            }
            // wait for a quiet moment, so a project restore (params, then the saved model) lands as one
            if (std::chrono::steady_clock::now() - lastPoke.load() < std::chrono::milliseconds (15)) continue;
            busy = true;
            {
                std::lock_guard<std::mutex> l (workMutex);
                if (pendingState)
                {   // the restored params already match the saved model: take it and absorb the params
                    work = std::move (*pendingState); pendingState.reset();
                    publish(); drawCurve(); snapshotShadow();
                }
                else step (false);
            }
            busy = false;
        }
    }

    // -------------------------------------------------------- visuals
    void show (int index, int value, int k) { if (lastVis[k] != value) { lastVis[k] = value; set (index, (float) value); } }
    void updateVisuals()
    {
        if (colsDirty.exchange (false)) for (int c = 0; c < kCols; ++c) lastVis[c] = -1;
        for (int c = 0; c < kCols; ++c) show (pVisCol + c, col[c], c);
        const int m = editMod();
        const Model* mm = &work;
        (void) mm;
        show (pVisHead, 1 + std::clamp ((int) (engine.headPhase[m] * kCols), 0, kCols - 1), 32);
        for (int i = 0; i < kEdit; ++i)
        {
            const int id = kEditMods[i];
            const bool on = getBool (pOn[i]);
            show (pVisMod + i, on ? 1 + std::clamp ((int) ((engine.mainValue[id] + 1.0f) * 4.0f), 0, 7) : 0, 33 + i);
        }
        show (pVisIn, vis::level (std::max (mIn[0].env, mIn[1].env), -48.0f, 16), 46);
        show (pVisOut, vis::level (std::max (mOut[0].env, mOut[1].env), -48.0f, 16), 47);
        mIn[0].flush(); mIn[1].flush(); mOut[0].flush(); mOut[1].flush();
    }

    int pPreset, pBank, pMaster, pOutput, pEditMod, pEditBand, pEditSec, pLowX, pHighX, pOn[kEdit], pMix[kEdit];
    int pBandMix, pLength, pSpeed, pSync, pTrigger, pTrigSrc, pSmooth, pEnvOn, pEnvMode, pEnvAmt, pEnvThr, pEnvAtk, pEnvRel, pShape, pWave, pNode[kNodes];
    int pFType, pFDrive, pFStereo, pDStyle, pDIn, pDOut, pDTone, pCTreble, pCJitter, pLType, pLMode, pLStages, pLStereo, pPanMode, pHaasMix, pHaasTime;
    int pVolGain, pWidGain, pNType, pNLevel, pNHp, pNLp, pNMono, pRType, pRDecay, pRPre, pRSize, pRWidth, pRGate, pTRange, pPGrain, pSave;
    int pVisCol, pVisHead, pVisMod, pVisIn, pVisOut;

    Engine engine;
    double sr = 44100;
    std::vector<Model> factory;
    std::vector<BankInfo> banks;
    Model work;
    std::unique_ptr<Model> pendingState;
    struct Live { std::shared_ptr<const Model> m; std::chrono::steady_clock::time_point when; };
    std::vector<Live> live;
    std::vector<float> shadow;
    std::string status;
    int col[kCols] {};
    std::atomic<bool> colsDirty { true }, busy { false };
    std::atomic<std::chrono::steady_clock::time_point> lastPoke { std::chrono::steady_clock::time_point() };
    bool quit = false;
    std::mutex libMutex, workMutex, wakeMutex;
    std::condition_variable wake;
    std::thread worker;
    vis::Meter mIn[2], mOut[2];
    vis::Clock clock;
    int lastVis[64];
    float limEnv = 0, limRel = 0.0002f;

public:
    // offline test hooks
    int paramIndex (const std::string& n) { for (int i = 0; i < numParams(); ++i) if (param (i).name == n) return i; return -1; }
    int column (int c) { return col[c]; }
    const Model& model() { return work; }
    int bankCount() { std::lock_guard<std::mutex> l (libMutex); return (int) banks.size(); }
};

MPC_PLUGIN_ENTRY (Contour)
