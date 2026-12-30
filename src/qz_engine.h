// Quartz engine: up to 16 voices of four-operator phase modulation, two patches (A and B). No allocation, locks, files or
// logging in here. Original code (MIT), written from the published behaviour of the 1980s four-operator instruments; every
// law below is written out in docs/DESIGN.md with where it comes from.
//
// An OPERATOR is one of eight waves cut from a sine, with a level moved by its envelope. One of eight ALGORITHMS says which
// operators bend the phase of which; operator 4 can bend itself. Operators run one after the other over a tick of 32
// samples, 4 first (a modulator always has a higher number than what it bends). Envelopes, LFO and pitch move once a tick
// and each operator's level glides between two ticks.
//
// SPDX-License-Identifier: MIT, Copyright (c) 2026 GreasyCratez
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace qz {

constexpr int TICK = 32, VOICES = 16, TABLE = 4096, NECHO = 64;
constexpr float kEgHz = 18643.0f;           // the chip's envelope clock
constexpr float kModTurns = 4.0f;           // a full modulator swings the phase +-4 turns (+-8 pi)
constexpr float kVoiceGain = 0.20f;

inline float clampf(float x, float lo, float hi) { return x < hi ? (x > lo ? x : lo) : hi; }
inline int clampi(int x, int lo, int hi) { return x < lo ? lo : x > hi ? hi : x; }
inline float exp2f_(float x) {                       // 2^x, relative error under 1e-5
    x = clampf(x, -60.0f, 60.0f);
    const int i = int(x + 64.0f) - 64;
    const float r = x - float(i);
    union { int32_t i; float f; } u;
    u.i = (i + 127) << 23;
    return u.f * (1.0f + r * (0.6931530f + r * (0.2401536f + r * (0.0558340f + r * (0.0089893f + r * 0.0018775f)))));
}
inline float db2amp(float att) { return att >= 96.0f ? 0.0f : exp2f_(-att * (1.0f / 6.0206f)); }

// ---- tables ------------------------------------------------------------------------------------------------------------
struct Tables {
    float w[8][TABLE + 1];
    Tables() {
        for (int i = 0; i <= TABLE; i++) {
            const double p = double(i % TABLE) / TABLE, s = std::sin(6.283185307179586 * p), t = std::sin(12.566370614359172 * p);
            const bool first = p < 0.5;
            w[0][i] = float(s);
            w[1][i] = float(s * std::fabs(s));
            w[2][i] = float(first ? s : 0);
            w[3][i] = float(first ? s * s : 0);
            w[4][i] = float(first ? t : 0);
            w[5][i] = float(first ? t * std::fabs(t) : 0);
            w[6][i] = float(first ? std::fabs(t) : 0);
            w[7][i] = float(first ? t * t : 0);
        }
    }
};
inline const Tables& tables() { static const Tables t; return t; }

// ratio table: 64 values {0.5, 1 .. 15} x {1, 1.41, 1.57, 1.73}, in rising order
struct Ratios {
    int mul[64]; float dt2[64], val[64];
    Ratios() {
        static const float d[4] = {1.0f, 1.41f, 1.57f, 1.73f};
        int n = 0;
        for (int m = 0; m < 16; m++) for (int k = 0; k < 4; k++) { mul[n] = m; dt2[n] = d[k]; val[n] = (m ? float(m) : 0.5f) * d[k]; n++; }
        for (int i = 1; i < 64; i++)
            for (int j = i; j > 0 && val[j] < val[j - 1]; j--) { std::swap(val[j], val[j - 1]); std::swap(mul[j], mul[j - 1]); std::swap(dt2[j], dt2[j - 1]); }
    }
};
inline const Ratios& ratios() { static const Ratios r; return r; }
inline float ratioOf(int coarse, int fine) {
    const Ratios& r = ratios();
    const int c = clampi(coarse, 0, 63), f = clampi(fine, 0, 15), m = r.mul[c];
    return (m ? m + f / 16.0f : (8 + std::min(f, 7)) / 16.0f) * r.dt2[c];
}
inline float fixedHz(int coarse, int fine, int range) {
    return float(std::max(8, (clampi(coarse, 0, 63) >> 2) * 16 + clampi(fine, 0, 15)) << clampi(range, 0, 7));
}
// detune: the chip's key-code table, in steps of 55930 / 2^20 Hz
inline float detuneHz(int det, float note) {
    static const uint8_t t[3][32] = {
        {0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 8, 8},
        {1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 9, 10, 11, 12, 13, 14, 16, 16, 16, 16},
        {2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 8, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 20, 22, 22, 22, 22}};
    if (det == 0) return 0;
    const int kc = clampi(int((note - 12.0f) / 3.0f), 0, 31);
    const float v = t[clampi(std::abs(det), 1, 3) - 1][kc] * (55930.0f / 1048576.0f);
    return det < 0 ? -v : v;
}
inline float levelDb(int out) {                  // output level 0..99 to attenuation
    static const uint8_t low[20] = {127, 122, 118, 114, 110, 107, 104, 102, 100, 98, 96, 94, 92, 90, 88, 86, 85, 84, 82, 81};
    if (out <= 0) return 200.0f;
    return 0.75f * float(out >= 20 ? 99 - std::min(99, out) : low[out]);
}
inline float scalingDb(int ls, float note) {     // from C1 up; 99 is silent by G6
    const float x = clampf((note - 36.0f) / 67.0f, 0.0f, 1.0f);
    return ls <= 0 || x <= 0 ? 0.0f : ls / 99.0f * 96.0f * std::pow(x, 1.3f);
}
inline float velocityDb(int kvs, float vel) { return kvs * (48.0f / 7.0f) * std::pow(clampf(1.0f - vel, 0.0f, 1.0f), 1.2f); }
inline float pegOct(int l) {                                             // pitch envelope level, octaves; 50 = none
    static const float at[5] = {33, 35, 40, 45, 50}, oct[5] = {33, 37, 49, 76, 128};
    const float d = float(std::abs(l - 50));
    float o = d;
    for (int i = 0; i < 4; i++) if (d > at[i]) o = oct[i] + (oct[i + 1] - oct[i]) * std::min(1.0f, (d - at[i]) / (at[i + 1] - at[i]));
    return (l < 50 ? -o : o) / 32.0f;
}
inline float pegRate(int r) { return (r < 26 ? 1.0f + 0.5f * r : 15.0f * std::exp(0.0388f * (r - 26))) / 21.3f; }    // octaves a second
inline float lfoHz(int s) {                      // ends from the manual (0.007 and 50 Hz), the curve between is ours
    static const float at[7] = {1, 20, 35, 60, 80, 99, 100}, hz[7] = {0.007f, 0.8f, 4.0f, 9.0f, 20.0f, 50.0f, 50.0f};
    if (s <= 1) return 0.007f;
    for (int i = 0; i < 6; i++)
        if (s <= at[i + 1]) return hz[i] * std::pow(hz[i + 1] / hz[i], (s - at[i]) / (at[i + 1] - at[i]));
    return 50.0f;
}
inline float lfoDelaySec(int d) { return 15.0f * (d / 99.0f) * (d / 99.0f); }
inline float portaSec3Oct(int p) { const float x = p / 99.0f; return 30.0f * x * x * x; }

// ---- settings ----------------------------------------------------------------------------------------------------------
struct OpSet {
    bool on = true, fixed = false, ame = false;
    int wave = 0, range = 0, coarse = 4, fine = 0, det = 0, ar = 31, d1r = 0, d1l = 15, d2r = 0, rr = 8, shift = 0, rs = 0, ls = 0, out = 0, vel = 0, ebs = 0;
};
struct PatchSet {
    int alg = 0, fb = 0, lwave = 2, lsync = 0, pms = 3, ams = 0, trans = 0, mono = 0, pmode = 0, ptime = 0, bendr = 2, rev = 0;
    int pr[3] = {99, 99, 99}, pl[3] = {50, 50, 50};
    float lhz = 4, ldelay = 0, pmd = 0, amd = 0, mwp = 0, mwa = 0, bcp = 0, bca = 0, bcpb = 0, bceg = 0, fcv = 0, fcp = 0, fca = 0;
    OpSet op[4];
};
struct Set {
    PatchSet patch[2];
    int mode = 0, split = 60, notes = 8, compact = 0, conv = 1, efx = 0, epsel = 0, epdir = 0, ch[3] = {4, 7, 0}, epitch = 0, efb = 4;
    float detune = 0, shift = 0, balance = 0, pan[2] = {0, 0}, bright = 0, matk = 0, mdec = 0, mrel = 0, etime = 0.18f, elevel = 0.7f, eprange = 0.7f;
};
struct Hands { float wheel = 0, breath = 0, foot = 1, bend = 0; };

// which operators bend operator 1..4 (bit 0 = op 1), and which are heard
constexpr uint8_t kMods[8][4] = {{2, 4, 8, 0}, {2, 12, 0, 0}, {10, 4, 0, 0}, {6, 0, 8, 0}, {2, 0, 8, 0}, {8, 8, 8, 0}, {0, 0, 8, 0}, {0, 0, 0, 0}};
constexpr uint8_t kCarriers[8] = {1, 1, 1, 1, 5, 7, 7, 15};

// ---- a voice -----------------------------------------------------------------------------------------------------------
struct OpState { float att = 96, gain = 0, vdb = 0, ldb = 0, lvl = -1; int stage = 3; uint32_t ph = 0; };
struct Voice {
    bool active = false, gate = false, held = false, wait = false;
    int key = 0, src = 0, patch = 0, echo = 0, kill = 0, pegStage = 3;
    int nextKey = 0, nextSrc = 0, nextPatch = 0, nextEcho = 0; float nextVel = 0;        // a note waiting for a stolen voice to fade
    float vel = 0, note = 60, target = 60, glide = 0, peg = 0, age = 0, pan = 0, gl = 0, gr = 0, y1 = 0, y2 = 0, dcx = 0, dcy = 0, fade = 1;
    uint32_t serial = 0;
    OpState op[4];
};
struct Echo { bool used = false, on = false; int left = 0, key = 0, note = 0, n = 0; float vel = 0; };

class Engine {
public:
    Voice v[VOICES];
    float meter[4] = {0, 0, 0, 0};
    int meterPatch = 0;

    void start(double rate) {
        sr_ = float(rate);
        const float ticks = TICK / sr_ * kEgHz;
        for (int r = 0; r < 64; r++) {
            const int q = std::min(r, 60);
            const float u = r < 4 ? 0.0f : float(4 + (q & 3)) * float(1u << (q >> 2)) / 16384.0f;
            fall_[r] = u * (96.0f / 1023.0f) * ticks;
            const float ua = r < 4 ? 0.0f : float(4 + (r & 3)) * float(1u << (r >> 2)) / 16384.0f;
            rise_[r] = r >= 62 ? 0.0f : std::pow(std::max(0.0f, 1.0f - ua / 16.0f), ticks);
        }
        tables(); ratios();
        for (int r = 0; r < 100; r++) kPegRate[r] = pegRate(r);
        reset();
    }
    void reset() {
        for (Voice& x : v) x = Voice();
        for (Echo& e : echo_) e = Echo();
        for (int c = 0; c < 2; c++) { lfoPh_[c] = 0; lfoHold_[c] = 0; nStack_[c] = 0; last_[c] = -1; }
        serial_ = 0; rnd_ = 0x1234567u; pedal_ = false; panPh_ = 0;
        for (float& m : meter) m = 0;
    }
    Set s;
    Hands hands;

    bool any() const {
        for (const Voice& x : v) if (x.active) return true;
        for (const Echo& e : echo_) if (e.used) return true;
        return false;
    }

    // ---- keys ----------------------------------------------------------------------------------------------------------
    void noteOn(int key, float vel) {
        if (s.efx == 3) {                                    // chord: the played key and up to three more, all held by it
            play(key, key, vel, 0);
            for (int i = 0; i < 3; i++) if (s.ch[i] != 0) play(fold(key + s.ch[i]), key, vel, 0);
            return;
        }
        play(key, key, vel, 0);
        if (s.efx == 1) {
            float e = vel * s.elevel;
            const float step = (8 - s.efb) * (8.0f / 127.0f);
            const int d = std::max(TICK, int(s.etime * sr_));
            for (int n = 1; n <= 8 && e >= 18.0f / 127.0f; n++, e -= std::max(step, 1.0f / 127.0f))
                post(true, d * n, key, fold(key + s.epitch * n), e, n);
        }
    }
    void noteOff(int key) {
        if (s.efx == 1) {
            const int d = std::max(TICK, int(s.etime * sr_));
            for (Echo& e : echo_) if (e.used && e.on && e.key == key) {           // every echo still coming gets its own release
                bool have = false;
                for (Echo& f : echo_) if (f.used && !f.on && f.key == key && f.n == e.n) have = true;
                if (!have) post(false, d * e.n, key, e.note, 0, e.n);
            }
            for (Voice& x : v) if (x.active && x.echo > 0 && x.src == key && x.gate) {
                bool have = false;
                for (Echo& f : echo_) if (f.used && !f.on && f.key == key && f.n == x.echo) have = true;
                if (!have) post(false, d * x.echo, key, x.key, 0, x.echo);
            }
        }
        release(key, 0);
    }
    void pedal(bool down) {
        pedal_ = down;
        if (!down) for (Voice& x : v) if (x.held) { x.held = false; letGo(x); }
    }
    void allOff() {
        pedal_ = false;
        for (Echo& e : echo_) e = Echo();
        for (Voice& x : v) if (x.active) { x.held = false; x.wait = false; letGo(x); }
        nStack_[0] = nStack_[1] = 0;
    }

    // ---- sound ---------------------------------------------------------------------------------------------------------
    void render(float* L, float* R) {
        for (int i = 0; i < TICK; i++) L[i] = R[i] = 0;
        echoes();
        const float dt = TICK / sr_;
        for (int c = 0; c < 2; c++) {                        // one LFO a patch
            const PatchSet& p = s.patch[c];
            const float was = lfoPh_[c];
            lfoPh_[c] += p.lhz * dt;
            lfoPh_[c] -= std::floor(lfoPh_[c]);
            if (lfoPh_[c] < was) lfoHold_[c] = noise();
        }
        panPh_ += s.patch[0].lhz * dt; panPh_ -= std::floor(panPh_);
        float top[4] = {0, 0, 0, 0};
        for (Voice& x : v) if (x.active) voice(x, L, R, dt, top);
        for (int o = 0; o < 4; o++) meter[o] = top[o] <= 1e-4f ? 0.0f : clampf(1.0f + 20.0f * std::log10(top[o]) / 48.0f, 0.0f, 1.0f);
    }

private:
    float kPegRate[100] = {0}, sr_ = 44100, fall_[64] = {0}, rise_[64] = {0}, lfoPh_[2] = {0, 0}, lfoHold_[2] = {0, 0}, panPh_ = 0;
    int stack_[2][8] = {{0}}, nStack_[2] = {0, 0}, last_[2] = {-1, -1};
    bool pedal_ = false;
    uint32_t serial_ = 0, rnd_ = 1;
    Echo echo_[NECHO];

    float noise() { rnd_ ^= rnd_ << 13; rnd_ ^= rnd_ >> 17; rnd_ ^= rnd_ << 5; return float(rnd_ >> 8) / 8388608.0f - 1.0f; }
    static int fold(int k) { while (k > 127) k -= 12; while (k < 0) k += 12; return k; }
    void post(bool on, int left, int key, int note, float vel, int n) {
        for (Echo& e : echo_) if (!e.used) { e = Echo{true, on, left, key, note, n, vel}; return; }
    }
    void echoes() {
        for (Echo& e : echo_) {
            if (!e.used) continue;
            e.left -= TICK;
            if (e.left > 0) continue;
            e.used = false;
            if (s.efx != 1) continue;
            if (e.on) play(e.note, e.key, e.vel, e.n);
            else release(e.key, e.n);
        }
    }
    int patches(int key, int* out) const {
        if (s.mode == 0) { out[0] = 0; return 1; }
        if (s.mode == 1) { out[0] = 1; return 1; }
        if (s.mode == 3) { out[0] = key < s.split ? 0 : 1; return 1; }
        out[0] = 0; out[1] = 1; return 2;
    }
    void play(int key, int src, float vel, int echo) {
        int which[2];
        const int n = patches(src, which);
        for (int i = 0; i < n; i++) {
            const int c = which[i];
            if (s.patch[c].mono && echo == 0) monoOn(c, key, src, vel);
            else start(c, key, src, vel, echo);
        }
    }
    void monoOn(int c, int key, int src, float vel) {
        int* st = stack_[c];
        int& n = nStack_[c];
        dropStack(c, key);
        if (n == 8) { std::memmove(st, st + 1, 7 * sizeof(int)); n = 7; }
        const bool legato = n > 0;
        st[n++] = key;
        Voice* x = nullptr;
        for (Voice& q : v) if (q.active && q.patch == c && q.echo == 0 && (q.gate || q.held)) { x = &q; break; }
        if (x && legato) {                                   // the envelopes go on; only the pitch moves
            x->key = key; x->src = src; x->held = false; x->gate = true; x->serial = ++serial_;
            glideTo(*x, c, float(key), true);
            last_[c] = key;
            return;
        }
        for (Voice& q : v) if (q.active && q.patch == c && q.echo == 0) { x = &q; break; }
        if (x) { begin(*x, c, key, src, vel, 0, false); return; }
        start(c, key, src, vel, 0);
    }
    void dropStack(int c, int key) {
        int k = 0;
        for (int i = 0; i < nStack_[c]; i++) if (stack_[c][i] != key) stack_[c][k++] = stack_[c][i];
        nStack_[c] = k;
    }
    void start(int c, int key, int src, float vel, int echo) {
        Voice* x = nullptr;
        for (Voice& q : v) if (q.active && !q.wait && q.patch == c && q.key == key && q.echo == echo && q.src == src) { x = &q; break; }
        if (x) { begin(*x, c, key, src, vel, echo, false); return; }              // the same key again: its own voice
        int used = 0;
        for (const Voice& q : v) if (q.active && (q.kill == 0 || q.wait)) used++;
        const int most = clampi(s.mode == 2 ? s.notes * 2 : s.notes, 1, VOICES);
        if (used < most) for (Voice& q : v) if (!q.active) { x = &q; break; }
        if (x) { begin(*x, c, key, src, vel, echo, true); return; }
        // steal: a released voice first, the quietest; else the oldest
        float best = 1e30f;
        for (Voice& q : v) {
            if (!q.active) continue;
            float score = float(q.serial);
            if (q.gate || q.held) score += 1e9f;
            if (q.kill > 0 && !q.wait) score -= 2e9f;                             // already fading: take it over
            if (q.wait) score += 2e9f;
            if (score < best) { best = score; x = &q; }
        }
        if (!x) return;
        x->wait = true; x->nextKey = key; x->nextSrc = src; x->nextPatch = c; x->nextEcho = echo; x->nextVel = vel; x->serial = ++serial_;
        if (x->kill == 0) x->kill = 3;
    }
    void begin(Voice& x, int c, int key, int src, float vel, int echo, bool fresh) {
        const PatchSet& p = s.patch[c];
        const bool was = x.active;
        if (fresh || !was) {
            x = Voice();
            x.note = x.target = float(key);
        }
        x.active = true; x.gate = true; x.held = false; x.wait = false; x.kill = 0; x.fade = 1;
        x.patch = c; x.key = key; x.src = src; x.echo = echo; x.vel = vel; x.serial = ++serial_; x.age = 0;
        x.pegStage = 0; x.peg = pegOct(p.pl[2]);
        glideTo(x, c, float(key), p.mono ? (p.pmode == 0 && last_[c] >= 0) : last_[c] >= 0);
        if (echo == 0) last_[c] = key;
        const float vdb = velocityDb(1, vel), ldb = scalingDb(1, float(key + p.trans));
        for (int o = 0; o < 4; o++) { x.op[o].stage = 0; x.op[o].vdb = vdb; x.op[o].ldb = ldb; x.op[o].lvl = -1; }
        if (p.lsync) lfoPh_[c] = 0;
        float pan = s.mode >= 2 ? s.pan[c] : 0.0f;
        if (s.efx == 2 && s.epsel == 1) pan += s.eprange * (vel * 2 - 1) * (s.epdir ? -1.0f : 1.0f);
        if (s.efx == 2 && s.epsel == 2) pan += s.eprange * clampf((key - 60) / 30.0f, -1.0f, 1.0f) * (s.epdir ? -1.0f : 1.0f);
        x.pan = clampf(pan, -1.0f, 1.0f);
    }
    void glideTo(Voice& x, int c, float to, bool slide) {
        const PatchSet& p = s.patch[c];
        x.target = to;
        if (p.ptime > 0 && slide) {
            x.note = x.gate && x.age > 0 ? x.note : float(last_[c]);
            x.glide = 36.0f / std::max(0.001f, portaSec3Oct(p.ptime)) * (TICK / sr_);
        } else { x.note = to; x.glide = 0; }
    }
    void release(int src, int echo) {
        if (echo == 0) for (int c = 0; c < 2; c++) {
            const bool had = nStack_[c] > 0;
            const bool top = had && stack_[c][nStack_[c] - 1] == src;
            dropStack(c, src);
            if (had && top && nStack_[c] > 0 && s.patch[c].mono) {                // back to the note still held
                for (Voice& x : v) if (x.active && x.patch == c && x.echo == 0 && x.src == src && x.gate) {
                    const int back = stack_[c][nStack_[c] - 1];
                    x.key = back; x.src = back; x.serial = ++serial_;
                    glideTo(x, c, float(back), true);
                    last_[c] = back;
                }
            }
        }
        for (Voice& x : v) {
            if (!x.active) continue;
            if (x.wait && x.nextSrc == src && x.nextEcho == echo) { x.wait = false; continue; }     // released before it began
            if (x.echo != echo) continue;
            if (x.src != src || !x.gate) continue;
            if (pedal_) { x.gate = false; x.held = true; }
            else letGo(x);
        }
    }
    void letGo(Voice& x) {
        x.gate = false; x.held = false;
        for (int o = 0; o < 4; o++) x.op[o].stage = 3;
        x.pegStage = 3;
    }

    // one operator over one tick: phase + modulation (in turns), level gliding from g by dg
    static void run(const float* tab, float* out, const float* mod, uint32_t& ph, uint32_t inc, float g, float dg) {
        const uint32_t p = ph;
        for (int i = 0; i < TICK; i++) {
            const uint32_t q = p + uint32_t(i) * inc + (uint32_t(int32_t(mod[i] * 16777216.0f)) << 8);      // wraps as a phase does
            const int k = int(q >> 20);
            const float f = float(int(q & 0xFFFFFu)) * (1.0f / 1048576.0f);
            out[i] = (tab[k] + f * (tab[k + 1] - tab[k])) * (g + dg * float(i));
        }
        ph = p + inc * uint32_t(TICK);
    }

    void voice(Voice& x, float* L, float* R, float dt, float* top) {
        const PatchSet& p = s.patch[x.patch];
        const Tables& t = tables();
        x.age += dt;
        // ---- the LFO this voice hears
        float raw = 0, uni = 0;
        {
            const float ph = lfoPh_[x.patch];
            switch (p.lwave) {
                case 0: uni = ph; break;
                case 1: uni = ph < 0.5f ? 1.0f : 0.0f; break;
                case 2: uni = ph < 0.5f ? 2 * ph : 2 - 2 * ph; break;
                default: uni = 0.5f + 0.5f * lfoHold_[x.patch]; break;
            }
            raw = 2 * uni - 1;
        }
        const float fadeIn = p.ldelay <= 0 ? 1.0f : clampf((x.age - p.ldelay) / (0.25f * p.ldelay + 0.02f), 0.0f, 1.0f);
        const float pdepth = clampf(p.pmd + hands.wheel * p.mwp + hands.breath * p.bcp + p.fcp * (1 - hands.foot), 0.0f, 1.0f);
        const float adepth = clampf(p.amd + hands.wheel * p.mwa + hands.breath * p.bca + p.fca * (1 - hands.foot), 0.0f, 1.0f);
        static const float kPms[8] = {0, 0.05f, 0.10f, 0.20f, 0.50f, 1.0f, 4.0f, 7.0f}, kAms[4] = {0, 23.9f, 47.8f, 95.6f};
        const float vib = raw * pdepth * kPms[clampi(p.pms, 0, 7)] * fadeIn;
        const float trem = uni * adepth * kAms[clampi(p.ams, 0, 3)] * fadeIn;
        // ---- pitch: glide, pitch envelope, bend
        if (x.glide > 0) {
            if (x.note < x.target) x.note = std::min(x.target, x.note + x.glide);
            else x.note = std::max(x.target, x.note - x.glide);
        }
        if (x.pegStage != 2) {
            const int k = x.pegStage == 3 ? 2 : x.pegStage;
            const float to = pegOct(p.pl[k]), step = kPegRate[clampi(p.pr[k], 0, 99)] * dt;
            if (x.peg < to) x.peg = std::min(to, x.peg + step); else x.peg = std::max(to, x.peg - step);
            if (x.peg == to && x.pegStage < 2) x.pegStage++;
        }
        const float base = x.note + p.trans + (x.patch == 1 ? s.shift + (s.mode == 2 ? s.detune : 0.0f) : 0.0f);
        const float note = base + 12.0f * x.peg + vib + hands.bend * p.bendr + p.bcpb * 4.0f * hands.breath;
        const float hz = 440.0f * exp2f_((clampf(note, -24.0f, 150.0f) - 69.0f) * (1.0f / 12.0f));
        const int kc = clampi(int((base - 12.0f) / 3.0f), 0, 31);
        // ---- envelopes and levels
        const uint8_t carriers = kCarriers[clampi(p.alg, 0, 7)];
        const float env1 = x.op[0].att;
        float g0[4], g1[4];
        uint32_t inc[4];
        bool sounding = false;
        for (int o = 0; o < 4; o++) {
            const OpSet& q = p.op[o];
            OpState& e = x.op[o];
            const bool carrier = carriers >> o & 1;
            const int ks = kc >> (3 - clampi(q.rs, 0, 3));
            auto rate = [&](int r) { return r <= 0 ? 0 : std::min(63, 2 * r + ks); };
            auto shifted = [](int r, float m) { return r <= 0 ? 0 : clampi(r - int(std::lround(m)), 1, 31); };
            const float sustain = q.d1l <= 0 ? 96.0f : (15 - std::min(15, q.d1l)) * 3.0f;
            switch (e.stage) {
                case 0: {
                    const int r = rate(shifted(q.ar, s.matk * 0.25f));
                    if (r >= 62) e.att = 0; else if (r >= 4) e.att = e.att * rise_[r] - 0.02f;
                    if (e.att <= 0.05f) { e.att = 0; e.stage = 1; }
                    break;
                }
                case 1:
                    e.att += fall_[rate(shifted(q.d1r, s.mdec * 0.25f))];
                    if (e.att >= sustain) { e.att = std::max(sustain, std::min(e.att, sustain)); e.stage = 2; }
                    break;
                case 2: e.att += fall_[rate(shifted(q.d2r, s.mdec * 0.25f))]; break;
                default: {
                    int r = std::min(63, 4 * clampi(q.rr - int(std::lround(s.mrel * 0.14f)), 1, 15) + 2 + ks);
                    if (p.rev > 0 && env1 >= 18.0f) r = std::min(r, std::min(63, 4 * p.rev + 2 + ks));
                    e.att += fall_[r];
                    break;
                }
            }
            if (e.att > 96.0f) e.att = 96.0f;
            const bool compact = s.compact != 0;
            const float range = o == 0 || compact ? 96.0f : q.shift == 1 ? 48.0f : q.shift == 2 ? 24.0f : q.shift == 3 ? 12.0f : 96.0f;
            const float want = std::min(120.0f, levelDb(q.on ? q.out : 0));            // a turned level glides
            e.lvl = e.lvl < 0 ? want : e.lvl + (want - e.lvl) * 0.12f;
            float att = e.att * (range / 96.0f) + e.lvl;
            if (att < 180.0f) {
                if (!carrier) att -= s.bright * 0.48f;
                att = std::max(0.0f, att) + (q.ls > 0 ? q.ls * e.ldb : 0.0f) + e.vdb * q.vel + p.bceg * (q.ebs / 7.0f) * (1 - hands.breath) * 48.0f;
                if (q.ame) att += trem;
                if (carrier) att += p.fcv * (1 - hands.foot) * 60.0f;
            }
            float gain = db2amp(att);
            if (range < 96.0f && e.att >= 96.0f && e.stage == 3) gain *= x.fade;          // a shifted envelope never reaches silence
            g0[o] = e.gain;
            g1[o] = gain;
            e.gain = gain;
            if (carrier && q.on && q.out > 0 && !(e.att >= 96.0f && e.stage >= 1) && !(e.stage >= 1 && sustain >= 96.0f && e.att >= 95.0f)) sounding = true;
            // frequency
            float f;
            if (q.fixed && !compact) f = fixedHz(q.coarse, q.fine, q.range);
            else f = (hz + detuneHz(q.det, base)) * ratioOf(q.coarse, compact ? 0 : q.fine);
            f = clampf(f, 0.0f, 0.49f * sr_);
            inc[o] = uint32_t(f / sr_ * 4294967040.0f);
            if (x.patch == meterPatch && x.kill == 0) top[o] = std::max(top[o], gain);
        }
        // ---- the operators, 4 first
        float buf[4][TICK];
        const int alg = clampi(p.alg, 0, 7);
        for (int o = 3; o >= 0; o--) {
            const float* tab = t.w[s.compact ? 0 : clampi(p.op[o].wave, 0, 7)];
            float mod[TICK];
            const uint8_t m = kMods[alg][o];
            for (int i = 0; i < TICK; i++) mod[i] = 0;
            for (int k = o + 1; k < 4; k++) if (m >> k & 1) for (int i = 0; i < TICK; i++) mod[i] += buf[k][i] * kModTurns;
            const float dg = (g1[o] - g0[o]) / TICK;
            if (o == 3 && p.fb > 0) {
                const float beta = float(1 << (clampi(p.fb, 1, 7) - 1)) / 32.0f * 0.5f;
                float g = g0[o], y1 = x.y1, y2 = x.y2;
                uint32_t ph = x.op[o].ph;
                for (int i = 0; i < TICK; i++) {
                    const uint32_t q = ph + (uint32_t(int32_t((y1 + y2) * beta * 16777216.0f)) << 8);
                    const int k = int(q >> 20);
                    const float f = float(int(q & 0xFFFFFu)) * (1.0f / 1048576.0f);
                    y2 = y1;
                    y1 = (tab[k] + f * (tab[k + 1] - tab[k])) * g;
                    buf[o][i] = y1;
                    g += dg; ph += inc[o];
                }
                x.op[o].ph = ph; x.y1 = y1; x.y2 = y2;
            } else if (g0[o] == 0.0f && g1[o] == 0.0f) {                     // a silent operator only turns
                for (int i = 0; i < TICK; i++) buf[o][i] = 0;
                x.op[o].ph += inc[o] * uint32_t(TICK);
            } else run(tab, buf[o], mod, x.op[o].ph, inc[o], g0[o], dg);
        }
        // ---- carriers, DC block (never the modulators), place
        float mix[TICK];
        for (int i = 0; i < TICK; i++) mix[i] = 0;
        for (int o = 0; o < 4; o++) if (carriers >> o & 1) for (int i = 0; i < TICK; i++) mix[i] += buf[o][i];
        const float dcr = 1.0f - 6.2832f * 8.0f / sr_;
        float dcx = x.dcx, dcy = x.dcy;
        for (int i = 0; i < TICK; i++) { const float in = mix[i]; dcy = in - dcx + dcr * dcy + 1e-18f; dcx = in; mix[i] = dcy; }
        x.dcx = dcx; x.dcy = dcy;
        float pan = x.pan;
        if (s.efx == 2 && s.epsel == 0) pan = clampf(pan + s.eprange * (panPh_ < 0.5f ? 4 * panPh_ - 1 : 3 - 4 * panPh_) * (s.epdir ? -1.0f : 1.0f), -1.0f, 1.0f);
        const float bal = s.mode >= 2 ? (x.patch ? std::min(1.0f, 1 + s.balance) : std::min(1.0f, 1 - s.balance)) : 1.0f;
        float tg = kVoiceGain * bal;
        if (x.kill > 0) tg *= float(x.kill - 1) / 3.0f;
        if (!sounding && x.op[0].stage >= 1) x.fade = std::max(0.0f, x.fade - dt / 0.05f);
        const float tl = tg * std::min(1.0f, 1.0f - pan), tr = tg * std::min(1.0f, 1.0f + pan);
        const bool first = x.age <= dt * 1.5f && x.gl == 0 && x.gr == 0;
        float gl = first ? tl : x.gl, gr = first ? tr : x.gr;
        const float dl = (tl - gl) / TICK, dr = (tr - gr) / TICK;
        for (int i = 0; i < TICK; i++) { gl += dl; gr += dr; L[i] += mix[i] * gl; R[i] += mix[i] * gr; }
        x.gl = tl; x.gr = tr;
        // ---- the end of a voice
        if (x.kill > 0 && --x.kill == 0) {
            if (x.wait) { const Voice q = x; x.active = false; begin(x, q.nextPatch, q.nextKey, q.nextSrc, q.nextVel, q.nextEcho, true); }
            else x.active = false;
            return;
        }
        if (!sounding && x.kill == 0) {
            float left = 0;
            for (int o = 0; o < 4; o++) if (carriers >> o & 1) left = std::max(left, x.op[o].gain);
            bool attack = false;
            for (int o = 0; o < 4; o++) attack = attack || x.op[o].stage == 0;
            if (!attack && (left < 2e-5f || (!x.gate && !x.held && x.fade <= 0))) {
                if (!x.gate && !x.held) x.kill = 2;                                  // let the DC blocker settle
                else if (left < 2e-5f && x.age > 0.05f) x.kill = 2;
            }
        }
    }
};

} // namespace qz
