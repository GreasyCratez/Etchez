// EtchezSound.h - what Etchez sounds like: struck bodies, a warm chord pad, a round bass, small percussion, the pen's
// scratch, a tempo echo and a wide reverb with a little shimmer.
//
// Realtime: every buffer is allocated in the constructor. Trig and pow run only when a note starts, never per sample.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
#pragma once

#include "EtchezTables.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace etchez {

constexpr float kTwoPi = 6.28318530717958647692f;
constexpr int   kChunk = 32;              // the engine renders and keeps time in slices of this many samples

inline float clampf(float v, float lo, float hi) { return v > lo ? (v < hi ? v : hi) : lo; }   // NaN gives lo
inline float midiHz(float m) { return 440.0f * std::pow(2.0f, (m - 69.0f) / 12.0f); }

struct Rng
{
    uint32_t s = 0x9E3779B9u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
    float bi()  { return uni() * 2.0f - 1.0f; }
};

// ---- Struck and bowed notes: up to 8 decaying sine partials, each a rotating vector ------------------------------------
struct BellVoice
{
    bool  on = false;
    int   n = 0;
    float re[8], im[8], c[8], s[8];
    float gl = 0, gr = 0;
    float env = 0, envInc = 1;
    float knock = 0, knockMul = 0, knockLp = 0;
    float lastL = 0, lastR = 0, loud = 0;

    void start(float hz, const Tone& t, float vel, float pan, float fs, Rng& rng)
    {
        n = 0;
        // high notes die sooner, like real bars and strings; soft notes are darker
        const float reg = std::pow(261.6f / hz, 0.45f), bright = 0.45f + 0.55f * vel;
        float tilt = 1.0f;
        for (int k = 0; k < t.n; ++k)
        {
            const float f = hz * t.ratio[k];
            if (f > 0.40f * fs || f > 14000.0f) continue;
            const float d = std::pow(10.0f, -3.0f / (std::max(0.04f, t.t60[k] * reg) * fs));
            const float w = kTwoPi * f / fs;
            c[n] = std::cos(w) * d; s[n] = std::sin(w) * d;
            tilt = t.ratio[k] < 1.5f ? 1.0f : bright;
            const float a = t.amp[k] * tilt;
            const float ph = t.attackMs > 8.0f ? rng.uni() * kTwoPi : 0.0f;      // struck notes start at zero: no click
            re[n] = std::cos(ph) * a; im[n] = std::sin(ph) * a;
            ++n;
        }
        // the ear hears high notes louder: ease them down
        const float lev = 0.20f * t.level * vel * std::pow(330.0f / std::max(hz, 110.0f), 0.28f);
        const float p = clampf(pan, -1.0f, 1.0f) * 0.7f;
        gl = lev * std::sqrt(0.5f * (1.0f - p)); gr = lev * std::sqrt(0.5f * (1.0f + p));
        env = 0; envInc = 1.0f / std::max(8.0f, t.attackMs * 0.001f * fs);
        knock = t.knock * vel; knockMul = std::exp(-1.0f / (0.004f * fs)); knockLp = 0;
        on = n > 0; loud = 1;
    }

    void render(float* l, float* r, int len, Rng& rng)
    {
        float buf[kChunk] = {};
        for (int k = 0; k < n; ++k)
        {
            float x = re[k], y = im[k]; const float cc = c[k], ss = s[k];
            for (int i = 0; i < len; ++i) { buf[i] += y; const float nx = x * cc - y * ss; y = x * ss + y * cc; x = nx; }
            re[k] = x; im[k] = y;
        }
        if (knock > 1e-4f)
            for (int i = 0; i < len; ++i) { knockLp += 0.35f * (rng.bi() * knock - knockLp); buf[i] += knockLp; knock *= knockMul; }
        for (int i = 0; i < len; ++i)
        {
            if (env < 1.0f) env = std::min(1.0f, env + envInc);
            const float v = buf[i] * env * (2.0f - env);
            lastL = v * gl; lastR = v * gr;
            l[i] += lastL; r[i] += lastR;
        }
        loud = 0;
        for (int k = 0; k < n; ++k) loud += re[k] * re[k] + im[k] * im[k];
        loud *= gl * gl + gr * gr;
        if (loud < 1e-9f && env >= 1.0f) on = false;
    }
};

