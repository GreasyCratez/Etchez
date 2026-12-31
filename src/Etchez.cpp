// Etchez - a red drawing toy that plays what you draw. Two knobs move the pen; a sweep locked to the MPC's tempo reads
// the line back as bells, chords, bass and clicks in the key you choose. By GreasyCratez.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
//
// Signal and screen flow:
//   Draw X / Draw Y (Q-Links, touch), pads, the MPC's clock -> Engine (EtchezEngine.h) -> stereo out
//   Engine -> 30 times a second -> display parameters (tiles of the drawing, dots, score) -> the skin
//   The drawing itself lives in the tile parameters, so a project or a program keeps it.

#include "mpc_plugin.h"
#include "gc_preset_report.h"
#include "EtchezEngine.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace etchez;

class Etchez : public mpc::Plugin
{
public:
    enum P : int
    {
        kVolume = 0,                               // parameter 0: harmless when the MPC nudges it on load
        kDrawX, kDrawY, kEcho, kRhythm,            // the four knobs of the PLAY page
        kKey, kScale, kChords, kVoice,             // TUNE, column by column
        kGroove, kSnap, kSwing, kSweep,
        kLead, kPad, kBass, kSpace, kFade,
        kRound,
        kStart, kPlay, kShake, kReset, kKeep,      // keys: every press flips the value, any change is a press
        kState, kRun, kHead, kBeat, kCombo, kChord,        // from here on: written by the plugin, shown by the skin
        kScore0, kBars0 = kScore0 + 4, kNewBest = kBars0 + 2,
        kHi0, kHiDigit0 = kHi0 + kScores,
        kSpot0 = kHiDigit0 + kScores * 4,
        kTile0 = kSpot0 + kSpots,
        kStop = kTile0 + kTiles, kStopped,         // the STOP key and its lamp, added in 0.2.1 (new parameters go at the end)
        kCount
    };

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Etchez"; i.vendor = "GreasyCratez"; i.uniqueId = MPC_FOURCC('E', 't', 'c', 'z'); i.version = 2020;   // 0.2.2
        i.isInstrument = true; i.numInputs = 0; i.numOutputs = 2; i.wantsMidi = true; i.sendsMidi = false; i.tailSamples = 220500;
        return i;
    }

    Etchez() : mpc::Plugin(makeInfo())
    {
        auto pct = [this](const char* id, const char* name, float def) { addParam(mpc::floatParam(id, name, 0, 100, def, "", 0)); };
        std::vector<std::string> scales, journeys, tones, grooves;
        for (int i = 0; i < kNumScales; ++i) scales.push_back(scaleDef(i).name);
        for (int i = 0; i < kNumJourneys; ++i) journeys.push_back(journeyDef(i).name);
        for (int i = 0; i < kNumTones; ++i) tones.push_back(toneDef(i).name);
        for (int i = 0; i < kNumGrooves; ++i) grooves.push_back(grooveDef(i).name);

        pct("volume", "Volume", 80);
        addParam(mpc::floatParam("draw_x", "Draw X", 0, 100, 3, "", 1));     // left-right
        addParam(mpc::floatParam("draw_y", "Draw Y", 0, 100, 26, "", 1));    // down-up
        pct("echo", "Echo", 45);
        pct("rhythm", "Rhythm", 60);
        addParam(mpc::choiceParam("key", "Key", { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }, 0));
        addParam(mpc::choiceParam("scale", "Scale", scales, 0));
        addParam(mpc::choiceParam("chords", "Chords", journeys, 0));         // which four chords the screen passes through
        addParam(mpc::choiceParam("voice", "Voice", tones, 0));
        addParam(mpc::choiceParam("groove", "Groove", grooves, 0));
        addParam(mpc::choiceParam("snap", "Snap", { "1/8", "1/16", "1/8 T" }, 1));
        pct("swing", "Swing", 0);
        addParam(mpc::choiceParam("sweep", "Sweep", { "1 Bar", "2 Bars", "4 Bars", "8 Bars" }, 2));
        pct("lead", "Lead", 80);
        pct("pad", "Pad", 65);
        pct("bass", "Bass", 60);
        pct("space", "Space", 55);
        addParam(mpc::choiceParam("fade", "Lines Last", { "For Ever", "32 Bars", "16 Bars", "8 Bars", "4 Bars" }, 0));
        addParam(mpc::choiceParam("round", "Game Length", { "16 Bars", "24 Bars", "32 Bars", "48 Bars" }, 1));

        auto hidden = [this](mpc::Param p) { p.automatable = false; addParam(p); };
        hidden(mpc::boolParam("start", "Start Game", false));
        hidden(mpc::boolParam("play", "Play Stop", false));
        hidden(mpc::boolParam("shake", "Shake", false));
        hidden(mpc::boolParam("reset", "Clear Scores", false));
        hidden(mpc::boolParam("keep", "Keep Playing", false));
        auto shown = [&](const std::string& id, const std::string& name, int hi, int def) { hidden(mpc::intParam(id.c_str(), name.c_str(), 0, hi, def)); };
        shown("state", "State", 3, 0); shown("run", "Running", 1, 0); shown("head", "Sweep At", 128, 0); shown("beat", "Beat", 4, 0);
        shown("combo", "Combo", 8, 0); shown("chord", "Chord", 12 * kNumQualities, 12 * kNumQualities);
        for (int i = 0; i < 4; ++i) shown("score" + std::to_string(i), "Score " + std::to_string(i + 1), 10, i == 3 ? 0 : 10);
        for (int i = 0; i < 2; ++i) shown("bars" + std::to_string(i), "Bars " + std::to_string(i + 1), 10, 10);
        shown("newbest", "New Best", 1, 0);
        for (int i = 0; i < kScores; ++i) shown("hi" + std::to_string(i), "Best " + std::to_string(i + 1), 9999, 0);
        for (int i = 0; i < kScores * 4; ++i) shown("hid" + std::to_string(i), "Best Digit " + std::to_string(i + 1), 10, i % 4 == 3 ? 0 : 10);
        for (int i = 0; i < kSpots; ++i) shown("dot" + std::to_string(i), "Dot " + std::to_string(i + 1), kSpotFrames - 1, 0);
        Cells name{}; factorySketch(0, name);
        for (int i = 0; i < kTiles; ++i) shown("tile" + std::to_string(i), "Tile " + std::to_string(i + 1), 511, tileValue(name, i));
        hidden(mpc::boolParam("stop", "Stop", false)); shown("stopped", "Stopped", 1, 0);

        want_.assign(kCount, 0); sent_.assign(kCount, 0);
        programs();
        load();
    }

    bool formatValue(int i, float v, std::string& out) override
    {
        char b[24];
        const bool pct = i == kVolume || i == kEcho || i == kRhythm || i == kSwing || (i >= kLead && i <= kSpace);
        if (pct) { std::snprintf(b, sizeof b, "%d %%", (int)std::lround(v)); out = b; return true; }
        if (i == kDrawX || i == kDrawY) { std::snprintf(b, sizeof b, "%.1f", (double)v); out = b; return true; }
        if (i >= kState) { out.clear(); return true; }            // pictures, not texts
        return false;
    }

    // The MPC may call these on another thread while process() runs: they only leave a note.
    void prepare(double sr, int) override { sr_.store(sr, std::memory_order_relaxed); prepare_.store(true, std::memory_order_release); }
    void reset() override { load_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        if (prepare_.exchange(false, std::memory_order_acq_rel)) engine_.prepare(sr_.load(std::memory_order_relaxed));
        // While a program or a project is being written, half of the parameters are new and half old: look away.
        const bool writing = (loads_.load(std::memory_order_acquire) & 1u) != 0;
        if (!writing && load_.exchange(false, std::memory_order_acq_rel)) { load(); quiet_ = (int)(ctx.sampleRate * 2.0); }

        const Settings s = writing || load_.load(std::memory_order_acquire) ? last_ : settings();
        const bool hold = writing || load_.load(std::memory_order_acquire);
        if (!hold) { keys(s); pen(ctx.numFrames, ctx.sampleRate); }
        if (s.key != last_.key || s.scale != last_.scale || s.tone != last_.tone || s.journey != last_.journey) engine_.audition(s);
        last_ = s;
        for (int i = 0; i < ctx.numMidiEvents; ++i)
        {
            const mpc::MidiEvent& e = ctx.midi[i];
            if (e.isNoteOn()) engine_.noteOn(e.note(), (float)e.velocity() / 127.0f, s);
            else if (e.isNoteOff()) engine_.noteOff(e.note());
            else if (e.isAllNotesOff()) engine_.allOff();
        }
        Clock c;
        c.playing = ctx.transport.playing; c.tempoValid = ctx.transport.tempoValid; c.ppqValid = ctx.transport.ppqValid;
        c.bpm = ctx.transport.bpm; c.ppq = ctx.transport.ppqPos;
        if (ctx.numOutputs >= 2 && ctx.outputs[0] && ctx.outputs[1]) engine_.render(ctx.outputs[0], ctx.outputs[1], ctx.numFrames, s, c);

        tick_ -= ctx.numFrames;
        const bool due = tick_ <= 0;
        if (due) { tick_ += (int)(ctx.sampleRate / 30.0); if (tick_ < 0) tick_ = 0; engine_.frame(); }
        if (quiet_ > 0) { quiet_ -= ctx.numFrames; return; }      // no display reports for 2 s after a load (house rule)
        if (due && !hold) show();
    }

    void loading() { loads_.fetch_add(1, std::memory_order_acq_rel); }      // odd = a program or a project is being written

