// EtchezTables.h - the musical and drawing data of Etchez: scales, chord journeys, grooves, voices, factory sketches.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

namespace etchez {

// ---- The drawing ----------------------------------------------------------------------------------------------------
// The pen moves over a lattice of 64 x 24 points. A line is a set of edges between neighbouring points, so the screen
// can show it as one fine unbroken stroke. Every cell (x, y) owns four possible edges:
//   1 = along its top    (x,y)-(x+1,y)      2 = down its left side (x,y)-(x,y+1)
//   4 = falling diagonal (x,y)-(x+1,y+1)    8 = rising diagonal    (x,y+1)-(x+1,y)
// Two cells side by side make one screen tile (8 bits = 256 pictures); bit 256 is its "ringing" twin.
constexpr int kW = 64, kH = 24;
constexpr int kTiles = (kW / 2) * kH;
enum Edge : uint8_t { eTop = 1, eLeft = 2, eFall = 4, eRise = 8 };

using Cells = std::array<std::array<uint8_t, kW>, kH>;   // [y][x], y = 0 is the top of the screen

// One unit step of the pen (dx, dy in -1..1).
inline void addEdge(Cells& c, int x, int y, int dx, int dy)
{
    const int x0 = dx < 0 ? x - 1 : x, y0 = dy < 0 ? y - 1 : y;
    if (x0 < 0 || x0 >= kW || y0 < 0 || y0 >= kH) return;
    uint8_t e = 0;
    if (dy == 0) e = eTop; else if (dx == 0) e = eLeft; else e = (dx == dy) ? eFall : eRise;
    c[(size_t)y0][(size_t)x0] |= e;
}

// Walk from one point to another in unit steps; fn(x, y, dx, dy) gets the point each step starts from.
template <class F> inline void walk(int x, int y, int tx, int ty, F&& fn)
{
    const int ax = std::abs(tx - x), ay = std::abs(ty - y), n = std::max(ax, ay);
    const int x0 = x, y0 = y;
    for (int i = 1; i <= n; ++i)
    {
        // rounded away from zero the same way in both directions
        const int nx = x0 + (tx >= x0 ? (2 * ax * i + n) / (2 * n) : -((2 * ax * i + n) / (2 * n)));
        const int ny = y0 + (ty >= y0 ? (2 * ay * i + n) / (2 * n) : -((2 * ay * i + n) / (2 * n)));
        fn(x, y, nx - x, ny - y);
        x = nx; y = ny;
    }
}

// ---- Harmony ----------------------------------------------------------------------------------------------------------
struct Scale { const char* name; int len; int mel[7]; int har[7]; };   // melody notes; the 7-note scale chords come from
constexpr int kNumScales = 8;
inline const Scale& scaleDef(int i)
{
    static const Scale s[kNumScales] = {
        { "Major",      7, {0, 2, 4, 5, 7, 9, 11}, {0, 2, 4, 5, 7, 9, 11} },
        { "Lydian",     7, {0, 2, 4, 6, 7, 9, 11}, {0, 2, 4, 6, 7, 9, 11} },
        { "Mixolydian", 7, {0, 2, 4, 5, 7, 9, 10}, {0, 2, 4, 5, 7, 9, 10} },
        { "Dorian",     7, {0, 2, 3, 5, 7, 9, 10}, {0, 2, 3, 5, 7, 9, 10} },
        { "Minor",      7, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 8, 10} },
        { "Pentatonic", 5, {0, 2, 4, 7, 9, 0, 0},  {0, 2, 4, 5, 7, 9, 11} },
        { "Minor Pent", 5, {0, 3, 5, 7, 10, 0, 0}, {0, 2, 3, 5, 7, 8, 10} },
        { "Hirajoshi",  5, {0, 2, 3, 7, 8, 0, 0},  {0, 2, 3, 5, 7, 8, 10} },
    };
    return s[std::clamp(i, 0, kNumScales - 1)];
}

