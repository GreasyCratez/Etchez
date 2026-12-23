// EtchezEngine.h - the toy, the tune and the game.
//
//   the pen (two knobs) -> lines on a 64 x 24 lattice
//   the sweep (locked to the MPC's tempo) reads the lines from left to right and plays them:
//       a flat line     a pulse that keeps the groove's rhythm        (the longer it runs, the longer it hums)
//       an upright line a strum through the chord, in the direction it was entered
//       a slope         a run of melody
//       a corner        a woody click
//       a flower        a bell: the dots caught in the game stay in the tune
//   the chords change four times across the screen; the pad, the bass and the drums grow with the amount of ink
//   the pen itself scratches at once, and its notes wait for the next beat division, so playing is always in time
//
// Realtime: no allocation after construction, no locks, no host calls.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
#pragma once

#include "EtchezSound.h"

namespace etchez {

struct Settings
{
    float volume = 80, echo = 45, space = 55, rhythm = 60, lead = 80, pad = 65, bass = 60, swing = 0;   // %
    int key = 0, scale = 0, journey = 0, tone = 0, groove = 0;
    int snap = 1;            // 0 = 1/8, 1 = 1/16, 2 = 1/8 T
    int sweep = 2;           // the screen lasts 1, 2, 4, 8 bars
    int fade = 0;            // lines last: 0 for ever, 1 = 32, 2 = 16, 3 = 8, 4 = 4 bars
    int round = 1;           // a game lasts 16, 24, 32, 48 bars
};
struct Clock { bool playing = false, tempoValid = false, ppqValid = false; double bpm = 100, ppq = 0; };

enum State { sTitle, sGame, sFree, sOver };
constexpr int kSpotCols = 13, kSpotRows = 5, kSpots = kSpotCols * kSpotRows;
inline int spotX(int s) { return 2 + 5 * (s % kSpotCols); }
inline int spotY(int s) { return 2 + 5 * (s / kSpotCols); }
constexpr int kSpotFrames = 12;    // 0 nothing, 1-2 a dot to catch, 3 a flower, 4-9 a ring opening, 10-11 a flower ringing
constexpr int kMaxFlowers = 12, kScores = 5;

class Engine
{
public:
    Engine() { prepare(44100); }

    void prepare(double sr)
    {
        fs_ = sr > 1000 ? (float)sr : 44100.0f;
        room_.prepare(fs_); quiet();
    }

    void quiet() { bells_.clear(); pad_.clear(); bass_.clear(); perc_.clear(); for (auto& q : q_) q.wait = -1; scratch_ = scratchEnv_ = 0; rattle_ = 0; }

    // A program or a project was loaded: show it, but make no sound before the MPC plays or somebody touches it.
    void load(const Cells& c, const int* spots, int state, int penX, int penY, const int* scores)
    {
        quiet(); room_.clear();
        cells_ = c;
        for (auto& r : age_) r.fill(0);
        for (int i = 0; i < kSpots; ++i) { spot_[i] = Spot{}; if (spots[i] == 3) spot_[i].flower = true; }
        for (int i = 0; i < kScores; ++i) best_[i] = std::clamp(scores[i], 0, 9999);
        state_ = state == sTitle ? sTitle : sFree;       // a game cannot be resumed half way; its drawing can
        running_ = stopped_ = false; hush_ = 0; px_ = penX; py_ = penY; clear(hot_); countInk(); energy_ = 0;
        score_ = 0; combo_ = 1; lastDeg_ = -1; pos_ = 0; lastStep_ = lastDrum_ = lastBeat_ = -1; livePending_ = false; wasPlaying_ = false;
    }