class Bells
{
public:
    void clear() { for (auto& v : v_) v.on = false; dl_ = dr_ = 0; }
    void play(float hz, int tone, float vel, float pan, float fs, Rng& rng)
    {
        BellVoice* best = nullptr;
        for (auto& v : v_) if (!v.on) { best = &v; break; }
        if (!best)
        {
            best = &v_[0];
            for (auto& v : v_) if (v.loud < best->loud) best = &v;
            dl_ += best->lastL; dr_ += best->lastR;      // let the stolen note slide to zero instead of stopping dead
        }
        best->start(hz, toneDef(tone), vel, pan, fs, rng);
    }
    void render(float* l, float* r, int len, Rng& rng)
    {
        for (auto& v : v_) if (v.on) v.render(l, r, len, rng);
        if (std::fabs(dl_) + std::fabs(dr_) > 1e-6f)
            for (int i = 0; i < len; ++i) { l[i] += dl_; r[i] += dr_; dl_ *= 0.985f; dr_ *= 0.985f; }
    }
    int active() const { int k = 0; for (auto& v : v_) k += v.on; return k; }
private:
    BellVoice v_[18];
    float dl_ = 0, dr_ = 0;
};

// ---- Pad and bass read one mellow wavetable each ------------------------------------------------------------------------
class Waves
{
public:
    static constexpr int kBits = 10, kSize = 1 << kBits;
    Waves() : pad_(kSize + 1), bass_(kSize + 1)
    {
        fill(pad_,  { 1, .52f, .30f, .19f, .13f, .085f, .06f, .042f, .03f, .02f, .013f, .008f });
        fill(bass_, { 1, .32f, .14f, .05f, .02f });
    }
    static float read(const std::vector<float>& t, uint32_t ph)
    {
        const uint32_t i = ph >> (32 - kBits);
        const float f = (float)(ph & ((1u << (32 - kBits)) - 1)) * (1.0f / (float)(1u << (32 - kBits)));
        return t[i] + f * (t[i + 1] - t[i]);
    }
    const std::vector<float>& pad() const { return pad_; }
    const std::vector<float>& bass() const { return bass_; }
private:
    static void fill(std::vector<float>& t, std::initializer_list<float> amps)
    {
        float peak = 0; std::fill(t.begin(), t.end(), 0.0f);
        int h = 1;
        for (float a : amps) { for (int i = 0; i < kSize; ++i) t[(size_t)i] += a * std::sin(kTwoPi * (float)(h * i % kSize) / kSize + 0.7f * (float)(h * h)); ++h; }
        for (float v : t) peak = std::max(peak, std::fabs(v));
        for (float& v : t) v /= peak;
        t[kSize] = t[0];
    }
    std::vector<float> pad_, bass_;
};

struct PadVoice { int midi = -1; bool held = false; uint32_t a = 0, b = 0, c = 0, ia = 0, ib = 0, ic = 0; float env = 0, pan = 0; };