struct Journey { const char* name; int deg[4]; };   // one chord for each quarter of the screen
constexpr int kNumJourneys = 8;
inline const Journey& journeyDef(int i)
{
    static const Journey j[kNumJourneys] = {
        { "Drift", {0, 3, 5, 3} }, { "Home",  {0, 5, 3, 4} }, { "Float", {0, 1, 0, 1} }, { "Climb", {0, 2, 3, 4} },
        { "Dusk",  {5, 3, 0, 4} }, { "Tide",  {3, 0, 4, 5} }, { "Still", {0, 0, 3, 3} }, { "One",   {0, 0, 0, 0} },
    };
    return j[std::clamp(i, 0, kNumJourneys - 1)];
}

struct Chord
{
    int root = 0;          // pitch class
    int iv[4] = {0, 4, 7, 11};   // root, third, fifth, seventh above the root
    int colour = 0;        // 14 = a clean ninth, 0 = none
    int quality = 0;       // 0 maj7, 1 maj9, 2 m7, 3 m9, 4 "7", 5 "9"
};
constexpr int kNumQualities = 6;

inline Chord makeChord(int key, int scale, int degree)
{
    const Scale& s = scaleDef(scale);
    auto at = [&](int d) { return s.har[d % 7] + 12 * (d / 7); };
    int d = ((degree % 7) + 7) % 7;
    if (at(d + 4) - at(d) != 7) d = (d + 5) % 7;     // a chord without a true fifth: use its brighter neighbour
    Chord c;
    c.root = (key + s.har[d]) % 12;
    for (int k = 0; k < 4; ++k) c.iv[k] = at(d + 2 * k) - at(d);
    c.colour = (at(d + 8) - at(d) == 14) ? 14 : 0;
    const bool minor = c.iv[1] == 3, maj7 = c.iv[3] == 11;
    c.quality = (minor ? 2 : (maj7 ? 0 : 4)) + (c.colour ? 1 : 0);
    return c;
}

inline int keyBase(int key) { return 55 + ((key - 7) % 12 + 12) % 12; }      // G3 .. F#4: the bottom of the screen

// Row 0 is the bottom of the screen. Three octaves over 24 rows in every scale.
inline int rowToMidi(int row, int key, int scale)
{
    const Scale& s = scaleDef(scale);
    const int deg = (std::clamp(row, 0, kH - 1) * 3 * s.len + (kH - 1) / 2) / (kH - 1);
    return keyBase(key) + 12 * (deg / s.len) + s.mel[deg % s.len];
}

// The nearest chord tone (used on strong beats, so a line always lands inside the harmony).
inline int toChord(int midi, const Chord& c)
{
    int best = midi, dist = 99;
    for (int k = 0; k < 4; ++k)
        for (int o = 0; o < 11; ++o)
        {
            const int n = c.root + c.iv[k] + 12 * o, d = std::abs(n - midi);
            if (d < dist) { dist = d; best = n; }
        }
    return best;
}

// ---- Grooves: sixteen 16ths, 0..9 = how hard --------------------------------------------------------------------------
struct Groove { const char* name; const char* thump; const char* wood; const char* tick; const char* shake; const char* snap;
                const char* bass; const char* pulse; float swing; };
constexpr int kNumGrooves = 8;
inline const Groove& grooveDef(int i)
{
    static const Groove g[kNumGrooves] = {
        //               thump               wood                tick                shake               snap                bass                pulse (held lines)
        { "Clicks",    "7000000050000000", "0000300000040030", "5030403050304035", "0000000000000000", "0000400000004000", "8000000060000040", "6000004000500000", 0.00f },
        { "Heartbeat", "7004000000000000", "0000000000300000", "0000300000003000", "2010201020102010", "0000000000000000", "8000000000500000", "5000000040000000", 0.00f },
        { "Bossa",     "6000005060000050", "5003005000500300", "0000000000000000", "4243424342434243", "0000000000000000", "7000004070000040", "5000040000500000", 0.00f },
        { "Lullaby",   "5000000000000000", "0000000400000000", "4000003000004000", "0020002000200020", "0000000000000000", "7000000000400000", "6000005000004000", 0.10f },
        { "Boom",      "8000000300700000", "0000000000000030", "4040404040404043", "0000000000000000", "0000700000007000", "8000000300600000", "5000004000400000", 0.16f },
        { "Rain",      "4000000000000000", "0000000000000000", "3333333333333333", "1111111111111111", "0000000000000000", "6000000000000000", "4000000000040000", 0.00f },
        { "Clockwork", "6000006000006000", "0040040040040040", "5050505050505050", "0000000000000000", "0000000050000000", "7000007000004000", "5005005005005000", 0.00f },
        { "Shuffle",   "7000000050000000", "0003000000030000", "5004500450045004", "0000000000000000", "0000500000005000", "8000000450000004", "5000050000050000", 0.22f },
    };
    return g[std::clamp(i, 0, kNumGrooves - 1)];
}