    // ---- what the player does ------------------------------------------------------------------------------------------
    void startGame(const Settings& s)
    {
        clearInk(); for (auto& p : spot_) p = Spot{};
        state_ = sGame; running_ = true; stopped_ = false; score_ = 0; combo_ = 1; maxCombo_ = 1; newBest_ = false; idleBeats_ = 0;
        beatsLeft_ = roundBars(s.round) * 4;
        if (!locked_) restartClock();
        rattle_ = 0.5f; lastDeg_ = -1;
        for (int k = 0; k < 3; ++k) spawn();
    }
    void togglePlay()
    {
        if (state_ == sGame && !running_) { resume(); return; }               // STOP held the game: go on with it
        if (state_ == sGame) { dropDots(); state_ = sFree; return; }          // leave the game, keep the music
        stopped_ = false;
        if (state_ != sFree) { dropDots(); state_ = sFree; running_ = true; }
        else running_ = !running_;
        if (running_ && !locked_) restartClock();
        if (!running_) letRing();
    }
    // STOP: silence now, echo and reverb too, whatever is going on. A game is held where it is (PLAY goes on, GAME starts
    // again). Nothing but PLAY, GAME, KEEP PLAYING or the MPC's PLAY starts the tune again: drawing stays silent.
    void stop()
    {
        letRing(); running_ = false; stopped_ = state_ != sTitle; livePending_ = false; caught_ = -1; heldNote_ = -1;
        hush_ = 1.0f;
    }
    void keepPlaying() { dropDots(); state_ = sFree; if (!running_) resume(); }
    void shake()
    {
        clearInk(); rattle_ = 0.75f; combo_ = 1;
        for (auto& p : spot_) if (p.flower) p = Spot{};
        if (state_ == sTitle || state_ == sOver) state_ = sFree;
    }
    void resetScores() { for (int& b : best_) b = 0; newBest_ = false; }

    void placePen(int x, int y) { px_ = x; py_ = y; }
    void movePen(int x, int y)
    {
        x = std::clamp(x, 0, kW - 1); y = std::clamp(y, 0, kH - 1);
        if (x == px_ && y == py_) return;
        if (state_ == sOver) { placePen(x, y); return; }       // still turning when the bars ran out: the score stays up
        if (stopped_)                                          // after STOP: the line is drawn, silently; a held game waits
        {
            if (state_ == sGame) { placePen(x, y); return; }
            walk(px_, py_, x, y, [this](int cx, int cy, int dx, int dy) { ink(cx, cy, dx, dy); });
            px_ = x; py_ = y; countInk(); return;
        }
        if (state_ == sTitle) { dropDots(); state_ = sFree; }
        if (!running_) { running_ = true; if (!locked_) restartClock(); }
        const int n = std::max(std::abs(x - px_), std::abs(y - py_));
        scratch_ = std::min(1.0f, scratch_ + 0.25f + 0.05f * (float)n);
        if (!livePending_) { livePending_ = true; liveFrom_ = kH - 1 - py_; liveSteps_ = 0; }
        liveSteps_ += n;
        if (x != px_) movedX_ = 0.35f;
        if (y != py_) movedY_ = 0.35f;
        walk(px_, py_, x, y, [this](int cx, int cy, int dx, int dy) {
            ink(cx, cy, dx, dy);
            if (state_ == sGame) capture(cx + dx, cy + dy);
        });
        px_ = x; py_ = y; countInk();
    }
    // Pads and keys: a bell in the chosen key; while it is held the chords follow it.
    void noteOn(int note, float vel, const Settings& s)
    {
        if (!running_ && !stopped_ && state_ != sTitle) { running_ = true; if (!locked_) restartClock(); }
        const Scale& sc = scaleDef(s.scale);
        const int rel = (((note - s.key) % 12) + 12) % 12;
        int bestI = 0, dist = 99;
        for (int i = 0; i < sc.len; ++i) for (int o = -12; o <= 12; o += 12) { const int d = std::abs(sc.mel[i] + o - rel); if (d < dist) { dist = d; bestI = sc.mel[i] + o; } }
        const int m = std::clamp(note - rel + bestI, 36, 96);
        play(m, 0.35f + 0.6f * vel, clampf((float)(m - 66) / 24.0f, -0.8f, 0.8f), s);
        int deg = 0; dist = 99;
        const int pc = (((m - s.key) % 12) + 12) % 12;
        for (int i = 0; i < 7; ++i) { const int d = std::abs(sc.har[i] - pc); if (d < dist) { dist = d; deg = i; } }
        heldNote_ = note; heldDeg_ = deg;
    }
    void noteOff(int note) { if (note == heldNote_) heldNote_ = -1; }
    void allOff() { heldNote_ = -1; pad_.release(); for (auto& q : q_) q.wait = -1; }
    void audition(const Settings& s)       // a new key, scale or voice while nothing plays
    {
        if (running_) return;
        const Chord c = makeChord(s.key, s.scale, journeyDef(s.journey).deg[0]);
        const int r = keyBase(c.root);
        for (int k = 0; k < 4; ++k) push(r + c.iv[k], 0.5f, -0.4f + 0.27f * (float)k, 0.02f + 0.075f * (float)k, -1, -1);
    }

