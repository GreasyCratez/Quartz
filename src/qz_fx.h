// qz_fx.h - the block after the voices: converter colour, our low-pass filter, then chorus, tempo delay and reverb (the
// family's shared block, as in Operatorz). No allocation, locks or I/O after the constructor.
// SPDX-License-Identifier: MIT, Copyright (c) 2026 GreasyCratez
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace qz {
constexpr float kPi = 3.14159265358979f, kTwoPi = 6.28318530717959f;

inline float fsat(float x, float lo, float hi) { return x < hi ? (x > lo ? x : lo) : hi; }
inline float softClip(float x) {
    x = fsat(x, -1.5f, 1.5f);
    return x - (4.0f / 27.0f) * x * x * x; // reaches 1.0 at 1.5, slope 1 at 0
}
inline float ceiling(float x) {              // straight up to 0.8, then bends; never past 1
    const float a = std::fabs(x);
    if (a <= 0.8f) return x;
    const float y = 0.8f + 0.2f * (a - 0.8f) / (a - 0.6f);
    return x < 0 ? -y : y;
}
inline float fastSin(float phase01) { // sin(2 pi phase), parabolic, within about 0.1 %
    float x = phase01 - std::floor(phase01);
    x = 2.0f * x - 1.0f;
    float y = 4.0f * x * (1.0f - std::fabs(x));
    return -(0.225f * (y * std::fabs(y) - y) + y);
}

// The converter: the original's 16-bit sum reaches a floating-point converter (a short mantissa and a range that follows
// the level), then a gentle low-pass. Clean bypasses; Late keeps 10 bits and 14 kHz; Early 9 bits and 10 kHz.
struct Converter {
    float lp[2] = {0, 0};
    static float step(float x, float scale) {
        union { float f; uint32_t u; } k;
        k.f = fsat(std::fabs(x), 1.0f / 128.0f, 2.0f);
        const int e = int(k.u >> 23) - 127;                  // -7 .. 1
        k.u = uint32_t(e + 127) << 23;                       // 2^e
        const float q = k.f / scale;
        const float n = x / q;
        return float(int(n + (n < 0 ? -0.5f : 0.5f))) * q;
    }
    int cur = -1;            // the setting in the path now
    float mix = 0;           // how much of it: a change of setting fades out and in
    void clear() { lp[0] = lp[1] = 0; cur = -1; mix = 0; }
    void process(float* L, float* R, int n, int mode, float sr) {
        if (cur < 0) { cur = mode; mix = mode > 0 ? 1.0f : 0.0f; }
        if (cur != mode && mix <= 0) cur = mode;
        if (cur <= 0) { lp[0] = L[n - 1]; lp[1] = R[n - 1]; return; }     // stay in step, so switching it in does not tick
        const float scale = cur == 1 ? 512.0f : 256.0f, cut = cur == 1 ? 14000.0f : 10000.0f;
        const float a = 1.0f - std::exp(-kTwoPi * std::min(cut, 0.45f * sr) / sr);
        const float to = cur == mode ? 1.0f : 0.0f, dm = 1.0f / 1024.0f;
        float* ch[2] = {L, R};
        float m = mix;
        for (int c = 0; c < 2; c++) {
            float s = lp[c];
            m = mix;
            for (int i = 0; i < n; i++) {
                s += a * (step(ch[c][i], scale) - s) + 1e-20f;
                m = fsat(to, m - dm, m + dm);
                ch[c][i] += m * (s - ch[c][i]);
            }
            lp[c] = s;
        }
        mix = m;
    }
};

// Our 12 dB low-pass (state variable, trapezoidal). At the top of its range with no resonance it is not in the path.
// A turned knob glides (a few milliseconds), and coming into or leaving the path is a short crossfade, so nothing steps.
struct Lowpass {
    float ic1[2] = {0, 0}, ic2[2] = {0, 0}, g = -1, k = 2, mix = 0;
    bool fresh = true;                              // just cleared: the first setting is taken at once
    void clear() { ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0; g = -1; mix = 0; fresh = true; }
    void process(float* L, float* R, int n, float cut, float res, float sr) {
        const bool off = cut >= 17990.0f && res <= 0.0f;
        const float open = std::tan(kPi * std::min(17990.0f, 0.45f * sr) / sr);
        const float tg = off ? open : std::tan(kPi * std::min(cut, 0.45f * sr) / sr), tk = 2.0f - 1.9f * res;
        const bool first = fresh;
        fresh = false;
        if (off && g < 0) return;
        if (g < 0) {
            g = first ? tg : open; k = first ? tk : 2.0f; mix = first ? 1.0f : 0.0f;
            ic1[0] = ic1[1] = 0; ic2[0] = L[0]; ic2[1] = R[0];
        }
        const float ng = g * std::pow(tg / g, 0.12f), nk = k + (tk - k) * 0.12f;
        float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        g = ng; k = nk;
        const float b1 = 1.0f / (1.0f + g * (g + k)), b2 = g * b1, b3 = g * b2;
        const float d1 = (b1 - a1) / n, d2 = (b2 - a2) / n, d3 = (b3 - a3) / n;
        const bool leaving = off && g > 0.9f * open;
        const float to = leaving ? 0.0f : 1.0f, dm = 1.0f / 512.0f;
        for (int i = 0; i < n; i++) {
            a1 += d1; a2 += d2; a3 += d3;
            mix = fsat(to, mix - dm, mix + dm);
            float* ch[2] = {L, R};
            for (int c = 0; c < 2; c++) {
                const float v0 = ch[c][i], v3 = v0 - ic2[c], v1 = a1 * ic1[c] + a2 * v3, v2 = ic2[c] + a2 * ic1[c] + a3 * v3;
                ic1[c] = 2 * v1 - ic1[c] + 1e-20f; ic2[c] = 2 * v2 - ic2[c] + 1e-20f;
                ch[c][i] = v0 + mix * (v2 - v0);
            }
        }
        if (leaving && mix <= 0) g = -1;
    }
};

// Chorus, tempo delay and reverb on the sum of the voices.
struct Fx {
    static constexpr int kCh = 8192, kDl = 1 << 18, kRv = 16384;
    std::vector<float> ch[2], dl[2], rv[8], ap[4];
    int chW = 0, dlW = 0, rvW = 0, apW = 0;
    float chPh = 0, dlLp[2] = {0, 0}, rvLp[8] = {0}, rvPh = 0, lowS[2] = {0, 0}, highS[2] = {0, 0}, dlTime = 0, dc[2] = {0, 0};
    float sr = 44100, volNow = -1, chNow = 0, wdNow = 1, dNow = 0, rNow = 0;       // levels glide to where the knobs are
    Fx() {
        for (auto& b : ch) b.assign(kCh, 0.0f);
        for (auto& b : dl) b.assign(kDl, 0.0f);
        for (auto& b : rv) b.assign(kRv, 0.0f);
        for (auto& b : ap) b.assign(2048, 0.0f);
    }
    void clear() {
        for (auto& b : ch) std::fill(b.begin(), b.end(), 0.0f);
        for (auto& b : dl) std::fill(b.begin(), b.end(), 0.0f);
        for (auto& b : rv) std::fill(b.begin(), b.end(), 0.0f);
        for (auto& b : ap) std::fill(b.begin(), b.end(), 0.0f);
        dlLp[0] = dlLp[1] = lowS[0] = lowS[1] = highS[0] = highS[1] = dc[0] = dc[1] = 0;
        for (float& v : rvLp) v = 0;
        dlTime = 0;
        volNow = -1;
    }
    static float tap(const std::vector<float>& b, int w, float d, int mask) {
        int i = int(d);
        float f = d - i;
        float a = b[(w - i) & mask], c = b[(w - i - 1) & mask];
        return a + f * (c - a);
    }
    struct Set {
        float drive, chorus, chRate, chDepth, width, dMix, dSamples, dFb, dTone, rMix, rSize, rDamp, rMod, low, high, volume;
    };
    void process(float* L, float* R, int n, const Set& s) {
        const float k = sr / 44100.0f;
        static const float len[8] = {1423, 1637, 1877, 2141, 2399, 2687, 2957, 3251};
        static const float apLen[4] = {347, 113, 397, 131};
        float scale = (0.45f + 0.75f * s.rSize) * k;
        float t60 = 0.5f * std::pow(24.0f, s.rSize);
        float fb[8];
        for (int i = 0; i < 8; i++) fb[i] = std::pow(10.0f, -3.0f * len[i] * scale / (sr * t60));
        float damp = 0.08f + 0.8f * (1 - s.rDamp) * (1 - s.rDamp);
        damp = 1.0f - std::exp(-damp * 3.0f * 44100.0f / sr);
        float dCoef = 1.0f - std::exp(-kTwoPi * (300.0f * std::pow(40.0f, s.dTone)) / sr);
        float lowC = 1.0f - std::exp(-kTwoPi * 180.0f / sr), highC = 1.0f - std::exp(-kTwoPi * 4200.0f / sr);
        float dcC = 1.0f - std::exp(-kTwoPi * 12.0f / sr);
        float drv = 1.0f + 5.0f * s.drive * s.drive, comp = 1.0f / (1.0f + 1.6f * s.drive * s.drive);
        if (dlTime <= 0) dlTime = s.dSamples;
        if (volNow < 0) { volNow = s.volume; chNow = s.chorus; wdNow = s.width; dNow = s.dMix; rNow = s.rMix; }
        const float glide = 1.0f - std::exp(-1.0f / (0.008f * sr));
        for (int i = 0; i < n; i++) {
            float l = L[i], r = R[i];
            volNow += glide * (s.volume - volNow); chNow += glide * (s.chorus - chNow); wdNow += glide * (s.width - wdNow);
            dNow += glide * (s.dMix - dNow); rNow += glide * (s.rMix - rNow);
            dc[0] += dcC * (l - dc[0]); dc[1] += dcC * (r - dc[1]);       // the drive can leave a little DC: block it
            l -= dc[0]; r -= dc[1];
            float mid = 0.5f * (l + r), side = 0.5f * (l - r) * wdNow;
            l = mid + side; r = mid - side;
            if (s.drive > 0) { l = softClip(l * drv) * comp; r = softClip(r * drv) * comp; }
            lowS[0] += lowC * (l - lowS[0]); lowS[1] += lowC * (r - lowS[1]);
            highS[0] += highC * (l - highS[0]); highS[1] += highC * (r - highS[1]);
            l += s.low * lowS[0] + s.high * (l - highS[0]);
            r += s.low * lowS[1] + s.high * (r - highS[1]);
            ch[0][chW] = l; ch[1][chW] = r;
            if (chNow > 1e-5f) {
                chPh += s.chRate / sr;
                if (chPh > 1) chPh -= 1;
                float base = 0.012f * sr, dep = 0.0045f * sr * s.chDepth;
                float a = tap(ch[0], chW, base + dep * fastSin(chPh), kCh - 1);
                float b = tap(ch[1], chW, base + dep * fastSin(chPh + 0.333f), kCh - 1);
                float c = tap(ch[0], chW, 1.6f * base + dep * fastSin(chPh + 0.666f), kCh - 1);
                float d = tap(ch[1], chW, 1.6f * base + dep * fastSin(chPh + 0.5f), kCh - 1);
                l = l * (1 - 0.3f * chNow) + chNow * 0.55f * (a + 0.6f * d);
                r = r * (1 - 0.3f * chNow) + chNow * 0.55f * (b + 0.6f * c);
            }
            chW = (chW + 1) & (kCh - 1);
            dlTime += (s.dSamples - dlTime) * 0.0005f;
            float dL = tap(dl[0], dlW, dlTime, kDl - 1), dR = tap(dl[1], dlW, dlTime, kDl - 1);
            dlLp[0] += dCoef * (dL - dlLp[0]); dlLp[1] += dCoef * (dR - dlLp[1]);
            dl[0][dlW] = (l + r) * 0.5f * (s.dMix > 0 ? 1.0f : 0.0f) + s.dFb * dlLp[1] + 1e-20f;
            dl[1][dlW] = s.dFb * dlLp[0] + 1e-20f;
            dlW = (dlW + 1) & (kDl - 1);
            l += dNow * dlLp[0]; r += dNow * dlLp[1];
            {
                float in[2] = {l, r};
                for (int q = 0; q < 4; q++) {
                    float d = apLen[q] * k;
                    float o = tap(ap[q], apW, d, 2047);
                    float v = in[q & 1] - 0.6f * o;
                    ap[q][apW] = v + 1e-20f;
                    in[q & 1] = o + 0.6f * v;
                }
                rvPh += 0.31f / sr;
                if (rvPh > 1) rvPh -= 1;
                float o[8];
                for (int q = 0; q < 8; q++) {
                    float d = len[q] * scale + s.rMod * 9.0f * k * (1.0f + fastSin(rvPh + q * 0.125f));
                    float v = tap(rv[q], rvW, d, kRv - 1);
                    rvLp[q] += damp * (v - rvLp[q]);
                    o[q] = rvLp[q];
                }
                float wl = 0.5f * (o[0] - o[2] + o[4] - o[6]), wr = 0.5f * (o[1] - o[3] + o[5] - o[7]);
                for (int step = 1; step < 8; step <<= 1)
                    for (int a = 0; a < 8; a += step << 1)
                        for (int b = a; b < a + step; b++) {
                            float u = o[b], v = o[b + step];
                            o[b] = u + v; o[b + step] = u - v;
                        }
                for (int q = 0; q < 8; q++) rv[q][rvW] = in[q & 1] * 0.5f + o[q] * 0.35355339f * fb[q] + 1e-20f;
                l += rNow * wl; r += rNow * wr;
            }
            apW = (apW + 1) & 2047;
            rvW = (rvW + 1) & (kRv - 1);
            L[i] = ceiling(l * volNow);
            R[i] = ceiling(r * volNow);
        }
    }
};
} // namespace qz