// ---- Lead voices: struck and bowed bodies as a few decaying sine partials ----------------------------------------------
struct Tone
{
    const char* name;
    int   n;               // partials
    float ratio[8], amp[8], t60[8];   // frequency ratio, level, seconds to die at middle C
    float attackMs, knock, level;
};
constexpr int kNumTones = 8;
inline const Tone& toneDef(int i)
{
    static const Tone t[kNumTones] = {
        { "Music Box", 5, {1, 2.002f, 4.01f, 6.27f, 10.4f}, {1, .30f, .16f, .10f, .05f}, {2.6f, 1.6f, .9f, .35f, .16f}, 1.0f, .10f, .95f },
        { "Kalimba",   4, {1, 2.0f, 5.42f, 8.9f},           {1, .16f, .15f, .06f},       {1.7f, .7f, .16f, .07f},       1.2f, .30f, 1.05f },
        { "Felt",      8, {1, 1.0016f, 2.003f, 3.008f, 4.017f, 5.03f, 6.05f, 7.07f}, {.62f, .45f, .34f, .17f, .08f, .045f, .025f, .012f},
                          {3.8f, 4.6f, 2.6f, 1.7f, 1.1f, .7f, .5f, .4f}, 5.0f, .14f, .90f },
        { "Glass",     5, {1, 1.003f, 2.32f, 4.25f, 6.63f}, {.60f, .45f, .22f, .12f, .05f}, {4.6f, 5.2f, 2.8f, 1.5f, .8f}, 14.0f, .02f, .85f },
        { "Harp",      8, {1, 2.001f, 3.003f, 4.006f, 5.01f, 6.015f, 7.02f, 8.03f}, {1, .52f, .30f, .16f, .10f, .06f, .035f, .02f},
                          {2.8f, 2.1f, 1.6f, 1.2f, .9f, .7f, .55f, .45f}, 1.5f, .08f, .75f },
        { "Vibes",     3, {1, 3.99f, 9.8f},                 {1, .20f, .05f},             {4.6f, 1.2f, .25f},            2.0f, .08f, .95f },
        { "Celesta",   5, {1, 2.0f, 3.01f, 4.0f, 7.8f},     {1, .42f, .06f, .18f, .04f}, {2.2f, 1.9f, .8f, .9f, .2f},   1.5f, .16f, .85f },
        { "Bowed",     7, {1, 1.0035f, .9968f, 2.002f, 3.0f, 4.005f, 5.0f}, {.5f, .36f, .36f, .26f, .13f, .06f, .03f},
                          {3.4f, 3.4f, 3.4f, 2.8f, 2.2f, 1.6f, 1.2f}, 210.0f, .0f, .80f },
    };
    return t[std::clamp(i, 0, kNumTones - 1)];
}