    // ---- audio ----------------------------------------------------------------------------------------------------------
    void render(float* l, float* r, int frames, const Settings& s, const Clock& c)
    {
        const double bpm = c.tempoValid && c.bpm >= 20 && c.bpm <= 400 ? c.bpm : 96.0;
        if (c.playing && !wasPlaying_ && state_ != sTitle) { running_ = true; stopped_ = false; }
        if (!c.playing && wasPlaying_) { running_ = false; stopped_ |= state_ == sGame; letRing(); }      // a game is held, too
        wasPlaying_ = c.playing;
        locked_ = c.playing && c.ppqValid && std::isfinite(c.ppq);
        const double perSample = bpm / (60.0 * fs_);
        for (int at = 0; at < frames; at += kChunk)
        {
            const int n = std::min(kChunk, frames - at);
            if (locked_) pos_ = c.ppq + at * perSample; else if (running_) pos_ += n * perSample;
            tick((float)n / fs_, s, bpm);
            chunk(l + at, r + at, n, s, bpm);
        }
    }

    // ---- the screen (called about 30 times a second from the audio thread) -------------------------------------------------
    void frame()
    {
        for (auto& r : hot_) for (auto& h : r) if (h) --h;
        ++frame_;
        for (auto& p : spot_) if (p.anim && (frame_ & 1)) { if (++p.anim > (p.ringing ? 4 : 6)) { p.anim = 0; p.ringing = false; } }
    }
    int tile(int t) const
    {
        const int y = t / (kW / 2), x = (t % (kW / 2)) * 2, v = tileValue(cells_, t);
        return v && (hot_[(size_t)y][(size_t)x] || hot_[(size_t)y][(size_t)x + 1]) ? v + 256 : v;
    }
    int spotFrame(int i) const
    {
        const Spot& p = spot_[i];
        if (p.anim) return p.ringing ? 10 + ((p.anim - 1) >> 1) : 3 + p.anim;
        if (p.dot) { const double f = pos_ - std::floor(pos_); return f < 0.35 ? 2 : 1; }
        return p.flower ? 3 : 0;
    }
    int spotSaved(int i) const { return spot_[i].flower ? 3 : 0; }
    const Cells& cells() const { return cells_; }
    int  state() const { return state_; }
    bool running() const { return running_; }
    bool stopped() const { return stopped_; }
    int  head() const { return running_ ? 1 + (int)(sweepPos_ * 2.0f) : 0; }      // 0 = off, 1..128 = half columns
    int  beat() const { return running_ ? 1 + (int)(((int64_t)std::floor(pos_) % 4 + 4) % 4) : 0; }
    int  combo() const { return combo_; }
    int  maxCombo() const { return maxCombo_; }
    int  score() const { return score_; }
    int  barsLeft() const { return (beatsLeft_ + 3) / 4; }
    int  best(int i) const { return best_[i]; }
    bool newBest() const { return newBest_; }
    int  chordShown() const { return running_ || state_ == sFree ? chord_.root * kNumQualities + chord_.quality : 12 * kNumQualities; }
    int  penX() const { return px_; }
    int  penY() const { return py_; }
    int  ink() const { return ink_; }
    int  dotAt(int k) const { for (int i = 0; i < kSpots; ++i) if (spot_[i].dot && k-- == 0) return i; return -1; }
    int  flowers() const { int n = 0; for (auto& p : spot_) n += p.flower; return n; }
    long notesPlayed() const { return notes_; }
    static int roundBars(int i) { static const int b[4] = { 16, 24, 32, 48 }; return b[std::clamp(i, 0, 3)]; }

private:
    struct Spot { bool dot = false, flower = false, ringing = false; int anim = 0; uint32_t born = 0; };
    struct Later { int wait = -1, midi = 60, x = -1, y = -1; float vel = 0, pan = 0; };
    using Hot = std::array<std::array<uint8_t, kW>, kH>;