class Pad
{
public:
    void clear() { for (auto& v : v_) v = PadVoice{}; for (float& f : z_) f = 0; }
    void chord(const int* notes, int n, float fs)       // notes both chords share keep ringing
    {
        for (auto& v : v_) v.held = false;
        for (int k = 0; k < n; ++k)
        {
            PadVoice* slot = nullptr;
            for (auto& v : v_) if (v.midi == notes[k] && v.env > 0.001f) slot = &v;
            if (!slot)
            {
                for (auto& v : v_) if (!v.held && v.env <= 0.001f) { slot = &v; break; }
                if (!slot) { slot = nullptr; float q = 9; for (auto& v : v_) if (!v.held && v.env < q) { q = v.env; slot = &v; } }
                if (!slot) return;
                const float hz = midiHz((float)notes[k]), k32 = 4294967296.0f / fs;
                slot->midi = notes[k];
                slot->ia = (uint32_t)(hz * 0.9978f * k32); slot->ib = (uint32_t)(hz * 1.0024f * k32); slot->ic = (uint32_t)(hz * 1.0002f * k32);
                slot->pan = ((k & 1) ? 0.35f : -0.35f);
                if (slot->env <= 0.001f) { slot->a = 0x20000000u * (uint32_t)k; slot->b = 0x70000000u + 0x31000000u * (uint32_t)k; slot->c = 0xB0000000u; }
            }
            slot->held = true;
        }
    }
    void release() { for (auto& v : v_) v.held = false; }
    void render(const Waves& w, float* l, float* r, int len, float gain, float cutoff, float fs)
    {
        const float up = 1.0f - std::exp(-(float)len / (0.55f * fs)), down = 1.0f - std::exp(-(float)len / (0.85f * fs));
        float bl[kChunk] = {}, br[kChunk] = {};
        bool any = false;
        for (auto& v : v_)
        {
            const float target = v.held ? 1.0f : 0.0f, e0 = v.env;
            v.env += (target - v.env) * (v.held ? up : down);
            if (!v.held && v.env < 0.0008f) { v.env = 0; if (e0 <= 0.0f) { v.midi = -1; continue; } }
            any = true;
            const float de = (v.env - e0) / (float)len; float e = e0;
            const float pl = 1.0f - 0.5f * std::max(0.0f, v.pan), pr = 1.0f + 0.5f * std::min(0.0f, v.pan);
            for (int i = 0; i < len; ++i)
            {
                const float m = Waves::read(w.pad(), v.c) * 0.6f;
                bl[i] += (Waves::read(w.pad(), v.a) + m) * e * pl; br[i] += (Waves::read(w.pad(), v.b) + m) * e * pr;
                v.a += v.ia; v.b += v.ib; v.c += v.ic; e += de;
            }
        }
        gain_ += (gain - gain_) * std::min(1.0f, (float)len / (0.05f * fs));
        if (!any && std::fabs(z_[1]) + std::fabs(z_[3]) < 1e-6f) return;
        const float g = 1.0f - std::exp(-kTwoPi * clampf(cutoff, 120.0f, 7000.0f) / fs), k = 0.055f * gain_;
        for (int i = 0; i < len; ++i)
        {
            z_[0] += g * (bl[i] - z_[0]); z_[1] += g * (z_[0] - z_[1]);
            z_[2] += g * (br[i] - z_[2]); z_[3] += g * (z_[2] - z_[3]);
            l[i] += z_[1] * k; r[i] += z_[3] * k;
        }
    }
private:
    PadVoice v_[10];
    float z_[4] = {}, gain_ = 0;
};

class Bass
{
public:
    void clear() { env_ = tgt_ = 0; }
    void play(int midi, float vel, float secs, float fs)
    {
        inc_ = (uint32_t)(midiHz((float)midi) * 4294967296.0f / fs);
        tgt_ = vel; left_ = (int)(secs * fs); fs_ = fs;
    }
    void render(const Waves& w, float* l, float* r, int len, float gain)
    {
        if (tgt_ <= 0 && env_ < 1e-5f) return;
        const float up = 1.0f / (0.007f * fs_), down = 1.0f / (0.16f * fs_), sag = 1.0f - 1.0f / (0.9f * fs_);
        for (int i = 0; i < len; ++i)
        {
            if (left_ > 0) --left_; else tgt_ = 0;
            tgt_ *= sag;
            env_ += (tgt_ - env_) * (tgt_ > env_ ? up : down);
            gain_ += 0.001f * (gain - gain_);
            const float v = Waves::read(w.bass(), ph_) * env_ * gain_; ph_ += inc_;
            l[i] += v; r[i] += v;
        }
    }
private:
    uint32_t ph_ = 0, inc_ = 0;
    float env_ = 0, tgt_ = 0, gain_ = 0, fs_ = 44100;
    int left_ = 0;
};

// ---- Small percussion: a sine body plus filtered noise --------------------------------------------------------------------
enum Hit { hThump, hWood, hTick, hShake, hSnap, hCorner, hBead, kNumHits };

