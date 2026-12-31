// Etchez tests: the engine by itself, then the whole plugin behind a pretend MPC that keeps its own copy of every value
// (the real one draws that copy, so a picture that is set but not reported stays frozen).
#define GC_TEST 1
#include "../src/Etchez.cpp"

#include <chrono>
#include <cstdlib>
#include <map>

static int passed = 0, failed = 0;
static void check(bool ok, const char* what, double v = NAN)
{
    ok ? ++passed : ++failed;
    std::printf("  [%s] %s", ok ? "PASS" : "FAIL", what); if (v == v) std::printf("  (%.4g)", v); std::printf("\n");
}

struct Host
{
    std::map<int, float> copy; long automates = 0; int worstBlock = 0, thisBlock = 0;
    VstTimeInfo t{}; bool playing = false; double bpm = 100;
    AEffect* e = nullptr; std::vector<float> l, r; double fs = 44100; int block = 128;
    double peak = 0, sum = 0, sumL = 0, sumR = 0, dc = 0; long n = 0; bool finite = true; double jump = 0; float pl = 0;
    std::vector<float> rec;
};
static Host* H = nullptr;
static VstIntPtr host(AEffect*, VstInt32 op, VstInt32 i, VstIntPtr, void*, float v)
{
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterAutomate && H) { H->copy[i] = v; ++H->automates; ++H->thisBlock; H->e->setParameter(H->e, i, v); }   // the MPC writes it back
    if (op == audioMasterGetTime && H)
    {
        H->t.sampleRate = H->fs; H->t.tempo = H->bpm; H->t.flags = kVstTempoValid | kVstPpqPosValid | (H->playing ? kVstTransportPlaying : 0);
        return (VstIntPtr)&H->t;
    }
    return 0;
}
struct Rig : Host
{
    explicit Rig(int blk = 128) { block = blk; H = this; e = VSTPluginMain(host); d(effOpen); d(effSetSampleRate, 0, 0, nullptr, (float)fs); d(effSetBlockSize, 0, block); d(effMainsChanged, 0, 1); }
    ~Rig() { H = this; d(effMainsChanged, 0, 0); d(effClose); H = nullptr; }
    VstIntPtr d(int op, int i = 0, VstIntPtr v = 0, void* p = nullptr, float f = 0) { H = this; return e->dispatcher(e, op, i, v, p, f); }
    void run(double secs, bool keep = false)
    {
        H = this; l.assign((size_t)block, 0); r.assign((size_t)block, 0); float* o[2] = { l.data(), r.data() };
        peak = sum = sumL = sumR = dc = jump = 0; n = 0;
        for (long k = (long)(secs * fs / block); k > 0; --k)
        {
            thisBlock = 0; e->processReplacing(e, nullptr, o, block); worstBlock = std::max(worstBlock, thisBlock);
            for (int i = 0; i < block; ++i)
            {
                const float a = l[(size_t)i], b = r[(size_t)i];
                if (!std::isfinite(a) || !std::isfinite(b)) finite = false;
                peak = std::max(peak, (double)std::max(std::fabs(a), std::fabs(b))); sum += a * a + b * b; sumL += a * a; sumR += b * b; dc += a; ++n;
                jump = std::max(jump, (double)std::fabs(a - pl)); pl = a;
                if (keep) { rec.push_back(a); rec.push_back(b); }
            }
            if (playing) t.ppqPos += block * bpm / (60 * fs);
            t.samplePos += block;
        }
    }
    double rms() const { return std::sqrt(sum / (2.0 * std::max(1l, n))); }
    void set(int i, float v) { H = this; e->setParameter(e, i, v); }
    void press(int i) { set(i, e->getParameter(e, i) > 0.5f ? 0.0f : 1.0f); }
    void pen(float x, float y) { set(Etchez::kDrawX, x * 0.01f); set(Etchez::kDrawY, y * 0.01f); }
    int val(int i, int hi) { return (int)std::lround(e->getParameter(e, i) * (float)hi); }
};
static bool screenMatches(Rig& r)
{
    r.run(3.0);
    for (int i = Etchez::kState; i < Etchez::kTile0; ++i) if (r.copy.count(i) && i != Etchez::kHead && i != Etchez::kBeat && std::fabs(r.copy[i] - r.e->getParameter(r.e, i)) > 1e-6f && i < Etchez::kSpot0) return false;
    for (int i = Etchez::kTile0; i < Etchez::kCount; ++i) if (r.copy.count(i) && (std::lround(r.copy[i] * 511) & 255) != (std::lround(r.e->getParameter(r.e, i) * 511) & 255)) return false;
    return true;
}
static void wav(const char* path, const std::vector<float>& x, int fs)
{
    FILE* f = std::fopen(path, "wb"); if (!f) return;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + (uint32_t)x.size() * 2); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2); u32((uint32_t)fs); u32((uint32_t)fs * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32((uint32_t)x.size() * 2);
    for (float v : x) { int16_t s = (int16_t)std::lround(std::clamp(v, -1.0f, 1.0f) * 32767); std::fwrite(&s, 2, 1, f); }
    std::fclose(f);
}