    static void clear(Hot& h) { for (auto& r : h) r.fill(0); }
    void clearInk() { for (auto& r : cells_) r.fill(0); clear(hot_); ink_ = 0; meanRow_ = 0.5f; }
    void dropDots() { for (auto& p : spot_) p.dot = false; }
    void ink(int cx, int cy, int dx, int dy)
    {
        addEdge(cells_, cx, cy, dx, dy);
        const int ax = dx < 0 ? cx - 1 : cx, ay = dy < 0 ? cy - 1 : cy;
        if (ax >= 0 && ax < kW && ay >= 0 && ay < kH) age_[(size_t)ay][(size_t)ax] = beatCount_;
    }
    void letRing() { pad_.release(); for (auto& q : q_) q.wait = -1; lastDeg_ = -1; }      // no new notes; the pad comes back with PLAY
    void resume() { running_ = true; stopped_ = false; if (!locked_) restartClock(); }
    void restartClock() { pos_ = 0; lastStep_ = lastDrum_ = lastBeat_ = -1; prevCol_ = -1; lastDeg_ = -1; }
    void countInk()
    {
        int n = 0; long sum = 0;
        for (int y = 0; y < kH; ++y) for (int x = 0; x < kW; ++x) if (cells_[(size_t)y][(size_t)x]) { ++n; sum += kH - 1 - y; }
        ink_ = n; meanRow_ = n ? (float)sum / (float)(n * (kH - 1)) : 0.5f;
    }
    float panOf(int x) const { return ((float)x / (kW - 1) - 0.5f) * 1.5f; }

    // ---- lattice questions ----
    uint8_t cell(int x, int y) const { return x < 0 || y < 0 || x >= kW || y >= kH ? 0 : cells_[(size_t)y][(size_t)x]; }
    bool right(int x, int y) const { return cell(x, y) & eTop; }
    bool left(int x, int y)  const { return cell(x - 1, y) & eTop; }
    bool down(int x, int y)  const { return cell(x, y) & eLeft; }
    bool up(int x, int y)    const { return cell(x, y - 1) & eLeft; }
    bool slope(int x, int y) const { return (cell(x, y) & eFall) || (cell(x - 1, y - 1) & eFall) || (cell(x, y - 1) & eRise) || (cell(x - 1, y) & eRise); }
    bool lit(int x, int y)   const { return right(x, y) || left(x, y) || down(x, y) || up(x, y) || slope(x, y); }

    // ---- the game ----
    void spawn()
    {
        for (int tries = 0; tries < 40; ++tries)
        {
            const int i = (int)(rng_.next() % kSpots);
            Spot& p = spot_[i];
            if (p.dot || p.flower || p.anim) continue;
            if (std::max(std::abs(spotX(i) - px_), std::abs(spotY(i) - py_)) < 7) continue;
            bool close = false;
            for (int k = 0; k < kSpots; ++k) if (spot_[k].dot && std::abs(spotX(k) - spotX(i)) + std::abs(spotY(k) - spotY(i)) < 11) close = true;
            if (close && tries < 25) continue;
            p.dot = true; p.born = beatCount_; return;
        }
    }
    void capture(int x, int y)
    {
        for (int i = 0; i < kSpots; ++i)
        {
            Spot& p = spot_[i];
            if (!p.dot || std::abs(spotX(i) - x) > 1 || std::abs(spotY(i) - y) > 1) continue;
            p.dot = false; p.flower = true; p.ringing = false; p.anim = 1; p.born = ++serial_;
            const double f = pos_ - std::floor(pos_);
            int pts = 10;
            if (f < 0.2 || f > 0.8) pts += 5;                        // on the beat
            if (movedX_ > 0 && movedY_ > 0) pts += 5;                // both knobs turning
            score_ = std::min(9999, score_ + pts * combo_);
            combo_ = std::min(8, combo_ + 1); maxCombo_ = std::max(maxCombo_, combo_); idleBeats_ = 0;
            caught_ = i;
            if (flowers() > kMaxFlowers)
            {
                Spot* old = nullptr;
                for (auto& q : spot_) if (q.flower && (!old || q.born < old->born)) old = &q;
                if (old) *old = Spot{};
            }
            spawn();
        }
    }
    void finish()
    {
        dropDots(); state_ = sOver; newBest_ = score_ > best_[0];
        int v = score_;
        for (int& b : best_) if (v > b) std::swap(v, b);
        for (int k = 0; k < 5; ++k) push(keyBase(chord_.root) + (k < 4 ? chord_.iv[k] : 12) + (k == 3 && chord_.colour ? 3 : 0), 0.6f, -0.5f + 0.25f * (float)k, 0.09f * (float)k, -1, -1);
    }

    // ---- notes ----
    void play(int midi, float vel, float pan, const Settings& s)
    {
        while (midi > 98) midi -= 12;
        bells_.play(midiHz((float)midi + 0.03f * rng_.bi()), s.tone, clampf(vel, 0.05f, 1.0f), pan, fs_, rng_);
        ++notes_;
    }
    void push(int midi, float vel, float pan, float secs, int x, int y)
    {
        for (auto& q : q_) if (q.wait < 0) { q.wait = (int)(secs * fs_); q.midi = midi; q.vel = vel; q.pan = pan; q.x = x; q.y = y; return; }
    }
    void glow(int x, int y)
    {
        if (x < 0 || y < 0) return;
        // light the pieces of line that touch this point
        for (int cy = std::max(0, y - 1); cy <= std::min(kH - 1, y); ++cy)
            for (int cx = std::max(0, x - 1); cx <= std::min(kW - 1, x); ++cx) if (cells_[(size_t)cy][(size_t)cx]) hot_[(size_t)cy][(size_t)cx] = 5;
    }