private:
    int geti(int i) const { return (int)std::lround(get(i)); }
    int nodeX() const { return (int)std::lround(get(kDrawX) * 0.01f * (kW - 1)); }
    int nodeY() const { return kH - 1 - (int)std::lround(get(kDrawY) * 0.01f * (kH - 1)); }

    Settings settings() const
    {
        Settings s;
        s.volume = get(kVolume); s.echo = get(kEcho); s.space = get(kSpace); s.rhythm = get(kRhythm); s.lead = get(kLead); s.pad = get(kPad);
        s.bass = get(kBass); s.swing = get(kSwing); s.key = geti(kKey); s.scale = geti(kScale); s.journey = geti(kChords); s.tone = geti(kVoice);
        s.groove = geti(kGroove); s.snap = geti(kSnap); s.sweep = geti(kSweep); s.fade = geti(kFade); s.round = geti(kRound);
        return s;
    }

    // Take the drawing, the flowers and the scores from the parameters (a new program, a project, the first start).
    void load()
    {
        Cells c{}; int spots[kSpots], hi[kScores];
        for (int i = 0; i < kTiles; ++i) setTile(c, i, geti(kTile0 + i));
        for (int i = 0; i < kSpots; ++i) spots[i] = geti(kSpot0 + i) >= 3 ? 3 : 0;
        int sum = 0;
        for (int i = 0; i < kScores; ++i) sum += hi[i] = geti(kHi0 + i);
        if (sum == 0) for (int i = 0; i < kScores; ++i) hi[i] = engine_.best(i);     // picking a program keeps your scores
        engine_.load(c, spots, geti(kState), nodeX(), nodeY(), hi);
        for (int k = 0; k < 5; ++k) key_[k] = geti(kStart + k);       // so a load never presses a key
        stopKey_ = geti(kStop);
        for (int i = kState; i < kCount; ++i) sent_[(size_t)i] = geti(i);
        last_ = settings(); still_ = 1 << 20; lift_ = 0;
    }

    void keys(const Settings& s)
    {
        if (geti(kStop) != stopKey_) { stopKey_ = geti(kStop); quiet_ = 0; engine_.stop(); }
        for (int k = 0; k < 5; ++k)
        {
            const int v = geti(kStart + k);
            if (v == key_[k]) continue;
            key_[k] = v; quiet_ = 0;
            switch (kStart + k)
            {
                case kStart: engine_.startGame(s); break;
                case kPlay:  engine_.togglePlay(); break;
                case kShake: engine_.shake(); break;
                case kReset: engine_.resetScores(); break;
                default:     engine_.keepPlaying(); break;
            }
        }
    }

    // Knobs and dragging fingers draw. A finger that comes down somewhere else lifts the pen first, instead of drawing a
    // line right across the picture; X and Y arrive one after the other, so the lift lasts 40 ms.
    void pen(int frames, double sr)
    {
        still_ = std::min(still_ + frames, 1 << 20);
        if (lift_ > 0) lift_ -= frames;
        const int x = nodeX(), y = nodeY();
        if (x == engine_.penX() && y == engine_.penY()) return;
        const int jump = std::max(std::abs(x - engine_.penX()), std::abs(y - engine_.penY()));
        if (jump > 5 && still_ > (int)(sr * 0.12)) lift_ = (int)(sr * 0.04);
        if (lift_ > 0) engine_.placePen(x, y); else engine_.movePen(x, y);
        still_ = 0; quiet_ = 0;
    }

    static void digits(int v, int n, int* out)        // right-aligned, 10 = blank
    {
        for (int i = n - 1; i >= 0; --i) { out[i] = (v == 0 && i < n - 1) ? 10 : v % 10; v /= 10; }
    }

    void show()
    {
        int* w = want_.data();
        const int st = engine_.state();
        w[kState] = st; w[kRun] = engine_.running(); w[kHead] = std::min(128, engine_.head()); w[kBeat] = engine_.beat();
        w[kCombo] = st == sGame ? engine_.combo() : (st == sOver ? engine_.maxCombo() : 0); w[kChord] = engine_.chordShown();
        digits(st == sTitle || st == sFree ? engine_.best(0) : engine_.score(), 4, w + kScore0);
        if (st == sGame) digits(engine_.barsLeft(), 2, w + kBars0); else w[kBars0] = w[kBars0 + 1] = 10;
        w[kStopped] = engine_.stopped();
        w[kNewBest] = st == sOver && engine_.newBest();
        for (int i = 0; i < kScores; ++i) { w[kHi0 + i] = engine_.best(i); digits(engine_.best(i), 4, w + kHiDigit0 + 4 * i); }
        for (int i = 0; i < kSpots; ++i) w[kSpot0 + i] = engine_.spotFrame(i);
        for (int i = 0; i < kTiles; ++i) w[kTile0 + i] = engine_.tile(i);

        // Tell the MPC what changed: at most 24 a look (720 a second), the readouts first, the drawing in turn.
        int left = 24;
        report(kStopped, left);
        for (int i = kState; i < kTile0; ++i) if (left > 0) report(i, left); else keep(i);
        for (int k = 0; k < kTiles; ++k)
        {
            const int i = kTile0 + cursor_;
            cursor_ = (cursor_ + 1) % kTiles;
            if (left > 0) { report(i, left); if (left == 0) next_ = cursor_; } else keep(i);
        }
        if (left == 0) cursor_ = next_;
    }
    void keep(int i) { const int v = want_[(size_t)i]; if (geti(i) != v) set(i, (float)v); }
    void report(int i, int& left)
    {
        keep(i);                                       // the MPC echoes reports back, sometimes late: the engine is right
        const int v = want_[(size_t)i];
        if (sent_[(size_t)i] == v) return;
        sent_[(size_t)i] = v; notifyHostParameterChanged(i); --left;
    }

    void programs()
    {
        struct Q { const char* name; int state, sketch, x, y, key, scale, chords, voice, groove, snap, sweep, fade; float echo, rhythm, swing, lead, pad, bass, space; int bells[4] = {}; };   // bells: flower spot + 1
        static const Q all[] = {
            // name              st sk   x   y  key sc ch vo gr sn sw fa  echo rhy swi lead pad bass space
            { "Etchez",           0, 0,  3, 26,  0, 0, 0, 0, 0, 1, 2, 0,  45, 60,  0, 80, 65, 60, 55 },
            { "Blank Screen",     2, 1, 50, 50,  7, 0, 1, 2, 1, 1, 2, 0,  40, 50,  0, 80, 65, 60, 60 },
            { "Soft Hills",       2, 2,100, 22,  5, 1, 2, 2, 1, 0, 3, 0,  50, 40,  0, 82, 72, 55, 78 },
            { "City Lights",      2, 3,100, 13,  9, 4, 4, 4, 4, 1, 2, 0,  42, 66, 20, 76, 60, 70, 46 },
            { "Stair Bossa",      2, 4, 98, 22,  2, 0, 1, 1, 2, 1, 2, 0,  34, 68,  0, 84, 55, 66, 38 },
            { "Glass Spiral",     2, 5, 87, 65,  4, 5, 0, 3, 5, 1, 3, 0,  58, 44,  0, 80, 70, 50, 84 },
            { "Tide Pool",        2, 6,100, 70, 10, 2, 5, 5, 7, 2, 2, 0,  48, 52,  0, 84, 66, 58, 64 },
            { "Lullaby Heart",    2, 7, 95, 30,  3, 0, 1, 0, 3, 0, 2, 0,  44, 42,  0, 86, 70, 52, 66 },
            { "Paper Kites",      2, 8, 98, 91,  2, 3, 3, 6, 6, 1, 2, 0,  46, 60,  0, 78, 62, 62, 52 },
            { "Moon Loom",        2, 9, 97, 83,  1, 7, 6, 4, 1, 0, 3, 0,  60, 36,  0, 80, 74, 48, 86 },
            { "Slow Bows",        2, 2,100, 22,  0, 1, 5, 7, 5, 0, 3, 0,  36, 26,  0, 78, 76, 46, 90 },
            { "Vanishing Ink",    2, 1, 50, 50,  9, 6, 4, 1, 4, 1, 2, 3,  52, 62, 14, 84, 64, 68, 58 },
            { "Deep Floor",      2,10,100,  9,  4, 6, 7, 2, 4, 1, 1, 0,  20, 72,  8, 56, 40, 92, 24 },
            { "Walking Feet",    2,11,100, 26,  7, 2, 1, 1, 7, 1, 1, 0,  24, 70, 30, 66, 35, 88, 28 },
            { "Square Bounce",   2,12,100, 17,  9, 4, 4, 1, 6, 1, 0, 0,  28, 85,  0, 82, 30, 80, 22 },
            { "Saw Teeth",       2,13,100, 65,  4, 6, 3, 4, 0, 1, 1, 0,  46, 60,  0, 92, 40, 70, 40 },
            { "High Peak",       2,14,100, 87,  2, 1, 3, 6, 0, 1, 2, 0,  52, 38,  0, 96, 45, 40, 66 },
            { "Silk Ribbon",     2,15,100, 43,  5, 0, 0, 7, 3, 0, 2, 0,  48, 24,  0, 92, 70, 45, 76 },
            { "Warm Blanket",    2,16,  0, 26,  8, 0, 6, 7, 1, 0, 3, 0,  30, 20,  0, 46, 95, 52, 82 },
            { "North Lights",    2,17, 97, 91,  1, 1, 2, 3, 5, 0, 3, 0,  62, 14,  0, 58, 92, 38, 96 },
            { "Porch Keys",      2,18,100,  9,  0, 0, 1, 2, 7, 1, 2, 0,  28, 54, 26, 90, 55, 62, 36 },
            { "Little Boat",     2,19,100, 26, 10, 0, 5, 5, 2, 1, 2, 0,  42, 50, 14, 88, 60, 58, 56 },
            { "Small Fish",      2,20, 97, 65,  6, 5, 2, 1, 2, 1, 1, 0,  36, 66, 18, 90, 42, 60, 40 },
            { "Harp Garden",     2,21,100, 30,  5, 1, 3, 4, 3, 0, 2, 0,  50, 32,  0, 94, 62, 48, 72, { 15, 25, 50 } },
            { "Star Wishes",     2,22, 25,  9,  7, 5, 1, 6, 5, 0, 2, 0,  56, 30,  0, 90, 55, 38, 88, { 1, 4, 10, 52 } },
            { "Window Drops",    2,23,100, 13,  2, 6, 6, 3, 5, 1, 2, 0,  64, 48,  0, 72, 58, 44, 90 },
            { "Tick Works",      2,24,100, 48, 11, 3, 7, 6, 6, 1, 0, 0,  22,100,  0, 48, 18, 55, 20 },
            { "Shaker Box",      2,25, 63, 13,  3, 3, 7, 1, 4, 1, 0, 0,  16,100, 44, 30, 12, 76, 14 },
            { "Echo Cave",       2,26,  3,  9,  6, 7, 4, 3, 1, 2, 3, 0,  96, 26,  0, 76, 66, 40,100 },
            { "Stone Lantern",   2,27,100,  9,  4, 7, 0, 4, 1, 0, 3, 0,  58, 34,  0, 86, 68, 56, 78, { 7, 33 } },
        };
        for (const Q& q : all)
        {
            std::vector<float> v;
            for (int i = 0; i < kCount; ++i) v.push_back(param(i).def);
            auto put = [&](int i, float x) { v[(size_t)i] = x; };
            put(kState, (float)q.state); put(kDrawX, (float)q.x); put(kDrawY, (float)q.y); put(kKey, (float)q.key); put(kScale, (float)q.scale);
            put(kChords, (float)q.chords); put(kVoice, (float)q.voice); put(kGroove, (float)q.groove); put(kSnap, (float)q.snap); put(kSweep, (float)q.sweep);
            put(kFade, (float)q.fade); put(kEcho, q.echo); put(kRhythm, q.rhythm); put(kSwing, q.swing); put(kLead, q.lead); put(kPad, q.pad); put(kBass, q.bass); put(kSpace, q.space);
            for (int b : q.bells) if (b > 0) put(kSpot0 + b - 1, 3.0f);
            Cells c{}; factorySketch(q.sketch, c);
            for (int i = 0; i < kTiles; ++i) put(kTile0 + i, (float)tileValue(c, i));
            addProgram(q.name, std::move(v));
        }
    }

    Engine engine_;
    std::atomic<double> sr_{ 44100.0 };
    std::atomic<bool> prepare_{ false }, load_{ false };
    std::atomic<uint32_t> loads_{ 0 };
    std::vector<int> want_, sent_;
    Settings last_;
    int key_[5] = {}, stopKey_ = 0, quiet_ = 88200, tick_ = 0, cursor_ = 0, next_ = 0, still_ = 1 << 20, lift_ = 0;
};

// Entry: GC_PLUGIN_ENTRY's (gc_preset_report.h), plus a mark round program picks and project loads, so the audio thread
// never writes its old picture over a drawing that is just coming in.
namespace {
VstIntPtr etchezDispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    Etchez* p = e != nullptr && e->object != nullptr ? static_cast<Etchez*>(static_cast<mpc::Plugin*>(e->object)) : nullptr;
    const bool load = p != nullptr && (opcode == effSetProgram || opcode == effSetChunk);
    if (load) p->loading();
    const VstIntPtr r = gc::PresetReporting<Etchez>::dispatcher(e, opcode, index, value, ptr, opt);
    if (load) p->loading();
    return r;
}
}  // namespace

extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    AEffect* e = gc::PresetReporting<Etchez>::create(host);
    if (e != nullptr) e->dispatcher = &etchezDispatcher;
    return e;
}
#if defined(__APPLE__)
extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) { return VSTPluginMain(host); }
#endif