int main(int argc, char** argv)
{
    // dsp_test <part> [folder for WAVs]: basics, programs-a, programs-b, stress (tools/run_tests.py runs them side by side)
    const std::string part = argc > 1 ? argv[1] : "basics", out = argc > 2 ? argv[2] : "";
    if (part == "basics") {
    std::printf("Lines and harmony\n");
    {
        Cells a{}, b{}; walk(3, 20, 40, 5, [&](int x, int y, int dx, int dy) { addEdge(a, x, y, dx, dy); });
        int cx = 3, cy = 20; bool joined = true;
        walk(3, 20, 40, 5, [&](int x, int y, int dx, int dy) { joined &= x == cx && y == cy; cx += dx; cy += dy; });
        check(joined && cx == 40 && cy == 5, "a line is unbroken and ends where the pen is");
        for (int t = 0; t < kTiles; ++t) setTile(b, t, tileValue(a, t));
        check(a == b, "tiles keep the drawing exactly");
        bool fifths = true, inKey = true;
        for (int s = 0; s < kNumScales; ++s) for (int d = 0; d < 7; ++d) for (int k = 0; k < 12; ++k)
        {
            const etchez::Chord c = makeChord(k, s, d); fifths &= c.iv[2] == 7;
            for (int j = 0; j < 4; ++j) { bool in = false; for (int h : scaleDef(s).har) in |= (h + k) % 12 == (c.root + c.iv[j]) % 12; inKey &= in; }
        }
        check(fifths, "every chord has a true fifth"); check(inKey, "every chord note is in the key");
        bool up = true; for (int s = 0; s < kNumScales; ++s) for (int r = 1; r < kH; ++r) up &= rowToMidi(r, 0, s) >= rowToMidi(r - 1, 0, s);
        check(up && rowToMidi(kH - 1, 0, 0) == 96, "higher on the screen is higher in pitch, over three octaves");
    }
    std::printf("Loading and starting\n");
    {
        Rig r; r.run(4.0);
        check(r.peak < 1e-6, "silent after loading", r.peak);
        check(r.automates == 0, "no reports after loading", (double)r.automates);
        {   // a knob the MPC turns is never sent back to it; only the pictures the pen drew are
            Rig q; q.run(2.5); q.copy.clear(); q.automates = 0;
            for (int i = 1; i <= 18; ++i) { q.e->setParameter(q.e, i, 0.4f); q.run(0.1); }
            q.run(1.0);
            int back = 0; for (auto& kv : q.copy) back += kv.first < 24;
            check(back == 0 && q.automates > 0, "turned knobs are not reported back, the drawing is", (double)q.automates);
        }
        r.d(effSetProgram, 0, 3); r.run(3); check(r.peak < 1e-6, "a picked program waits for a touch or PLAY", r.peak);
        r.press(Etchez::kPlay); r.run(6); check(r.rms() > 0.01, "PLAY starts the tune", r.rms());
        r.press(Etchez::kPlay); r.run(14); r.run(2); check(r.rms() < 1e-3, "PLAY again stops it", r.rms());
        r.playing = true; r.run(5); check(r.rms() > 0.01, "the MPC's PLAY starts it", r.rms());
        r.playing = false; r.run(14); r.run(2); check(r.rms() < 1e-3, "the MPC's STOP stops it", r.rms());
    }
    std::printf("The STOP key\n");
    {
        Rig r; r.run(2.5); r.d(effSetProgram, 0, 9); r.run(1); for (int i : { 3, 16 }) r.set(i, 1.0f);      // Moon Loom, echo and space full
        r.press(Etchez::kPlay); r.run(12); const double loud = r.rms();
        r.press(Etchez::kStop); r.run(0.03); check(r.jump < 0.1, "STOP does not click (largest step)", r.jump);
        r.run(0.3); check(loud > 0.01 && r.peak < 1e-6, "STOP silences the tune, echo and reverb at once", r.peak);
        check(r.val(Etchez::kStopped, 1) == 1 && r.copy[Etchez::kStopped] > 0.5f && r.val(Etchez::kRun, 1) == 0, "its lamp is on and PLAY's is off");
        r.run(6); check(r.peak < 1e-6, "and it stays silent", r.peak);
        auto ink = [&] { int n = 0; for (int i = 0; i < kTiles; ++i) n += (std::lround(r.e->getParameter(r.e, Etchez::kTile0 + i) * 511) & 255) != 0; return n; };
        const int n0 = ink(); double pk = 0; for (int i = 0; i < 40; ++i) { r.pen(97.f - (float)i, 83.f - (float)i); r.run(0.03); pk = std::max(pk, r.peak); }
        check(ink() > n0 && pk < 1e-6, "drawing after STOP draws, silently", pk);
        r.press(Etchez::kPlay); r.run(6); check(r.rms() > 0.3 * loud && r.val(Etchez::kStopped, 1) == 0, "PLAY brings it back, pad too", r.rms() / loud);
        r.playing = true; r.run(3); r.press(Etchez::kStop); r.run(0.3); r.run(4); check(r.peak < 1e-6, "STOP holds while the MPC keeps running", r.peak);
        r.playing = false; r.run(1); r.playing = true; r.run(4); check(r.rms() > 0.005, "the MPC's PLAY starts it again", r.rms());
        r.press(Etchez::kStop); r.press(Etchez::kPlay); r.run(4); check(r.finite && r.rms() > 0.005, "STOP and PLAY in the same moment end up playing", r.rms());
        r.press(Etchez::kStop); r.run(0.004); r.press(Etchez::kPlay); r.run(4); check(r.rms() > 0.3 * loud, "PLAY right after STOP loses nothing", r.rms() / loud);
        r.playing = false; r.run(1); r.press(Etchez::kStart); r.run(4); check(r.val(Etchez::kState, 3) == sGame && r.rms() > 1e-4, "a game is on", r.rms());
        const int bars = r.val(Etchez::kBars0, 10) * 10 + r.val(Etchez::kBars0 + 1, 10);
        r.press(Etchez::kStop); r.run(0.3); r.run(12); check(r.peak < 1e-6 && r.val(Etchez::kState, 3) == sGame, "STOP silences a game and holds it", r.peak);
        check(r.val(Etchez::kBars0, 10) * 10 + r.val(Etchez::kBars0 + 1, 10) == bars, "its clock waits", bars);
        r.press(Etchez::kPlay); r.run(3); check(r.val(Etchez::kState, 3) == sGame && r.val(Etchez::kRun, 1) == 1, "PLAY goes on with the game");
        r.playing = true; r.run(2); r.playing = false; r.run(16); r.run(2); check(r.rms() < 1e-3, "the MPC's STOP stops a game's sound", r.rms());
        r.press(Etchez::kStart); r.run(2); check(r.val(Etchez::kRun, 1) == 1, "GAME starts a new one after STOP");
    }
    std::printf("Drawing\n");
    {
        Rig r; r.run(2.5); r.d(effSetProgram, 0, 1); r.run(3);
        check(r.val(Etchez::kTile0 + 5, 511) == 0, "Blank Screen is blank");
        auto ink = [&] { int n = 0; for (int i = 0; i < kTiles; ++i) n += (std::lround(r.e->getParameter(r.e, Etchez::kTile0 + i) * 511) & 255) != 0; return n; };
        for (int i = 0; i <= 40; ++i) { r.pen(50 + i, 50); r.run(0.03); }
        const int flat = ink(); check(flat >= 12, "turning Draw X draws a flat line", flat);
        for (int i = 0; i <= 30; ++i) { r.pen(90, 50 + i); r.run(0.03); }
        check(ink() > flat + 5, "turning Draw Y draws an upright", ink());
        check(r.rms() > 0.005, "drawing starts the music by itself", r.rms());
        const int n0 = ink(); r.run(0.5); r.pen(10, 90); r.run(0.3); check(ink() == n0, "a finger landing elsewhere lifts the pen", ink());
        check(screenMatches(r), "the MPC's copy of the screen equals the drawing");
        std::vector<uint8_t> keep; void* p = nullptr; const VstIntPtr size = r.d(effGetChunk, 0, 0, &p); keep.assign((uint8_t*)p, (uint8_t*)p + size);
        r.press(Etchez::kShake); r.run(1.5); check(ink() == 0, "SHAKE wipes it"); check(screenMatches(r), "and the MPC sees it wiped");
        r.d(effSetChunk, 0, size, keep.data()); r.run(3); check(ink() == n0, "a project brings the drawing back", ink());
        check(r.worstBlock <= 48, "reports in one block are bounded", r.worstBlock);
    }
    std::printf("The game\n");
    {
        Engine g; Settings s; Clock c; c.tempoValid = true; c.bpm = 120; std::vector<float> l(128), rr(128);
        auto go = [&](double secs) { for (long k = (long)(secs * 44100 / 128); k > 0; --k) { std::fill(l.begin(), l.end(), 0.f); std::fill(rr.begin(), rr.end(), 0.f); g.render(l.data(), rr.data(), 128, s, c); } };
        g.startGame(s); go(0.1); check(g.dotAt(2) >= 0 && g.dotAt(3) < 0, "three dots appear"); check(g.barsLeft() == 24, "24 bars to play", g.barsLeft());
        for (int k = 0; k < 20; ++k)
        {
            const int t = g.dotAt(0);
            while (g.penX() != spotX(t) || g.penY() != spotY(t)) { g.movePen(g.penX() + (spotX(t) > g.penX()) - (spotX(t) < g.penX()), g.penY() + (spotY(t) > g.penY()) - (spotY(t) < g.penY())); go(0.03); if (!g.dotAt(2)) break; }
            go(0.1);
        }
        check(g.score() > 800, "catching dots scores", g.score()); check(g.maxCombo() == 8, "the combo climbs to x8", g.maxCombo());
        check(g.flowers() <= kMaxFlowers && g.flowers() >= 8, "caught dots stay as flowers", g.flowers());
        const int won = g.score(); go(50); check(g.state() == sOver, "the game ends after its bars"); check(g.best(0) == won && g.newBest(), "a new best is kept", g.best(0));
        g.movePen(40, 3); g.movePen(9, 20); check(g.state() == sOver, "drawing on after the end leaves the score up");
        g.stop(); go(0.5); check(g.state() == sOver && !g.running(), "STOP works on the score card, which stays up");
        g.keepPlaying(); check(g.state() == sFree && g.running(), "KEEP PLAYING carries on"); g.startGame(s); go(1); g.togglePlay(); check(g.state() == sFree && g.dotAt(0) < 0, "leaving a game clears its dots");
    }
    std::printf("Time\n");
    {
        // notes start on the division: with a locked clock the first bell of a beat sits within 12 ms of it
        Engine g; Settings s; s.pad = s.bass = s.rhythm = s.echo = s.space = 0; Clock c; c.playing = c.tempoValid = c.ppqValid = true; c.bpm = 120; c.ppq = 0;
        Cells k{}; for (int x = 0; x < 64; x += 8) addEdge(k, x, 10, 0, 1); int spots[kSpots] = {}, hi[5] = {}; g.load(k, spots, sFree, 0, 0, hi);
        std::vector<float> l(64), r(64); double worst = 0; int hits = 0; long seen = 0, last = -99999;
        for (long b = 0; b < 16 * 44100 / 64; ++b)
        {
            g.render(l.data(), r.data(), 64, s, c);
            if (g.notesPlayed() != seen && b - last > 300) { const double beat = b * 64 * 2.0 / 44100; worst = std::max(worst, std::fabs(beat - std::round(beat / 2) * 2) * 500); ++hits; }
            if (g.notesPlayed() != seen) { seen = g.notesPlayed(); last = b; }
            c.ppq += 64 * 2.0 / 44100;
        }
        check(hits >= 14 && worst < 12, "uprights sound on the beat (worst ms)", worst); std::printf("    %d hits\n", hits);
    }
    }
    if (part.rfind("programs", 0) == 0) {
    std::printf("Programs, 40 s each\n");
    double lo = 1e9, hiL = -1e9;
    for (int p = part == "programs-a" ? 0 : 15, end = p + 15; p < end; ++p)
    {
        Rig r; r.bpm = 92; r.run(2.5); r.d(effSetProgram, 0, p); r.run(0.5);
        if (p == 1 || p == 11 || p == 0) { r.press(Etchez::kPlay); if (p) for (int i = 0; i < 120; ++i) { r.pen(50.f + 45.f * std::sin((float)i * 0.09f), 50.f + 40.f * std::sin((float)i * 0.051f)); r.run(0.03); } }
        else r.press(Etchez::kPlay);
        r.run(4, true); r.run(36, true);
        const double db = 20 * std::log10(r.rms() + 1e-9), lr = 10 * std::log10(r.sumL / r.sumR); lo = std::min(lo, db); hiL = std::max(hiL, db);
        std::printf("    %2d  rms %6.1f dB  peak %.2f  L/R %+.1f dB  jump %.3f  dc %.5f  reports/s %.0f\n", p, db, r.peak, lr, r.jump, r.dc / (double)r.n, (double)r.automates / 46);
        if (!(r.finite && r.peak <= 0.951 && db > -34 && std::fabs(lr) < 2.0 && std::fabs(r.dc / (double)r.n) < 0.002)) check(false, "program out of bounds", p);
        if (!out.empty()) wav((out + "/program_" + std::to_string(p) + ".wav").c_str(), r.rec, 44100);
    }
    check(hiL - lo < 8, "programs are close in level (dB apart)", hiL - lo);
    }
    if (part == "stress") {
    std::printf("Long and hard\n");
    {
        Rig r(512); r.bpm = 180; r.run(2.5); r.d(effSetProgram, 0, 9); r.run(1); for (int i : { 3, 4, 11, 13, 14, 15, 16 }) r.set(i, 1.0f);
        r.set(Etchez::kSweep, 0); r.press(Etchez::kPlay); const auto t0 = std::chrono::steady_clock::now(); r.run(120);
        const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 120 * 100;
        check(r.finite && r.peak <= 0.951, "two minutes at full everything stay in bounds", r.peak); std::printf("    CPU %.2f %% of one PC core\n", cpu);
        for (float fs : { 48000.f, 96000.f }) { r.fs = fs; r.d(effMainsChanged, 0, 0); r.d(effSetSampleRate, 0, 0, nullptr, fs); r.d(effMainsChanged, 0, 1); r.run(1); r.press(Etchez::kPlay); r.run(5); check(r.finite && r.rms() > 0.005, "runs at another sample rate", fs); }
        Rng g; for (int i = 0; i < 4000; ++i) { r.set((int)(g.next() % Etchez::kState), g.uni()); if (i % 53 == 0) r.press(Etchez::kStop); if (i % 97 == 0) r.d(effSetProgram, 0, (VstIntPtr)(g.next() % 30)); r.run(0.006); }
        check(r.finite, "random knobs, keys and programs: always finite");
    }
    }
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