    void tick(float dt, const Settings& s, double bpm)
    {
        movedX_ = std::max(0.0f, movedX_ - dt); movedY_ = std::max(0.0f, movedY_ - dt);
        const int step = (int)(dt * fs_ + 0.5f);
        for (auto& q : q_) if (q.wait >= 0 && (q.wait -= step) < 0) { q.wait = -1; play(q.midi, q.vel, q.pan, s); glow(q.x, q.y); }
        if (rattle_ > 0)
        {
            rattle_ -= dt;
            if (rng_.uni() < dt * 130.0f) perc_.hit(hBead, 0.25f + 0.75f * rng_.uni() * std::min(1.0f, rattle_ * 2.0f + 0.2f), rng_.bi(), fs_, rng_);
        }
        const float want = running_ ? std::min(1.0f, (float)(ink_ + 6 * flowers()) / 26.0f) : 0.0f;
        energy_ += (want - energy_) * dt * (want > energy_ ? 0.9f : 1.6f);
        if (!running_) return;

        const double bars = (double)(1 << std::clamp(s.sweep, 0, 3)), beatsPer = 4.0 * bars;
        double where = (pos_ + 2e-6) / beatsPer; where -= std::floor(where);   // the same hair of tolerance as stepAt()
        sweepPos_ = (float)(where * kW);

        const int64_t b = (int64_t)std::floor(pos_ + 1e-6);
        if (b != lastBeat_) { lastBeat_ = b; ++beatCount_; onBeat(s); }

        const int deg = heldNote_ >= 0 ? heldDeg_ : journeyDef(s.journey).deg[std::clamp((int)(where * 4.0), 0, 3)];
        const int id = deg + 8 * s.key + 128 * s.scale;
        if (id != lastDeg_) { lastDeg_ = id; chord_ = makeChord(s.key, s.scale, deg); voicePad(); }

        const float sw = grooveDef(s.groove).swing + 0.33f * s.swing * 0.01f;
        const int per = s.snap == 0 ? 2 : (s.snap == 1 ? 4 : 3), drumPer = s.snap == 2 ? 3 : 4;
        int64_t n;
        if ((n = stepAt(drumPer, drumPer == 4 ? sw : 0)) != lastDrum_) { lastDrum_ = n; drums(n, drumPer, s, bpm); }
        if ((n = stepAt(per, per == 4 ? sw : 0)) != lastStep_) { lastStep_ = n; melody(n, per, s, bpm); }
    }
    int64_t stepAt(int per, float sw) const
    {
        const double f = pos_ * per + 1e-6; int64_t i = (int64_t)std::floor(f);
        if ((i & 1) && f - (double)i < sw) --i;               // off-beats arrive late
        return i;
    }
    void onBeat(const Settings& s)
    {
        static const int life[5] = { 0, 32, 16, 8, 4 };
        const int bars = life[std::clamp(s.fade, 0, 4)];
        if (bars)
        {
            bool any = false;
            for (int y = 0; y < kH; ++y) for (int x = 0; x < kW; ++x)
                if (cells_[(size_t)y][(size_t)x] && beatCount_ - age_[(size_t)y][(size_t)x] > (uint32_t)(bars * 4)) { cells_[(size_t)y][(size_t)x] = 0; any = true; }
            if (any) countInk();
        }
        if (state_ != sGame) return;
        if (--beatsLeft_ < 0) { beatsLeft_ = 0; finish(); return; }
        if (++idleBeats_ >= 10) { idleBeats_ = 0; if (combo_ > 1) --combo_; }
    }
    void voicePad()
    {
        // close position between E3 and D#4: third, fifth, seventh, and the ninth when it is clean (else the root)
        int n[5], k = 0;
        auto put = [&](int pc) { int m = 52 + (((pc - 52) % 12) + 12) % 12; n[k++] = m; };
        put(chord_.root + chord_.iv[1]); put(chord_.root + chord_.iv[2]); put(chord_.root + chord_.iv[3]); put(chord_.root + (chord_.colour ? 2 : 0));
        n[k++] = 40 + (((chord_.root - 40) % 12) + 12) % 12;
        pad_.chord(n, k, fs_);
    }