// ---- Factory sketches: one unbroken line each, as corner points -------------------------------------------------------
constexpr int kNumSketches = 28;
inline void factorySketch(int which, Cells& out)
{
    for (auto& r : out) r.fill(0);
    static const int8_t kName[] = {   // "etchez" in one line, never lifting the pen
        1,17, 5,17, 9,13, 9,9, 7,7, 4,9, 3,13, 4,17, 7,19, 11,17, 15,13, 17,8, 17,4, 17,17, 19,19, 21,17, 21,17, 17,8, 14,8, 21,8,
        // c
        28,9, 25,9, 23,12, 23,16, 25,19, 28,18, 33,12, 34,6, 34,3, 33,3, 33,19, 33,13, 36,9, 39,10, 39,17, 41,19,
        // e
        44,15, 47,13, 48,10, 46,8, 43,10, 42,14, 43,18, 46,19, 49,17,
        // z
        51,9, 58,9, 51,19, 58,19, 62,17, -1 };
    static const int8_t kHills[]  = { 0,18, 6,18, 13,11, 16,14, 24,6, 32,14, 35,11, 42,18, 47,18, 52,13, 57,18, 63,18, -1 };
    static const int8_t kCity[]   = { 0,20, 4,20, 4,12, 9,12, 9,20, 12,20, 12,7, 15,7, 15,4, 17,4, 17,7, 20,7, 20,20, 24,20, 24,14, 30,14, 30,10, 34,10,
                                      34,20, 38,20, 38,5, 43,5, 43,20, 47,20, 47,15, 53,15, 53,9, 57,9, 57,20, 63,20, -1 };
    static const int8_t kStairs[] = { 2,21, 8,21, 8,18, 14,18, 14,15, 20,15, 20,12, 26,12, 26,9, 32,9, 32,6, 38,6, 38,9, 44,9, 44,12, 50,12, 50,15, 56,15, 56,18, 62,18, -1 };
    static const int8_t kSpiral[] = { 32,12, 36,12, 36,9, 27,9, 27,15, 41,15, 41,6, 22,6, 22,18, 46,18, 46,3, 15,3, 15,21, 55,21, 55,8, -1 };
    static const int8_t kWaves[]  = { 0,12, 5,7, 9,7, 14,12, 19,17, 23,17, 28,12, 33,7, 37,7, 42,12, 47,17, 51,17, 56,12, 61,7, 63,7, -1 };
    static const int8_t kHeart[]  = { 4,16, 18,16, 32,21, 19,10, 19,6, 22,3, 27,3, 32,8, 37,3, 42,3, 45,6, 45,10, 32,21, 47,16, 60,16, -1 };
    static const int8_t kKites[]  = { 1,19, 11,9, 17,3, 23,9, 17,15, 11,9, 23,9, 33,19, 40,12, 46,6, 52,12, 46,18, 40,12, 52,12, 62,2, -1 };
    static const int8_t kLoom[]   = { 3,4, 3,19, 9,19, 9,4, 15,4, 15,19, 21,19, 21,4, 27,4, 27,19, 33,19, 33,4, 39,4, 39,19, 45,19, 45,4, 51,4, 51,19, 57,19, 57,4, 61,4, -1 };
    static const int8_t kLow[]    = { 0,20, 14,20, 14,22, 30,22, 30,20, 40,20, 44,18, 52,18, 52,21, 63,21, -1 };
    static const int8_t kWalk[]   = { 0,21, 5,17, 10,21, 15,16, 20,20, 25,15, 30,19, 36,19, 36,14, 42,18, 48,13, 54,17, 63,17, -1 };
    static const int8_t kBolt[]   = { 0,19, 7,19, 7,9, 14,9, 14,19, 21,19, 21,6, 28,6, 28,19, 35,19, 35,11, 42,11, 42,19, 49,19, 49,4, 56,4, 56,19, 63,19, -1 };
    static const int8_t kSaw[]    = { 0,18, 8,6, 8,18, 16,6, 16,18, 24,6, 24,18, 32,6, 32,18, 40,6, 40,18, 48,6, 48,18, 56,6, 56,18, 63,8, -1 };
    static const int8_t kPeak[]   = { 0,18, 12,12, 18,15, 31,2, 38,10, 44,7, 52,14, 63,3, -1 };
    static const int8_t kRibbon[] = { 0,8, 6,5, 12,5, 18,9, 24,13, 30,13, 36,9, 42,5, 48,5, 54,9, 63,13, -1 };
    static const int8_t kStill[]  = { 0,14, 63,14, 63,17, 0,17, -1 };
    static const int8_t kAurora[] = { 2,12, 2,3, 8,3, 8,9, 16,9, 16,2, 24,2, 24,11, 34,11, 34,4, 44,4, 44,10, 54,10, 54,2, 61,2, -1 };
    static const int8_t kHouse[]  = { 4,21, 4,11, 16,3, 28,11, 4,11, 28,11, 28,21, 18,21, 18,15, 13,15, 13,21, 40,21, 40,13, 52,13, 52,21, 63,21, -1 };
    static const int8_t kBoat[]   = { 0,19, 6,17, 12,19, 18,17, 22,17, 16,13, 42,13, 36,17, 22,17, 29,13, 29,2, 42,11, 29,11, 36,17, 44,19, 52,17, 58,19, 63,17, -1 };
    static const int8_t kFish[]   = { 2,8, 12,14, 24,6, 36,5, 46,9, 50,12, 46,15, 36,19, 24,18, 12,10, 2,16, 2,8, 58,8, 58,4, 61,4, 61,8, -1 };
    static const int8_t kTree[]   = { 0,21, 28,21, 30,21, 30,15, 18,15, 28,9, 22,9, 32,2, 42,9, 36,9, 46,15, 34,15, 34,21, 50,21, 56,16, 63,16, -1 };
    static const int8_t kStar[]   = { 16,21, 32,2, 48,21, 8,9, 56,9, 16,21, -1 };
    static const int8_t kRain[]   = { 0,3, 6,3, 6,8, 10,8, 10,4, 15,4, 15,13, 19,13, 19,6, 25,6, 25,17, 29,17, 29,8, 36,8, 36,15, 41,15, 41,5, 47,5, 47,18, 52,18, 52,9, 58,9, 58,20, 63,20, -1 };
    static const int8_t kGear[]   = { 0,12, 4,12, 4,8, 8,8, 8,12, 12,12, 12,16, 16,16, 16,12, 20,12, 20,8, 24,8, 24,12, 28,12, 28,16, 32,16, 32,12, 36,12, 36,8, 40,8, 40,12, 44,12, 44,16, 48,16, 48,12, 52,12, 52,8, 56,8, 56,12, 63,12, -1 };
    static const int8_t kDrum[]   = { 0,22, 63,22, 63,20, 40,20, -1 };
    static const int8_t kSnail[]  = { 40,12, 40,9, 30,9, 28,12, 28,17, 34,20, 46,20, 52,15, 52,8, 44,4, 24,4, 16,9, 16,18, 8,21, 2,21, -1 };
    static const int8_t kDesert[] = { 0,21, 10,21, 14,17, 22,17, 22,11, 18,11, 26,6, 38,6, 46,11, 42,11, 42,17, 50,17, 54,21, 63,21, -1 };
    static const int8_t* const all[kNumSketches] = { kName, nullptr, kHills, kCity, kStairs, kSpiral, kWaves, kHeart, kKites, kLoom,
        kLow, kWalk, kBolt, kSaw, kPeak, kRibbon, kStill, kAurora, kHouse, kBoat, kFish, kTree, kStar, kRain, kGear, kDrum, kSnail, kDesert };
    const int8_t* p = all[std::clamp(which, 0, kNumSketches - 1)];
    if (!p) return;
    int x = p[0], y = p[1];
    for (p += 2; p[0] >= 0; p += 2)
    {
        walk(x, y, p[0], p[1], [&](int px, int py, int dx, int dy) { addEdge(out, px, py, dx, dy); });
        x = p[0]; y = p[1];
    }
}

inline int tileValue(const Cells& c, int t)
{
    const int y = t / (kW / 2), x = (t % (kW / 2)) * 2;
    return c[(size_t)y][(size_t)x] | (c[(size_t)y][(size_t)x + 1] << 4);
}
inline void setTile(Cells& c, int t, int v)
{
    const int y = t / (kW / 2), x = (t % (kW / 2)) * 2;
    c[(size_t)y][(size_t)x] = (uint8_t)(v & 15);
    c[(size_t)y][(size_t)x + 1] = (uint8_t)((v >> 4) & 15);
}

} // namespace etchez
