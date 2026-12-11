// Drives the real plugin class: factory presets, the curve editor (nodes / waves), selections, state.
#include "../src/Contour.cpp"
#include <cassert>
int main()
{
    int fails = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("%s %s\n", ok ? "ok  " : "FAIL", what); if (! ok) ++fails; };
    Contour c; c.prepare (44100, 256);
    c.waitIdle();
    const int P = c.paramIndex ("Preset"), EM = c.paramIndex ("Edit Module"), N1 = c.paramIndex ("Node 1"), W = c.paramIndex ("Wave");
    // factory preset 1 = Pump 1/4 (volume)
    c.set (P, 1); c.parameterChanged (P, 1); c.waitIdle(); c.waitIdle();
    check (c.model().mod[ct::mVolume].on, "Pump preset turns Volume on");
    check (c.getInt (EM) == 0, "editor jumps to Volume");
    check (c.column (0) < 4 && c.column (20) > 14, "curve display shows the duck");
    // draw a step shape with the nodes
    c.set (c.paramIndex ("Node Shape"), 0);
    for (int i = 0; i < 16; ++i) c.set (N1 + i, (float) (i % 2 ? 0 : 16));
    c.parameterChanged (N1, 0); c.waitIdle(); c.waitIdle();
    const auto& pts = c.model().mod[ct::mVolume].band[1].sec[0].lfo.pts;
    check (pts.size() == 16 && pts[1].y < -0.9f && pts[2].y > 0.9f && pts[0].f == 2, "nodes become a 16-step curve");
    check (c.column (2) == 0 && c.column (0) == 16, "display follows the nodes");
    // wave: sine onto Filter
    c.set (EM, 2); c.parameterChanged (EM, 2); c.waitIdle(); c.waitIdle();
    c.set (W, 1); c.parameterChanged (W, 1); c.waitIdle(); c.waitIdle();
    check (c.model().mod[ct::mFilter].band[1].sec[0].lfo.pts.size() == 32, "Wave = Sine writes the filter cutoff curve");
    check (c.getInt (W) == 0, "Wave returns to '-'");
    check (c.getInt (N1 + 4) > 13, "nodes resampled from the sine");
    // module on + type
    c.set (c.paramIndex ("Filter On"), 1); c.set (c.paramIndex ("Filter Type"), 7); c.parameterChanged (0, 0); c.waitIdle(); c.waitIdle();
    check (c.model().mod[ct::mFilter].on && (int) c.model().mod[ct::mFilter].band[1].p[ct::fType] == 7, "Filter On + type HP 24");
    // state round trip
    std::vector<uint8_t> st; c.saveExtraState (st);
    Contour d; d.prepare (44100, 256); d.waitIdle();
    d.loadExtraState (st.data(), st.size()); d.waitIdle(); d.waitIdle();
    check (d.model().mod[ct::mFilter].on && d.model().mod[ct::mVolume].band[1].sec[0].lfo.pts.size() == 16, "state restores the edited model");
    // audio runs
    std::vector<float> L (44100), R (44100);
    for (int i = 0; i < 44100; ++i) L[i] = R[i] = 0.3f * std::sin (i * 0.05f);
    float* outs[2] = { L.data(), R.data() };
    mpc::ProcessContext ctx {}; ctx.outputs = outs; ctx.numOutputs = 2; ctx.numFrames = 256;
    float pk = 0;
    for (int p = 0; p + 256 <= 44100; p += 256) { outs[0] = L.data() + p; outs[1] = R.data() + p; c.process (ctx); }
    for (float v : L) { if (! std::isfinite (v)) pk = 99; pk = std::max (pk, std::fabs (v)); }
    check (pk > 0.01f && pk < 1.0f, "audio finite and limited");
    std::printf (fails ? "FAILED %d\n" : "ALL OK\n", fails);
    return fails;
}