    bool layer(int need) const { return state_ != sGame || combo_ >= need; }     // the game brings the band in one by one

    void drums(int64_t n, int per, const Settings& s, double bpm)
    {
        const Groove& g = grooveDef(s.groove);
        const int i16 = (int)(((n % (4 * per)) + 4 * per) % (4 * per)) * 16 / (4 * per);
        auto lvl = [&](const char* p) { return (float)(p[i16] - '0') * (1.0f / 9.0f) * (0.9f + 0.1f * rng_.bi()); };
        const float e = std::sqrt(energy_);
        if (e > 0.05f)
        {
            float v;
            // the more line there is around the sweep, the busier the hands
            int close = 0; const int c = (int)sweepPos_;
            for (int x = c; x < std::min(kW, c + 4); ++x) for (int y = 0; y < kH; ++y) close += cells_[(size_t)y][(size_t)x] != 0;
            const float busy = std::min(1.0f, 0.35f + 0.13f * (float)close);
            if ((v = lvl(g.thump)) > 0 && layer(3)) perc_.hit(hThump, v * e, 0, fs_, rng_);
            if ((v = lvl(g.wood)) > 0 && layer(2))  perc_.hit(hWood, v * e * busy, 0.45f, fs_, rng_);
            if ((v = lvl(g.tick)) > 0 && !(s.groove == 5 && rng_.uni() > 0.45f)) perc_.hit(hTick, v * e * busy, s.groove == 5 ? rng_.bi() : -0.35f, fs_, rng_);
            if ((v = lvl(g.shake)) > 0 && layer(2)) perc_.hit(hShake, v * e * busy, 0.3f, fs_, rng_);
            if ((v = lvl(g.snap)) > 0 && layer(4))  perc_.hit(hSnap, v * e, -0.1f, fs_, rng_);
        }
        const float b = lvl(g.bass);
        if (b > 0 && energy_ > 0.08f && layer(2))
        {
            const int root = 33 + (((chord_.root - 33) % 12) + 12) % 12;
            const int m = i16 > 8 && b < 0.5f ? root + 7 : root;                 // light notes late in the bar answer on the fifth
            bass_.play(m > 45 ? m - 12 : m, (0.45f + 0.55f * b) * e, (float)(60.0 / bpm) * (i16 == 0 ? 1.4f : 0.6f), fs_);
        }
    }

    // One beat division: the pen's own note, then whatever the sweep has just passed over.
    void melody(int64_t n, int per, const Settings& s, double bpm)
    {
        const float stepSecs = (float)(60.0 / (bpm * per));
        const bool strong = ((n % per) + per) % per == 0;
        const Groove& g = grooveDef(s.groove);
        const int i16 = (int)(((n % (4 * per)) + 4 * per) % (4 * per)) * 16 / (4 * per);

        if (caught_ >= 0)      // a dot was caught: a chord opens around its note
        {
            const int r = rowToMidi(kH - 1 - spotY(caught_), s.key, s.scale), m = toChord(r, chord_);
            const float p = panOf(spotX(caught_));
            push(m, 0.85f, p, 0, -1, -1); push(toChord(m + 4, chord_), 0.55f, -p, stepSecs * 0.5f, -1, -1); push(toChord(m + 8, chord_), 0.5f, p * 0.5f, stepSecs, -1, -1);
            if (combo_ >= 5) push(toChord(m + 12, chord_), 0.4f, -p * 0.5f, stepSecs * 1.5f, -1, -1);
            caught_ = -1; livePending_ = false;
        }
        else if (livePending_)
        {
            const int to = kH - 1 - py_, d = to - liveFrom_, k = std::min(4, 1 + std::abs(d) / 3);
            const float v = std::min(0.9f, 0.42f + 0.03f * (float)liveSteps_);
            for (int i = 0; i < k; ++i)
            {
                const int row = liveFrom_ + (k == 1 ? d : d * (i + 1) / k), m = rowToMidi(row, s.key, s.scale);
                push(strong || k > 1 ? toChord(m, chord_) : m, v * (i == k - 1 ? 1.0f : 0.75f), panOf(px_), stepSecs * 0.9f * (float)i / (float)k, i == k - 1 ? px_ : -1, py_);
            }
            livePending_ = false;
        }

        // the columns since the last step
        const int col = std::min(kW - 1, (int)(sweepPos_ + 0.02f));
        int from = prevCol_ + 1;
        const bool same = col == prevCol_;
        if (prevCol_ < 0 || col < prevCol_ || col - prevCol_ > 16) from = col < prevCol_ ? 0 : col;
        prevCol_ = col;
        int budget = 5;
        if (!same)
            for (int x = from; x <= col && budget > 0; ++x)
            {
                const float late = stepSecs * (float)(x - from) / (float)std::max(1, col - from + 1);
                for (int i = 0; i < kSpots; ++i) if (spot_[i].flower && spotX(i) == x)
                {
                    const int m = toChord(rowToMidi(kH - 1 - spotY(i), s.key, s.scale) + 12, chord_);
                    push(m, 0.42f, panOf(x), late, -1, -1); spot_[i].ringing = true; spot_[i].anim = 1; --budget;
                }
                budget -= column(x, late, budget, stepSecs, strong, s);
            }
        // flat lines that are already sounding pulse with the groove
        const float pulse = (float)(g.pulse[i16] - '0') / 9.0f;
        if (pulse > 0 && budget > 0)
        {
            int rows[kH], k = 0;
            for (int y = 0; y < kH; ++y) if (left(col, y) && right(col, y) && !up(col, y) && !down(col, y)) rows[k++] = y;
            if (k)
            {
                const int y = rows[(turn_++) % k], m = toChord(rowToMidi(kH - 1 - y, s.key, s.scale), chord_);
                push(m, 0.30f + 0.38f * pulse, panOf(col), 0, col, y);
            }
        }
    }