class Perc
{
public:
    void clear() { for (auto& v : v_) v = V{}; }
    void hit(int kind, float vel, float pan, float fs, Rng& rng)
    {
        V* v = &v_[0];
        for (auto& c : v_) { if (c.a + c.n < 1e-4f) { v = &c; break; } if (c.a + c.n < v->a + v->n) v = &c; }
        struct D { float hz, sweep, body, bodyT, noise, noiseT, fc, q, rise; };
        static const D d[kNumHits] = {
            { 47, 58, .62f, .20f, .05f, .010f,  900, .7f, .0015f },   // thump: a soft felt kick
            { 830, 0, .26f, .045f, .05f, .006f, 1900, 1.2f, .0006f }, // wood block
            { 0, 0,   0, .01f,    .34f, .010f,  4600, 1.6f, .0004f }, // tick: a dry fingertip
            { 0, 0,   0, .01f,    .13f, .045f,  7200, .8f,  .012f },  // shaker
            { 190, 0, .09f, .05f, .30f, .075f,  1750, 1.1f, .0010f }, // finger snap
            { 1240, 0, .22f, .060f, .08f, .008f, 3000, 1.5f, .0006f },// corner: claves
            { 0, 0,   0, .01f,    .22f, .012f,  3300, 2.6f, .0006f }, // beads rattling inside the frame
        };
        const D& p = d[kind];
        const float var = 1.0f + 0.05f * rng.bi(), k32 = 4294967296.0f / fs;
        v->ph = 0; v->inc = p.hz * var * k32; v->sw = p.sweep * k32; v->swMul = std::exp(-1.0f / (0.028f * fs));
        v->a = p.body * vel; v->aMul = std::exp(-1.0f / (p.bodyT * fs));
        v->n = p.noise * vel; v->nMul = std::exp(-1.0f / (p.noiseT * var * fs));
        v->g = std::tan(3.14159265f * std::min(p.fc * var / fs, 0.4f)); v->k = 1.0f / p.q;
        v->a1 = 1.0f / (1.0f + v->g * (v->g + v->k)); v->b1 = v->b2 = 0;
        v->rise = 0; v->riseInc = 1.0f / (p.rise * fs);
        const float q = clampf(pan, -1, 1) * 0.6f;
        v->gl = std::sqrt(0.5f * (1 - q)); v->gr = std::sqrt(0.5f * (1 + q));
    }
    void render(float* l, float* r, int len, float gain, Rng& rng)
    {
        for (auto& v : v_)
        {
            if (v.a + v.n < 1e-4f) continue;
            for (int i = 0; i < len; ++i)
            {
                if (v.rise < 1) v.rise = std::min(1.0f, v.rise + v.riseInc);
                v.ph += (uint32_t)(v.inc + v.sw); v.sw *= v.swMul;
                const float x = (float)(int32_t)v.ph * (1.0f / 2147483648.0f);        // -1..1
                const float body = 4.0f * x * (1.0f - std::fabs(x)) * v.a;            // parabolic sine
                const float in = rng.bi() * v.n, v3 = in - v.b2;
                const float bp = v.a1 * (v.b1 + v.g * v3), lp = v.b2 + v.g * bp;
                v.b1 = 2 * bp - v.b1; v.b2 = 2 * lp - v.b2;
                const float o = (body + bp * v.k * 2.0f) * v.rise * gain;
                l[i] += o * v.gl; r[i] += o * v.gr;
                v.a *= v.aMul; v.n *= v.nMul;
            }
        }
    }
private:
    struct V { uint32_t ph = 0; float inc = 0, sw = 0, swMul = 0, a = 0, aMul = 0, n = 0, nMul = 0, g = 0, k = 1, a1 = 0, b1 = 0, b2 = 0, rise = 0, riseInc = 1, gl = 0, gr = 0; };
    V v_[10];
};