    // What starts in this column? Returns how many notes it used.
    int column(int x, float late, int budget, float stepSecs, bool strong, const Settings& s)
    {
        int used = 0;
        for (int y = 0; y < kH && used < budget; ++y)
        {
            if (!lit(x, y) || up(x, y)) continue;                       // only the top point of each run
            int y1 = y; while (y1 < kH - 1 && down(x, y1)) ++y1;
            const bool corner = y1 > y;
            if (corner)                                                  // an upright: strum it, starting where the line came in
            {
                const bool fromTop = left(x, y) || (!left(x, y1) && (x & 1));
                const int span = y1 - y, k = std::min(budget - used, std::min(5, 2 + span / 4));
                int last = -1, laid = 0;
                for (int i = 0; i < k; ++i)
                {
                    const int yy = fromTop ? y + span * i / std::max(1, k - 1) : y1 - span * i / std::max(1, k - 1);
                    const int m = toChord(rowToMidi(kH - 1 - yy, s.key, s.scale), chord_);
                    if (m == last) continue;
                    last = m; push(m, 0.66f - 0.05f * (float)i, panOf(x) + 0.1f * (float)(i - 2), late + stepSecs * 0.24f * (float)laid++, x, yy);
                }
                used += std::max(1, laid);
                if (energy_ > 0.05f) perc_.hit(hCorner, 0.32f + 0.02f * (float)span, panOf(x), fs_, rng_);
            }
            else if (slope(x, y) || !left(x, y))                          // a slope, or the start of a line: a melody note
            {
                // on a slope every other point is enough: it sings instead of rattling
                if (slope(x, y) && (x & 1) && !strong && right(x, y) == left(x, y)) { continue; }
                const int m = rowToMidi(kH - 1 - y, s.key, s.scale);
                push(strong ? toChord(m, chord_) : m, strong ? 0.66f : 0.52f, panOf(x), late, x, y); ++used;
            }
            y = y1;
        }
        return used;
    }