// ---- The room: ping-pong echo in time, then an 8-line reverb with an octave of shimmer -------------------------------------
class Room
{
public:
    static constexpr int N = 8;
    Room()
    {
        el_.assign(kEcho, 0); er_.assign(kEcho, 0); sh_.assign(kShift, 0);
        for (auto& b : line_) b.assign(kLine, 0);
        for (auto& b : diff_) b.assign(kDiff, 0);
    }
    void prepare(float fs)
    {
        fs_ = fs;
        static const float ms[N] = { 47.3f, 55.9f, 63.7f, 71.9f, 80.3f, 89.1f, 97.7f, 107.3f }, dm[4] = { 5.3f, 7.9f, 11.3f, 16.1f };
        for (int k = 0; k < N; ++k) len_[k] = std::min((float)(kLine - 64), ms[k] * 0.001f * fs);
        for (int k = 0; k < 4; ++k) { dl_[k] = std::min(kDiff - 1, (int)(dm[k] * 0.001f * fs)); dl_[k + 4] = std::min(kDiff - 1, (int)(dm[k] * 1.13f * 0.001f * fs)); }
        dtS_ = 0.4f * fs; win_ = 0.075f * fs; hp_ = 1.0f - kTwoPi * 140.0f / fs;
        clear();
    }
    void clear()
    {
        std::fill(el_.begin(), el_.end(), 0.0f); std::fill(er_.begin(), er_.end(), 0.0f); std::fill(sh_.begin(), sh_.end(), 0.0f);
        for (auto& b : line_) std::fill(b.begin(), b.end(), 0.0f);
        for (auto& b : diff_) std::fill(b.begin(), b.end(), 0.0f);
        for (int k = 0; k < N; ++k) lp_[k] = 0;
        fl_ = fr_ = hl_ = hr_ = xl_ = xr_ = slp_ = shp_ = 0;
    }
    // Empty the tails a slice at a time, so STOP never costs the audio thread one long block. True while there is more to do.
    bool wipe()
    {
        constexpr int kSlice = 4096;
        std::vector<float>* all[3 + N + 8] = { &el_, &er_, &sh_ };
        for (int k = 0; k < N; ++k) all[3 + k] = &line_[k];
        for (int k = 0; k < 8; ++k) all[3 + N + k] = &diff_[k];
        std::vector<float>& b = *all[wipeB_];
        const int n = std::min(kSlice, (int)b.size() - wipeAt_);
        std::fill(b.begin() + wipeAt_, b.begin() + wipeAt_ + n, 0.0f);
        wipeAt_ += n;
        if (wipeAt_ < (int)b.size()) return true;
        wipeAt_ = 0;
        if (++wipeB_ < 3 + N + 8) return true;
        wipeB_ = 0;
        for (int k = 0; k < N; ++k) lp_[k] = 0;
        fl_ = fr_ = hl_ = hr_ = xl_ = xr_ = slp_ = shp_ = 0;
        return false;
    }
    // in: the send (dl, dr). out: added to l, r. echo, space 0..1, delay in samples.
    void render(const float* dl, const float* dr, float* l, float* r, int len, float echo, float space, float delay)
    {
        delay = clampf(delay, 400.0f, (float)(kEcho - 8));
        const float fb = 0.22f + 0.46f * echo, eg = 0.62f * echo;
        const float t60 = 1.4f + 7.0f * space * space, damp = 0.36f - 0.14f * space, rg = 0.10f * space + 0.62f * space * space;
        if (t60 != t60_) { t60_ = t60; for (int k = 0; k < N; ++k) g_[k] = std::pow(10.0f, -3.0f * len_[k] / (t60 * fs_)); }
        float mod[N];
        for (int k = 0; k < N; ++k) { lfo_[k] += (0.11f + 0.043f * (float)k) * (float)len / fs_; lfo_[k] -= std::floor(lfo_[k]); const float x = 1 - 2 * lfo_[k]; mod[k] = 4 * x * (1 - std::fabs(x)) * 0.00032f * fs_; }
        const float shim = 0.16f * space;
        for (int i = 0; i < len; ++i)
        {
            dtS_ += 0.00025f * (delay - dtS_);
            const float a = readLin(el_, ew_, dtS_), b = readLin(er_, ew_, dtS_);
            fl_ += 0.30f * (a - fl_); fr_ += 0.30f * (b - fr_);                          // each repeat is darker
            const float ha = fl_ - xl_ + hp_ * hl_, hb = fr_ - xr_ + hp_ * hr_; xl_ = fl_; xr_ = fr_; hl_ = ha; hr_ = hb;   // and thinner
            el_[(size_t)ew_] = 0.72f * dl[i] + 0.28f * dr[i] + hb * fb; er_[(size_t)ew_] = 0.55f * dr[i] * echo + ha * (fb + 0.18f);
            ew_ = (ew_ + 1) & (kEcho - 1);
            const float eL = ha * eg, eR = hb * eg;

            float x = dl[i] + eL * 0.7f, y = dr[i] + eR * 0.7f;
            for (int k = 0; k < 4; ++k) { x = allpass(k, x); y = allpass(k + 4, y); }
            dw_ = (dw_ + 1) & (kDiff - 1);
            float o[N];
            for (int k = 0; k < N; ++k)
            {
                const float v = readLin(line_[k], lw_, len_[k] + mod[k]) * g_[k];
                lp_[k] += (1.0f - damp) * (v - lp_[k]); o[k] = lp_[k];
            }
            const float wl = o[0] + o[2] - o[4] + o[6] - o[1] * 0.5f + o[5] * 0.5f, wr = o[1] + o[3] + o[5] - o[7] - o[0] * 0.5f + o[4] * 0.5f;
            // shimmer: the tail read back twice as fast through two crossfading heads, high-passed, fed in again
            sh_[(size_t)sw_] = (o[0] + o[3] + o[6] - o[5]) * 0.5f;
            sp_ -= 1.0f; if (sp_ < 0) sp_ += win_;
            float sp2 = sp_ + 0.5f * win_; if (sp2 >= win_) sp2 -= win_;
            const float t = sp_ / win_, w1 = 4 * t * (1 - t);
            const float s = readLin(sh_, sw_, sp_ + 1.0f) * w1 + readLin(sh_, sw_, sp2 + 1.0f) * (1 - w1);
            sw_ = (sw_ + 1) & (kShift - 1);
            slp_ += 0.32f * (s - slp_); shp_ += 0.04f * (slp_ - shp_);
            const float up = (slp_ - shp_) * shim;

            for (int h = 1; h < N; h <<= 1)
                for (int p = 0; p < N; p += h << 1)
                    for (int q = p; q < p + h; ++q) { const float m = o[q], n = o[q + h]; o[q] = m + n; o[q + h] = m - n; }
            for (int k = 0; k < N; ++k)
                line_[k][(size_t)lw_] = clampf(o[k] * 0.35355339f + ((k & 1) ? y : x) * ((k & 2) ? -0.35f : 0.35f) + up * ((k & 1) ? 0.5f : -0.5f), -4.0f, 4.0f);
            lw_ = (lw_ + 1) & (kLine - 1);
            l[i] += eL + wl * rg; r[i] += eR + wr * rg;
        }
    }
private:
    static constexpr int kEcho = 1 << 17, kLine = 1 << 14, kDiff = 1 << 11, kShift = 1 << 14;
    static float readLin(const std::vector<float>& b, int w, float d)
    {
        const int m = (int)b.size() - 1, i = (int)d; const float f = d - (float)i;
        const float a = b[(size_t)((w - i) & m)], c = b[(size_t)((w - i - 1) & m)];
        return a + f * (c - a);
    }
    float allpass(int k, float x)
    {
        const float z = diff_[k][(size_t)((dw_ - dl_[k]) & (kDiff - 1))], v = x + 0.6f * z;
        diff_[k][(size_t)dw_] = v; return z - 0.6f * v;
    }
    std::vector<float> el_, er_, sh_, line_[N], diff_[8];
    int ew_ = 0, lw_ = 0, dw_ = 0, sw_ = 0, dl_[8] = {}, wipeB_ = 0, wipeAt_ = 0;
    float len_[N] = {}, g_[N] = {}, lp_[N] = {}, lfo_[N] = { 0, .13f, .29f, .41f, .53f, .67f, .79f, .91f };
    float fs_ = 44100, dtS_ = 16000, win_ = 3300, sp_ = 0, t60_ = -1, hp_ = 0.98f;
    float fl_ = 0, fr_ = 0, hl_ = 0, hr_ = 0, xl_ = 0, xr_ = 0, slp_ = 0, shp_ = 0;
};

} // namespace etchez