    void chunk(float* l, float* r, int n, const Settings& s, double bpm)
    {
        float al[kChunk] = {}, ar[kChunk] = {}, bl[kChunk] = {}, br[kChunk] = {}, pl[kChunk] = {}, pr[kChunk] = {}, wl[kChunk], wr[kChunk];
        const float lead = s.lead * 0.0125f, rh = s.rhythm * 0.0125f;
        bells_.render(al, ar, n, rng_);
        const double beat = pos_ - std::floor(pos_);
        const float pump = 1.0f - 0.16f * std::min(1.0f, rh) * (float)((1.0 - beat) * (1.0 - beat));
        const float cut = (420.0f + 1700.0f * meanRow_) * (1.0f + 0.25f * std::sin((float)std::fmod(pos_ * 0.19, 1.0) * kTwoPi));
        pad_.render(waves_, bl, br, n, s.pad * 0.0125f * energy_ * pump * (layer(1) ? 1.0f : 0.0f), cut, fs_);
        bass_.render(waves_, pl, pr, n, s.bass * 0.0125f * 0.125f);
        float cl[kChunk] = {}, cr[kChunk] = {};
        perc_.render(cl, cr, n, 0.50f * std::max(rh, rattle_ > 0.0f ? 0.4f : 0.0f), rng_);
        // the pen: graphite on powder, right where it is drawn
        if (scratch_ > 1e-3f)
        {
            const float pan = panOf(px_) * 0.6f, gl = 0.045f * (1 - pan), gr = 0.045f * (1 + pan), dec = std::exp(-1.0f / (0.045f * fs_));
            for (int i = 0; i < n; ++i)
            {
                scratchLp_ += 0.45f * (rng_.bi() - scratchLp_); scratchHp_ += 0.16f * (scratchLp_ - scratchHp_);
                scratchEnv_ += 0.004f * (scratch_ - scratchEnv_);
                const float v = (scratchLp_ - scratchHp_) * scratchEnv_ * std::max(rh, 0.25f);
                cl[i] += v * gl; cr[i] += v * gr; scratch_ *= dec;
            }
        }
        for (int i = 0; i < n; ++i)
        {
            al[i] *= lead; ar[i] *= lead;
            wl[i] = al[i] + 0.35f * bl[i] + 0.22f * cl[i]; wr[i] = ar[i] + 0.35f * br[i] + 0.22f * cr[i];
            al[i] = al[i] + 0.8f * bl[i] + pl[i] + cl[i]; ar[i] = ar[i] + 0.8f * br[i] + pr[i] + cr[i];
        }
        if (wiping_) wiping_ = room_.wipe();
        else room_.render(wl, wr, al, ar, n, s.echo * 0.01f, s.space * 0.01f, (float)(60.0 / bpm) * (s.snap == 2 ? 2.0f / 3.0f : 0.75f) * fs_);
        const float vol = s.volume * s.volume * 0.0001f * 2.1f;
        for (int i = 0; i < n; ++i)
        {
            vol_ += 0.002f * (vol - vol_);
            l[i] = safe(al[i] * vol_); r[i] = safe(ar[i] * vol_);
        }
        if (hush_ > 0)                                         // STOP: 12 ms down to nothing, then forget what was ringing
        {
            const float d = 1.0f / (0.012f * fs_);
            for (int i = 0; i < n; ++i) { hush_ = std::max(0.0f, hush_ - d); l[i] *= hush_; r[i] *= hush_; }
            if (hush_ <= 0) { quiet(); energy_ = 0; lastDeg_ = -1; wiping_ = true; }      // PLAY may be on again: voice its pad anew
        }
    }
    // Straight up to 0.6, then a smooth shoulder that never passes 0.95.
    static float safe(float x)
    {
        const float a = std::fabs(x);
        if (!(a > 0.6f)) return a <= 0.6f ? x : 0.0f;
        const float t = (a - 0.6f) / 0.35f, y = 0.6f + 0.35f * (t / (1.0f + t));
        return x < 0 ? -y : y;
    }

    float fs_ = 44100;
    Bells bells_; Pad pad_; Bass bass_; Perc perc_; Room room_; Waves waves_; Rng rng_;
    Later q_[40];
    Cells cells_{}; Hot hot_{};
    std::array<std::array<uint32_t, kW>, kH> age_{};
    Spot spot_[kSpots];
    Chord chord_;
    int state_ = sTitle; bool running_ = false, locked_ = false, wasPlaying_ = false, newBest_ = false, livePending_ = false, stopped_ = false, wiping_ = false;
    int px_ = 32, py_ = 12, ink_ = 0, liveFrom_ = 0, liveSteps_ = 0, caught_ = -1, turn_ = 0, prevCol_ = -1;
    int score_ = 0, combo_ = 1, maxCombo_ = 1, idleBeats_ = 0, beatsLeft_ = 0, best_[kScores] = {};
    int heldNote_ = -1, heldDeg_ = 0, lastDeg_ = -1; long notes_ = 0;
    uint32_t beatCount_ = 0, serial_ = 0, frame_ = 0;
    double pos_ = 0; int64_t lastStep_ = -1, lastDrum_ = -1, lastBeat_ = -1;
    float sweepPos_ = 0, meanRow_ = 0.5f, energy_ = 0, scratch_ = 0, scratchEnv_ = 0, scratchLp_ = 0, scratchHp_ = 0, rattle_ = 0, movedX_ = 0, movedY_ = 0, vol_ = 0, hush_ = 0;
};

} // namespace etchez
