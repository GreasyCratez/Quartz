// Sound and behaviour checks for GreasyCratez Quartz. It runs the real plugin class, not a copy of its loop.
//
//   probe                 all checks (PASS / FAIL lines, exit code = failures);  --part N = only that part;  --parts = how many
//   probe --level I N     loudness of every Nth program from I (tools/level.py turns that into volumes)
//   probe --wav DIR       renders five demo phrases
#define QUARTZ_PROBE
#include "mpc_plugin.h"
#include "../src/Quartz.cpp"

#include <filesystem>
#include <chrono>
#include <complex>
#include <cstdio>
#include <functional>

using mpc::MidiEvent;
typedef std::vector<float> Buf;
static int fails = 0;
static void check(bool ok, const char* f, double a = 0, double b = 0, double c = 0)
{ std::printf("%s  ", ok ? "PASS" : "FAIL"); std::printf(f, a, b, c); std::printf("\n"); if (!ok) ++fails; }

static int A(int c) { return kPatch + c; }                                   // patch A common
static int O(int o, int f) { return kPatch + kCommon + (o - 1) * kOpN + f; }  // patch A operator 1..4
static int B(int c) { return kPatch + kPerPatch + c; }

struct Rig
{
    std::unique_ptr<Quartz> p{new Quartz()};
    int block = 128; double sr = 44100, bpm = 120;
    std::vector<MidiEvent> q; Buf L, R;
    Rig(double rate = 44100) : sr(rate) { p->prepare(sr, 512); }
    void pick(int i) { p->beforeLoad(); p->setProgram(i); p->afterLoad(i); p->reset(); run(0.01); p->testAwake(); clear(); }
    void blank()                                      // the plain starting voice, nothing after the voices, clean converter
    {
        for (int j = 0; j < kSound; ++j) p->set(j, p->param(j).def);
        put(kconv, 0); put(kvolume, 0);
        p->afterLoad(-1);
        p->reset(); run(0.01); p->testAwake(); clear();
    }
    void put(int i, float v) { p->set(i, v); }
    float get(int i) const { return p->get(i); }
    void send(MidiEvent e) { e.sampleOffset = 0; q.push_back(e); }
    void on(int n, int v = 127) { send(MidiEvent::noteOn(0, n, v)); }
    void off(int n) { send(MidiEvent::noteOff(0, n)); }
    void raw(int s, int a, int b) { MidiEvent e; e.size = 3; e.data[0] = (uint8_t)s; e.data[1] = (uint8_t)a; e.data[2] = (uint8_t)b; send(e); }
    void run(double sec) { runN((long)(sec * sr)); }
    void runN(long n)
    {
        while (n > 0)
        {
            const int k = (int)std::min<long>(n, block);
            const size_t at = L.size(); L.resize(at + k); R.resize(at + k);
            float* o[2] = {&L[at], &R[at]};
            mpc::ProcessContext c; c.outputs = o; c.numOutputs = 2; c.numFrames = k; c.sampleRate = sr;
            c.midi = q.data(); c.numMidiEvents = (int)q.size();
            c.transport.bpm = bpm; c.transport.tempoValid = true;
            p->process(c);
            q.clear(); n -= k;
        }
    }
    void clear() { L.clear(); R.clear(); }
    int sounding() { int n = 0; for (const Voice& v : p->testEngine().v) n += v.active; return n; }
    int held() { int n = 0; for (const Voice& v : p->testEngine().v) n += v.active && (v.gate || v.held); return n; }
};

static double rms(const Buf& b, size_t a = 0, size_t e = (size_t)-1)
{ e = std::min(e, b.size()); double s = 0; for (size_t i = a; i < e; ++i) s += (double)b[i] * b[i]; return std::sqrt(s / std::max<size_t>(1, e - a)); }
static double peak(const Buf& b, size_t a = 0) { double m = 0; for (size_t i = a; i < b.size(); ++i) m = std::max(m, (double)std::fabs(b[i])); return m; }
static double db(double x) { return 20 * std::log10(std::max(1e-9, x)); }
static bool finite(const Buf& b) { for (float x : b) if (!std::isfinite(x)) return false; return true; }
static double tone(const Buf& b, size_t at, size_t n, double hz, double sr = 44100)       // amplitude of one frequency, Hann
{
    std::complex<double> s = 0;
    for (size_t i = 0; i < n; ++i) s += (double)b[at + i] * (1 - std::cos(2 * M_PI * i / n)) * std::polar(1.0, -2 * M_PI * hz * (double)i / sr);
    return 2 * std::abs(s) / (double)n;
}
static double pitchOf(const Buf& b, size_t at, size_t n, double near_, double sr = 44100)     // strongest frequency within a semitone
{
    double f = near_;
    for (double step = near_ * 0.004, lo = near_ / 1.06, hi = near_ * 1.06; step > 0.0002; step /= 8)
    {
        double best = 0, g = f;
        for (double q = lo; q <= hi; q += step) { const double a = tone(b, at, n, q, sr); if (a > best) { best = a; g = q; } }
        f = g; lo = f - 2 * step; hi = f + 2 * step;
    }
    return f;
}
static double cents(double a, double b) { return 1200 * std::log2(a / b); }
static double hzOf(int note) { return 440.0 * std::pow(2.0, (note - 69) / 12.0); }
static double diffDb(const Buf& a, const Buf& b, size_t from = 4410)       // smallest difference over small time shifts
{
    double best = 1e9;
    for (int lag = -40; lag <= 40; ++lag)
    {
        double d = 0, s = 0;
        for (size_t i = from; i + 60 < std::min(a.size(), b.size()); ++i) { d += std::pow((double)a[i] - b[i + lag], 2); s += std::pow((double)a[i], 2); }
        best = std::min(best, 10 * std::log10(d / s + 1e-12));
    }
    return best;
}
static std::vector<double> envDb(const Buf& b, int win)          // peak level in windows, dB
{
    std::vector<double> e;
    for (size_t i = 0; i + win <= b.size(); i += win) { double m = 0; for (int k = 0; k < win; ++k) m = std::max(m, (double)std::fabs(b[i + k])); e.push_back(db(m)); }
    return e;
}
static double firstBelow(const Buf& b, double level, int win = 441, size_t from = 0)      // seconds from `from`
{
    const auto e = envDb(Buf(b.begin() + from, b.end()), win);
    for (size_t i = 0; i < e.size(); ++i) if (e[i] < level) return i * win / 44100.0;
    return 1e9;
}

// ---- 1: the eight waves ----------------------------------------------------------------------------------------------------
static void waves()
{
    static const char* const want[8] = {"1000000000", "1010101010", "1101010101", "1110101010", "1110101010", "?????", "?????", "?????"};
    Rig r; r.blank();
    for (int w = 0; w < 8; ++w)
    {
        r.put(O(1, p_wave), (float)w); r.run(0.3); r.on(57); r.run(1.0);
        double h[11]; double top = 0;
        for (int k = 1; k <= 10; ++k) { h[k] = tone(r.L, 8820, 32768, 220.0 * k); top = std::max(top, h[k]); }
        std::string pres;
        for (int k = 1; k <= 10; ++k) pres += h[k] > top * 0.003 ? '1' : '0';          // -50 dB
        std::printf("      W%d harmonics 1..10 present: %s   levels dB:", w + 1, pres.c_str());
        for (int k = 1; k <= 10; ++k) std::printf(" %.0f", db(h[k] / top));
        std::printf("\n");
        auto absent = [&](std::initializer_list<int> l) { for (int k : l) if (pres[k - 1] != '0') return false; return true; };
        auto present = [&](std::initializer_list<int> l) { for (int k : l) if (pres[k - 1] != '1') return false; return true; };
        bool ok = false;
        switch (w)
        {
            case 0: ok = present({1}) && absent({2, 3, 4, 5, 6, 7, 8, 9, 10}); break;
            case 1: ok = present({1, 3, 5, 7}) && absent({2, 4, 6, 8, 10}); break;
            case 2: ok = present({1, 2, 4, 6}) && absent({3, 5, 7, 9}); break;
            case 3: ok = present({2, 3, 5, 7}) && absent({4, 6, 8}); break;
            case 4: ok = present({2, 3, 5, 7, 9}) && absent({4, 6, 8}); break;
            case 5: ok = absent({4, 8}) && present({2, 3, 5}); break;
            case 6: ok = absent({2, 6, 10}) && present({1, 3, 4}); break;
            default: ok = absent({2, 6, 10}) && present({1, 3, 4}); break;
        }
        (void)want;
        check(ok && finite(r.L), "W%.0f harmonic pattern", w + 1);
        double dc = 0; for (size_t i = 22050; i < r.L.size(); ++i) dc += r.L[i]; dc /= (r.L.size() - 22050);
        check(std::fabs(dc) < 0.002, "W%.0f carrier DC %.5f", w + 1, dc);
        r.off(57); r.run(1.5); r.clear();
    }
}

// ---- 2: all eight routings and the feedback steps against a separate calculation in double precision -------------------------
static Buf reference(int alg, int fb, const double* ratio, const int* out, double note, int n)
{
    static const int mods[8][4] = {{2, 4, 8, 0}, {2, 12, 0, 0}, {10, 4, 0, 0}, {6, 0, 8, 0}, {2, 0, 8, 0}, {8, 8, 8, 0}, {0, 0, 8, 0}, {0, 0, 0, 0}};
    static const int car[8] = {1, 1, 1, 1, 5, 7, 7, 15};
    Buf y(n); double ph[4] = {0, 0, 0, 0}, y1 = 0, y2 = 0, dcx = 0, dcy = 0, fxdc = 0;
    double amp[4]; for (int o = 0; o < 4; ++o) amp[o] = out[o] > 0 ? std::pow(10.0, -0.75 * (99 - out[o]) / 20.0) : 0.0;
    const double R = 1 - 6.283185307 * 8 / 44100;
    for (int i = 0; i < n; ++i)
    {
        double v[4];
        for (int o = 3; o >= 0; --o)
        {
            double m = 0;
            for (int k = o + 1; k < 4; ++k) if (mods[alg][o] >> k & 1) m += v[k] * 4.0;
            if (o == 3 && fb > 0) m = (y1 + y2) * 0.5 * std::pow(2.0, fb - 1) / 32.0;
            v[o] = std::sin(6.283185307179586 * (ph[o] + m)) * amp[o];
            if (o == 3) { y2 = y1; y1 = v[o]; }
            ph[o] += hzOf((int)note) * ratio[o] / 44100.0; ph[o] -= std::floor(ph[o]);
        }
        double s = 0; for (int o = 0; o < 4; ++o) if (car[alg] >> o & 1) s += v[o];
        dcy = s - dcx + R * dcy; dcx = s;
        double l = dcy * 0.2;
        fxdc += (1 - std::exp(-6.283185307 * 12 / 44100)) * (l - fxdc); l -= fxdc;
        y[i] = ceiling((float)l);
    }
    return y;
}
static void algorithms()
{
    static const double ratio[4] = {1, 2, 3, 1}; static const int coarse[4] = {4, 8, 10, 4}; const int out[4] = {90, 74, 70, 72};
    Rig r; r.blank();
    auto one = [&](int alg, int fb, double limit, const char* label) {
        r.blank(); r.put(A(c_alg), (float)(alg + 1)); r.put(A(c_fb), (float)fb);
        for (int o = 0; o < 4; ++o) { r.put(O(o + 1, p_out), (float)out[o]); r.put(O(o + 1, p_coarse), (float)coarse[o]); r.put(O(o + 1, p_d1l), 15); }
        r.run(0.05); r.clear(); r.on(57); r.run(0.4);
        const Buf ref = reference(alg, fb, ratio, out, 57, (int)r.L.size());
        const double err = diffDb(ref, r.L);
        std::printf("%s  %s %d (feedback %d): difference from the calculation %.1f dB, level %.1f dBFS\n", err < limit ? "PASS" : "FAIL", label, alg + 1, fb, err, db(rms(r.L, 4410)));
        if (err >= limit) ++fails;
    };
    for (int a = 0; a < 8; ++a) one(a, 0, -35, "algorithm");
    for (int f = 1; f <= 7; ++f) one(0, f, f >= 6 ? -15 : -30, "feedback");
}

// ---- 3: sidebands against Bessel functions --------------------------------------------------------------------------------
static double bessel(int n, double x) { double s = 0; const int M = 4000; for (int i = 0; i < M; ++i) { const double t = M_PI * (i + 0.5) / M; s += std::cos(n * t - x * std::sin(t)); } return s / M; }
static void sidebands()
{
    for (int level : {67, 75, 83})
    {
        Rig r; r.blank();
        r.put(O(2, p_out), (float)level); r.put(O(2, p_coarse), 4); r.put(O(1, p_coarse), 26);           // carrier 7 x, modulator 1 x
        r.run(0.05); r.clear(); r.on(57); r.run(1.0);
        const double beta = 8 * M_PI * std::pow(10.0, -0.75 * (99 - level) / 20.0), fc = 220.0 * ratios().val[26], fm = 220.0;
        double worst = 0;
        for (int n = 0; n <= 4; ++n)
        {
            const double f = fc + n * fm, got = tone(r.L, 8820, 32768, f) / 0.2, want = std::fabs(bessel(n, beta));
            if (want > 0.05) worst = std::max(worst, std::fabs(db(got) - db(want)));
        }
        check(worst < 0.6, "modulator level %.0f (index %.2f rad): sidebands within %.2f dB of Bessel", level, beta, worst);
    }
}

// ---- 4: ratios, fixed frequencies, detune, transpose -----------------------------------------------------------------------
static void tuning()
{
    check(std::fabs(ratios().val[0] - 0.5) < 1e-6 && std::fabs(ratioOf(63, 15) - 27.57) < 0.01, "64 ratios from %.2f to %.2f", ratios().val[0], ratioOf(63, 15));
    check(std::fabs(ratioOf(0, 15) - 0.9375) < 1e-6, "below ratio 1 the fine range is short: 0.50 + 7/16 = %.4f", ratioOf(0, 15));
    static const int cs[6] = {0, 1, 4, 8, 26, 40}; static const int fs[6] = {3, 0, 0, 7, 1, 2};
    double worst = 0;
    for (int i = 0; i < 6; ++i)
    {
        Rig r; r.blank(); r.put(O(1, p_coarse), (float)cs[i]); r.put(O(1, p_fine), (float)fs[i]);
        r.run(0.05); r.clear(); r.on(57); r.run(1.0);
        const double want = 220.0 * ratioOf(cs[i], fs[i]);
        worst = std::max(worst, std::fabs(cents(pitchOf(r.L, 8820, 32768, want), want)));
    }
    check(worst < 0.5, "ratios in cents: worst error %.3f", worst);
    for (int range = 0; range < 8; ++range)
        for (int which = 0; which < 2; ++which)
        {
            const int c = which ? 63 : 0, f = which ? 15 : 0;
            const double want = which ? (255 << range) : (8 << range);
            if (want > 20000) { std::printf("      fixed range %d top %.0f Hz is above hearing (held at half the sample rate)\n", range, want); continue; }
            Rig r; r.blank(); r.put(O(1, p_fixed), 1); r.put(O(1, p_range), (float)range); r.put(O(1, p_coarse), (float)c); r.put(O(1, p_fine), (float)f);
            r.run(0.05); r.clear(); r.on(72); r.run(2.0);
            const double got = pitchOf(r.L, 8820, 65536, want);
            if (std::fabs(cents(got, want)) > (want < 40 ? 6 : 1)) check(false, "fixed range %.0f: %.2f Hz, wanted %.0f", range, got, want);
        }
    check(true, "fixed frequency ranges 8 Hz to 16320 Hz measured");
    double at[7];
    for (int d = -3; d <= 3; ++d)
    {
        Rig r; r.blank(); r.put(O(1, p_det), (float)d); r.run(0.05); r.clear(); r.on(60); r.run(3.0);
        at[d + 3] = cents(pitchOf(r.L, 4410, 65536 * 2, hzOf(60)), hzOf(60));
    }
    std::printf("      detune -3..3 at MIDI 60, cents: %.2f %.2f %.2f %.2f %.2f %.2f %.2f\n", at[0], at[1], at[2], at[3], at[4], at[5], at[6]);
    check(at[6] > 2.0 && at[6] < 3.2 && at[0] < -2.0 && at[0] > -3.2 && std::fabs(at[3]) < 0.2, "detune +-3 is about +-2.6 cents");
    {
        Rig r; r.blank(); r.put(A(c_trans), 12); r.run(0.05); r.clear(); r.on(57); r.run(1.0);
        check(std::fabs(cents(pitchOf(r.L, 8820, 32768, 440), 440)) < 0.5, "transpose +12");
        Rig s(96000); s.blank(); s.run(0.05); s.clear(); s.on(69); s.run(1.0);
        check(std::fabs(cents(pitchOf(s.L, 19200, 65536, 440, 96000), 440)) < 0.5, "pitch at 96 kHz");
        Rig t(48000); t.blank(); t.run(0.05); t.clear(); t.on(69); t.run(1.0);
        check(std::fabs(cents(pitchOf(t.L, 9600, 32768, 440, 48000), 440)) < 0.5, "pitch at 48 kHz");
    }
}

// ---- 5: levels -------------------------------------------------------------------------------------------------------------
static double carrierDb(Rig& r, int note = 57, int vel = 127)
{
    r.run(0.05); r.clear(); r.on(note, vel); r.run(0.4); const double v = db(rms(r.L, 8820)); r.off(note); r.run(1.5); r.clear(); return v;
}
static void levels()
{
    Rig r; r.blank();
    const double top = carrierDb(r);
    static const int lv[6] = {89, 79, 59, 20, 10, 1};
    static const double want[6] = {-7.5, -15, -30, -59.25, -73.5, -88.5};
    for (int i = 0; i < 4; ++i)
    {
        r.put(O(1, p_out), (float)lv[i]);
        const double d = carrierDb(r) - top;
        check(std::fabs(d - want[i]) < 0.8, "output level %.0f: %.2f dB (law %.2f)", lv[i], d, want[i]);
    }
    r.put(O(1, p_out), 99);
    r.put(O(1, p_vel), 7);
    const double soft = carrierDb(r, 57, 40) - top, mid = carrierDb(r, 57, 90) - top, hard = carrierDb(r, 57, 127) - top;
    check(std::fabs(hard) < 0.2 && mid < -5 && soft < mid - 8, "velocity 7: %.1f / %.1f / %.1f dB at 40 / 90 / 127", soft, mid, hard);
    r.put(O(1, p_vel), 0);
    check(std::fabs(carrierDb(r, 57, 30) - top) < 0.2, "velocity 0: soft and hard are the same");
    r.put(O(1, p_ls), 99);
    const double low = carrierDb(r, 36) - top, c4 = carrierDb(r, 72) - top, g6 = carrierDb(r, 103) - top;
    check(std::fabs(low) < 0.5 && c4 < -8 && g6 < -80, "level scaling 99: %.1f dB at C1, %.1f at C4, %.1f at G6", low, c4, g6);
    r.put(O(1, p_ls), 0);
    r.put(O(1, p_ebs), 7); r.put(A(c_bceg), 99);
    const double closed = carrierDb(r) - top;
    r.raw(0xB0, 2, 127); const double open_ = carrierDb(r) - top;
    check(closed < -40 && std::fabs(open_) < 0.5, "EG bias: %.1f dB without breath, %.1f with", closed, open_);
    r.put(O(1, p_ebs), 0); r.put(A(c_bceg), 0); r.raw(0xB0, 2, 0);
    r.put(O(1, p_on), 0);
    check(carrierDb(r) < -100, "operator off is silent");
}

// ---- 6: envelopes -----------------------------------------------------------------------------------------------------------
static double releaseTime(int rr, int rs = 0, int note = 57, int rev = 0)          // seconds to fall 48 dB
{
    Rig r; r.blank(); r.put(O(1, p_rr), (float)rr); r.put(O(1, p_rs), (float)rs); r.put(A(c_rev), (float)rev);
    r.run(0.05); r.on(note); r.run(0.3); const double full = db(peak(r.L, r.L.size() - 4410)); r.clear(); r.off(note); r.run(rr < 4 ? 20.0 : 6.0);
    return firstBelow(r.L, full - 48);
}
static double attackTime(int ar)
{
    Rig r; r.blank(); r.put(O(1, p_ar), (float)ar); r.run(0.05); r.clear(); r.on(81); r.run(ar < 10 ? 8.0 : 2.0);
    const auto e = envDb(r.L, 110); double top = -200; for (double v : e) top = std::max(top, v);
    for (size_t i = 0; i < e.size(); ++i) if (e[i] > top - 3) return i * 110 / 44100.0;
    return 1e9;
}
static void envelopes()
{
    std::printf("      attack to -3 dB: AR 31 %.4f, 25 %.4f, 20 %.3f, 15 %.3f, 10 %.3f s\n", attackTime(31), attackTime(25), attackTime(20), attackTime(15), attackTime(10));
    const double a15 = attackTime(15), a13 = attackTime(13);
    check(attackTime(31) < 0.004 && a13 / a15 > 1.7 && a13 / a15 < 2.3, "attack time doubles for 2 steps of AR (ratio %.2f)", a13 / a15);
    const double t10 = releaseTime(10), t9 = releaseTime(9), t8 = releaseTime(8);
    check(t9 / t10 > 1.8 && t9 / t10 < 2.2 && t8 / t9 > 1.8 && t8 / t9 < 2.2, "release time doubles each step of RR (%.3f %.3f %.3f s for 48 dB)", t10, t9, t8);
    std::printf("      release 48 dB: RR 15 %.4f, RR 8 %.3f, RR 4 %.2f s\n", releaseTime(15), t8, releaseTime(4));
    {
        Rig r; r.blank(); r.put(O(1, p_rr), 6); r.run(0.05); r.on(57); r.run(0.3); r.clear(); r.off(57); r.run(3.0);
        const auto e = envDb(r.L, 4410);
        const double s1 = e[2] - e[4], s2 = e[6] - e[8];
        check(std::fabs(s1 - s2) < 1.0, "release is straight in dB (%.1f dB and %.1f dB over equal times)", s1, s2);
    }
    {
        Rig r; r.blank(); r.put(O(1, p_d1r), 14); r.put(O(1, p_d1l), 9); r.run(0.05); r.clear(); r.on(57); r.run(4.0);
        const auto e = envDb(r.L, 4410);
        check(std::fabs((e[0] - e[38]) - 18) < 1.5 && std::fabs(e[30] - e[38]) < 0.3, "decay 1 stops at D1L 9 = -18 dB (%.1f dB), D2R 0 holds", e[0] - e[38]);
        r.blank(); r.put(O(1, p_d1r), 18); r.put(O(1, p_d1l), 11); r.put(O(1, p_d2r), 12); r.run(0.05); r.clear(); r.on(57); r.run(4.0);
        const auto f = envDb(r.L, 4410);
        check(f[10] - f[30] > 6, "decay 2 keeps falling after D1L (%.1f dB in 2 s)", f[10] - f[30]);
        r.blank(); r.put(O(1, p_d1r), 20); r.put(O(1, p_d1l), 0); r.run(0.05); r.clear(); r.on(57); r.run(5.0);
        check(rms(r.L, r.L.size() - 4410) < 1e-5 && r.sounding() == 0, "D1L 0 decays to silence and frees the voice");
    }
    {
        static const int sh[4] = {0, 1, 2, 3}; double v[4];
        for (int i = 0; i < 4; ++i)
        {
            Rig r; r.blank(); r.put(A(c_alg), 8); r.put(O(1, p_out), 0); r.put(O(2, p_out), 99); r.put(O(2, p_d1r), 31); r.put(O(2, p_d1l), 7);
            r.put(O(2, p_shift), (float)sh[i]); r.run(0.05); r.clear(); r.on(57); r.run(1.0); v[i] = db(rms(r.L, 22050));
        }
        check(std::fabs((v[1] - v[0]) - 12) < 0.6 && std::fabs((v[2] - v[0]) - 18) < 0.6 && std::fabs((v[3] - v[0]) - 21) < 0.6,
              "EG shift squeezes the range: D1L at -24 dB becomes -12 / -6 / -3 (%.1f %.1f %.1f dB up)", v[1] - v[0], v[2] - v[0], v[3] - v[0]);
    }
    const double n0 = releaseTime(8, 0, 96), n3 = releaseTime(8, 3, 96);
    check(n0 / n3 > 3, "rate scaling 3 at C6: %.3f s against %.3f s", n3, n0);
    const double r0 = releaseTime(10, 0, 57, 0), r1 = releaseTime(10, 0, 57, 1), r7 = releaseTime(10, 0, 57, 7);
    check(r1 > r0 * 8 && r7 > r0 && r7 < r1, "reverb rate: 48 dB takes %.3f s off, %.2f s at 1 (99 = longer than the 6 s run), %.3f s at 7", r0, std::min(r1, 99.0), r7);
}

// ---- 7: LFO, pitch envelope, portamento, mono, bend ------------------------------------------------------------------------
static double pitchAt(const Buf& b, double sec, int len = 1024, double sr = 44100)     // by zero crossings
{
    const size_t a = (size_t)(sec * sr);
    double first = -1, last = 0; int n = 0;
    for (size_t i = a + 1; i < a + len && i < b.size(); ++i)
        if (b[i - 1] <= 0 && b[i] > 0) { const double t = i - 1 + (-b[i - 1]) / (b[i] - b[i - 1]); if (first < 0) first = t; else ++n; last = t; }
    return n ? n * sr / (last - first) : 0;
}
static void motion()
{
    {
        Rig r; r.blank(); r.put(A(c_pmd), 99); r.put(A(c_pms), 7); r.put(A(c_lspeed), 10); r.put(A(c_lwave), 1); r.run(0.05); r.clear(); r.on(69); r.run(8.0);
        double lo = 1e9, hi = 0; for (double t = 0.1; t < 7.9; t += 0.05) { const double f = pitchAt(r.L, t, 1024); if (f) { lo = std::min(lo, f); hi = std::max(hi, f); } }
        check(std::fabs(cents(hi, 440) - 700) < 30 && std::fabs(cents(lo, 440) + 700) < 30, "pitch depth 99, sens 7: %.0f and %.0f cents", cents(hi, 440), cents(lo, 440));
    }
    {
        Rig r; r.blank(); r.put(A(c_amd), 99); r.put(A(c_ams), 1); r.put(O(1, p_ame), 1); r.put(A(c_lspeed), 35); r.put(A(c_lwave), 1);
        r.run(0.05); r.clear(); r.on(69); r.run(2.0);
        const auto e = envDb(r.L, 441); double lo = 1e9, hi = -1e9; for (size_t i = 20; i < e.size(); ++i) { lo = std::min(lo, e[i]); hi = std::max(hi, e[i]); }
        check(std::fabs((hi - lo) - 23.9) < 2, "amp depth 99, sens 1: %.1f dB", hi - lo);
    }
    check(std::fabs(lfoHz(1) - 0.007) < 1e-4 && std::fabs(lfoHz(99) - 50) < 0.1, "LFO from %.3f to %.1f Hz", lfoHz(1), lfoHz(99));
    {
        Rig r; r.blank(); r.put(A(c_pr1), 99); r.put(A(c_pr2), 99); r.put(A(c_pr3), 30); r.put(A(c_pl1), 82); r.put(A(c_pl2), 50); r.put(A(c_pl3), 50);
        r.run(0.05); r.clear(); r.on(57); r.run(0.6);
        check(std::fabs(cents(pitchAt(r.L, 0.45, 4096), 220)) < 5, "pitch envelope ends at level 2 (%.1f Hz)", pitchAt(r.L, 0.45, 4096));
    }
    {
        Rig r; r.blank(); r.put(A(c_ptime), 70); r.run(0.05); r.on(45); r.run(0.2); r.off(45); r.run(0.3); r.clear(); r.on(81); r.run(12.0);
        const double whole_ = portaSec3Oct(70), half = pitchAt(r.L, whole_ / 2, 2048);
        check(std::fabs(cents(half, hzOf(63))) < 40 && std::fabs(cents(pitchAt(r.L, whole_ + 0.3, 2048), 880)) < 5,
              "portamento 70: three octaves in %.1f s, half way %.0f Hz", whole_, half);
        check(std::fabs(portaSec3Oct(99) - 30) < 0.01, "portamento 99 = %.0f s for three octaves", portaSec3Oct(99));
    }
    {
        Rig r; r.blank(); r.put(A(c_mono), 1); r.put(A(c_pmode), 1); r.put(A(c_ptime), 60); r.run(0.05); r.on(45); r.run(0.2); r.off(45); r.run(0.2); r.clear();
        r.on(57); r.run(0.3);
        check(std::fabs(cents(pitchAt(r.L, 0.02, 2048), 220)) < 10, "mono fingered: no glide between separate notes");
        r.clear(); r.on(69); r.run(0.3);
        check(pitchAt(r.L, 0.02, 2048) < 300 && r.held() == 1, "mono fingered: overlapped notes glide, one voice");
        r.run(4.0); r.off(69); r.run(4.0); r.clear(); r.run(0.3);
        check(std::fabs(cents(pitchAt(r.L, 0.0, 4096), 220)) < 10, "mono: letting go returns to the held note (%.1f Hz)", pitchAt(r.L, 0.0, 4096));
        r.off(57); r.run(2.0);
        check(r.sounding() == 0, "mono: all released");
    }
    {
        Rig r; r.blank(); r.put(A(c_bendr), 12); r.run(0.05); r.on(57); r.raw(0xE0, 127, 127); r.run(0.6);
        check(std::fabs(cents(pitchAt(r.L, 0.4, 4096), 440)) < 5, "bend 12 reaches an octave");
    }
    {
        Rig r; r.blank(); r.run(0.05); r.on(57); r.run(0.2); r.raw(0xB0, 64, 127); r.off(57); r.run(1.0);
        const int during = r.held(); r.raw(0xB0, 64, 0); r.run(2.0);
        check(during == 1 && r.sounding() == 0, "sustain pedal holds and lets go");
    }
}

// ---- 8: two voices and the note effects ------------------------------------------------------------------------------------
static void performance()
{
    Rig r; r.blank(); r.put(kmode, 2); r.put(kdetune, 0); r.put(kshift, 7); r.put(kpana, -50); r.put(kpanb, 50); r.run(0.05); r.clear(); r.on(57); r.run(1.0);
    check(tone(r.L, 8820, 32768, 220) > 0.1 && tone(r.R, 8820, 32768, hzOf(64)) > 0.1 && tone(r.L, 8820, 32768, hzOf(64)) < 0.002, "layer: A left, B right and up a fifth");
    r.blank(); r.put(kmode, 3); r.put(ksplit, 60); r.put(B(c_trans), 12); r.run(0.05); r.clear(); r.on(48); r.run(0.5);
    const double below = pitchOf(r.L, 4410, 16384, hzOf(48)); r.off(48); r.run(1.5); r.clear(); r.on(72); r.run(0.5);
    const double above = pitchOf(r.L, 4410, 16384, hzOf(84));
    check(std::fabs(cents(below, hzOf(48))) < 2 && std::fabs(cents(above, hzOf(84))) < 2, "split at C3: A below, B (transposed) above");
    r.blank(); r.put(kmode, 2); r.run(0.05); for (int i = 0; i < 12; ++i) r.on(40 + i); r.run(0.3);
    check(r.sounding() == 16, "layer: 16 voices for 8 keys (%.0f sounding)", r.sounding());
    r.blank(); r.run(0.05); for (int i = 0; i < 12; ++i) r.on(40 + i); r.run(0.3);
    check(r.sounding() == 8, "max notes 8 (%.0f sounding)", r.sounding());
    r.blank(); r.put(kefx, 3); r.put(kch1, 4); r.put(kch2, 7); r.run(0.05); r.clear(); r.on(57); r.run(0.5);
    check(r.sounding() == 3, "chord: three notes from one key");
    r.off(57); r.run(2.0); check(r.sounding() == 0, "chord: one release ends them");
    r.blank(); r.put(kefx, 1); r.put(ketime, 300); r.put(kelevel, 80); r.put(kefb, 6); r.put(kepitch, 12); r.put(O(1, p_rr), 15); r.run(0.05); r.clear();
    r.on(57); r.run(0.1); r.off(57); r.run(4.0);
    int echoes = 0; { const auto e = envDb(r.L, 4410); for (size_t i = 1; i < e.size(); ++i) echoes += e[i] > -30 && e[i - 1] < -30; }
    check(echoes >= 3 && tone(r.L, 13230 + 441, 2048, 440) > 0.05, "echo: %.0f repeats 300 ms apart, an octave up", echoes);
    check(r.sounding() == 0 && !r.p->testEngine().any(), "echo: nothing left hanging");
    r.blank(); r.put(kefx, 2); r.put(kepsel, 2); r.put(keprange, 99); r.run(0.05); r.clear(); r.on(30); r.run(0.3);
    const double lr = rms(r.L, 4410) / std::max(1e-9, rms(r.R, 4410));
    check(lr > 10, "pan by note: a low key goes left");
}

// ---- 9: the compact model ---------------------------------------------------------------------------------------------------
static void compact()
{
    Rig r; r.blank(); r.put(O(1, p_wave), 6); r.put(O(1, p_fine), 9); r.put(O(2, p_out), 70); r.put(O(2, p_fixed), 1); r.put(O(2, p_coarse), 20); r.put(O(2, p_shift), 2);
    auto take = [&] { r.run(0.05); r.clear(); r.on(57); r.run(0.5); Buf b = r.L; r.off(57); r.run(2.0); r.clear(); return b; };
    const Buf rack = take();
    r.put(kmodel, 1); const Buf small = take();
    check(std::fabs(cents(pitchOf(small, 4410, 16384, 220), 220)) < 1, "compact: fine is ignored");
    r.put(kmodel, 0); const Buf back = take();
    check(diffDb(rack, back) < -40, "back to rack: the same sound, nothing was lost (%.0f dB)", diffDb(rack, back));
    check(r.get(O(1, p_wave)) == 6 && r.get(O(1, p_fine)) == 9 && r.get(O(2, p_fixed)) == 1 && r.get(O(2, p_shift)) == 2, "stored values are kept");
    Rig t; t.blank(); t.put(kmodel, 1); t.put(O(2, p_out), 70); t.put(O(2, p_coarse), 20); t.run(0.05); t.clear(); t.on(57); t.run(0.5);
    check(diffDb(small, t.L) < -40, "compact = sine, ratio, no shift, no fine (%.0f dB)", diffDb(small, t.L));
}

// ---- 10: converter, aliasing ------------------------------------------------------------------------------------------------
static double strayDb(const Buf& b, double f0)      // energy away from the harmonics of f0, relative to all
{
    const size_t at = 8820, n = 16384;
    double all = 0, on_ = 0;
    for (size_t i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / n), x = b[at + i] * w; all += x * x; }
    for (int k = 1; k * f0 < 22050; ++k) { const double a = tone(b, at, n, k * f0); on_ += a * a / 2 * 0.375 * n; }
    return 10 * std::log10(std::max(1e-9, all - on_) / all + 1e-12);
}
static void colour()
{
    double st[3], n[3];
    for (int m = 0; m < 3; ++m)
    {
        Rig r; r.blank(); r.put(kconv, (float)m); r.run(0.05); r.clear(); r.on(69); r.run(1.0);
        double h = 0; for (int k = 2; k < 20; ++k) h += std::pow(tone(r.L, 8820, 32768, 440.0 * k), 2);
        st[m] = 10 * std::log10(h / std::pow(tone(r.L, 8820, 32768, 440), 2) + 1e-15);
        n[m] = db(tone(r.L, 8820, 32768, 440));
    }
    std::printf("      converter distortion on a sine: clean %.0f dB, late %.0f dB, early %.0f dB\n", st[0], st[1], st[2]);
    check(st[0] < -70 && st[1] > st[0] + 6 && st[2] > st[1] + 3 && std::fabs(n[1] - n[0]) < 1, "converter: clean, late, early (subtle, level kept)");
    static const char* const label[3] = {"sine pair", "bright pair with feedback", "wave W5"};
    for (int i = 0; i < 3; ++i)
    {
        Rig r; r.blank();
        if (i == 0) r.put(O(2, p_out), 70);
        if (i == 1) { r.put(O(2, p_out), 82); r.put(A(c_fb), 6); r.put(O(4, p_out), 0); r.put(O(2, p_coarse), 8); }
        if (i == 2) r.put(O(1, p_wave), 4);
        r.run(0.05); r.clear(); r.on(96); r.run(0.8);
        std::printf("      at MIDI 96 (%.0f Hz) %s: energy off the harmonics %.0f dB (folded, as the chip also does at its own rate)\n", hzOf(96), label[i], strayDb(r.L, hzOf(96)));
        if (i == 0) check(strayDb(r.L, hzOf(96)) < -20, "a moderate pair stays clean at MIDI 96");
        r.off(96); r.run(1.0); r.clear(); r.on(108); r.run(0.8);
        std::printf("      at MIDI 108 (%.0f Hz, C7 as the MPC names it) %s: energy off the harmonics %.0f dB\n", hzOf(108), label[i], strayDb(r.L, hzOf(108)));
    }
}

// ---- 11: state, programs, editing -------------------------------------------------------------------------------------------
static void state()
{
    Rig r; r.pick(20);
    r.put(O(3, p_out), 33); r.put(kmode, 2); r.run(0.05);
    std::vector<uint8_t> extra; r.p->saveExtraState(extra);
    std::vector<float> vals; for (int i = 0; i < kCount; ++i) vals.push_back(r.p->getNormalised(i));
    Rig s; s.p->beforeLoad(); for (int i = 0; i < kCount; ++i) s.p->setNormalised(i, vals[i]); s.p->loadExtraState(extra.data(), extra.size()); s.p->afterLoad(-1); s.run(0.2);
    int bad = 0; for (int i = 0; i < kSound; ++i) if (std::fabs(s.p->getNormalised(i) - vals[i]) > 1e-6) ++bad;
    { std::vector<uint8_t> again; s.p->saveExtraState(again); int n = 0; for (int i = 0; i < kCount; ++i) if (std::fabs(s.p->getNormalised(i) - vals[i]) > 1e-6) { ++n; std::printf("      differs after load: %s\n", kDesc[i].name); }
      check(again == extra, "state: the extra block is saved the same again"); }
    check(bad == 0 && s.p->testName(0) == r.p->testName(0), "state: %.0f of %.0f settings changed after a save and load", bad, kSound);
    Rig e; e.blank(); e.run(0.1);
    e.put(keop, 2); e.run(0.05); e.put(kEdit + kCommon + p_out, 55); e.run(0.05);
    check(e.get(O(3, p_out)) == 55 && e.get(O(1, p_out)) == 99, "edit window writes operator 3 only");
    e.put(O(3, p_coarse), 12); e.run(0.05);
    check(e.get(kEdit + kCommon + p_coarse) == 12, "edit window follows a change from outside");
    e.put(kepatch, 1); e.put(keop, 0); e.run(0.05); e.put(kEdit + c_alg, 5); e.run(0.05);
    check(e.get(B(c_alg)) == 5 && e.get(A(c_alg)) == 1, "edit patch B");
    e.put(kepatch, 0); e.run(0.05);
    e.put(kamount, 60); e.put(kkmut, 1); e.run(0.05);
    int changed = 0; for (int j = 0; j < kPerPatch; ++j) changed += e.get(A(j)) != e.p->param(A(j)).def;
    const float was = (float)changed;
    e.put(kkback, 1); e.run(0.05);
    check(was > 4 && e.get(O(3, p_out)) == 55 && e.p->testName(0) != "Mutant", "Mutate changes %.0f settings, Go Back returns", was);
    int bads = 0, quiet = 0; double hi = 0;
    for (int i = 0; i < e.p->numPrograms(); ++i)
    {
        Rig p; p.pick(i); p.on(48, 100); p.on(55, 100); p.on(60, 100); p.on(64, 100); p.run(1.2);
        if (!finite(p.L) || peak(p.L) > 0.95 || peak(p.R) > 0.95) ++bads;
        if (rms(p.L) < 0.003) ++quiet;
        hi = std::max(hi, std::max(peak(p.L), peak(p.R)));
    }
    check(e.p->numPrograms() == 64 && bads == 0 && quiet == 0, "64 programs: finite, peak %.2f, %.0f silent", hi, quiet);
}

// ---- 12: voice files ---------------------------------------------------------------------------------------------------------
static std::vector<uint8_t> makeBank()
{
    std::vector<uint8_t> d(4096, 0);
    for (int v = 0; v < 32; ++v)
    {
        uint8_t* b = &d[128 * v];
        static const int order[4] = {3, 1, 2, 0};
        for (int k = 0; k < 4; ++k)
        {
            const int o = order[k];
            uint8_t* q = b + 10 * k;
            q[0] = 31; q[1] = (uint8_t)(10 + o); q[2] = 2; q[3] = 9; q[4] = 12; q[5] = (uint8_t)(5 * o); q[6] = (1 << 6) | (2 << 3) | 3;
            q[7] = (uint8_t)(o == 0 ? 99 - 2 * v : 60 + o); q[8] = (uint8_t)(4 + 4 * o); q[9] = (1 << 3) | 4;
            b[73 + 2 * k] = (2 << 4) | 3; b[74 + 2 * k] = (uint8_t)((o << 4) | 5);
        }
        b[40] = (1 << 6) | (5 << 3) | 4; b[41] = 35; b[42] = 10; b[43] = 12; b[44] = 3; b[45] = (6 << 4) | (2 << 2) | 1; b[46] = 36; b[47] = 7;
        b[48] = 1 << 3; b[49] = 20; b[51] = 40; b[55] = 50;
        char n[11]; std::snprintf(n, sizeof n, "TEST %02d   ", v + 1); std::memcpy(b + 57, n, 10);
        for (int i = 67; i < 70; ++i) b[i] = 99;
        for (int i = 70; i < 73; ++i) b[i] = 50;
        b[81] = 3;
    }
    std::vector<uint8_t> f = {0xF0, 0x43, 0x00, 0x04, 0x20, 0x00};
    f.insert(f.end(), d.begin(), d.end());
    unsigned s = 0; for (uint8_t x : d) s += x;
    f.push_back((uint8_t)((0u - s) & 0x7F)); f.push_back(0xF7);
    return f;
}
static std::string write(const char* name, const std::vector<uint8_t>& f)
{
    const std::string p = std::string("build/tmp/") + name;
    FILE* h = std::fopen(p.c_str(), "wb"); if (h) { std::fwrite(f.data(), 1, f.size(), h); std::fclose(h); }
    return p;
}
static void files()
{
    const std::vector<uint8_t> good = makeBank();
    Rig r; r.blank(); r.run(0.05);
    const bool ok = r.p->testOpen(write("good.syx", good)); r.run(0.2);
    check(ok && r.p->testName(0) == "TEST 01" && r.get(O(1, p_out)) == 99 && r.get(O(3, p_out)) == 62 && r.get(O(2, p_wave)) == 1 && r.get(O(1, p_fixed)) == 0, "a good bank loads; voice 1 plays");
    check(r.get(A(c_alg)) == 5 && r.get(A(c_fb)) == 5 && r.get(A(c_trans)) == 12 && r.get(A(c_rev)) == 3 && r.get(O(4, p_shift)) == 2 && r.get(O(1, p_range)) == 3
          && r.get(O(4, p_fine)) == 5 && r.get(O(1, p_det)) == 1 && r.get(A(c_mono)) == 1 && r.get(A(c_bcpb)) == 0, "fields land where they belong");
    r.put(kvoice, 7); r.run(0.1);
    check(r.p->testName(0) == "TEST 07", "the voice knob picks voice 7");
    auto rejected = [&](const char* what, std::vector<uint8_t> f) {
        Rig t; t.blank(); t.run(0.05);
        std::vector<float> was; for (int i = 0; i < kSound; ++i) was.push_back(t.get(i));
        const bool took = t.p->testOpen(write("bad.syx", f)); t.run(0.2);
        int d = 0; for (int i = 0; i < kSound; ++i) d += t.get(i) != was[i];
        std::printf("%s  %s: refused, %d settings changed\n", !took && d == 0 ? "PASS" : "FAIL", what, d);
        if (took || d) ++fails;
    };
    auto fix = [](std::vector<uint8_t>& f) { unsigned s = 0; for (int i = 6; i < 4102; ++i) s += f[i]; f[4102] = (uint8_t)((0u - s) & 0x7F); };
    std::vector<uint8_t> f = good; f[4102] ^= 1; rejected("bad checksum", f);
    f = good; f.resize(3000); rejected("cut short", f);
    f = good; f[4103] = 0; rejected("no end byte", f);
    f = good; f[100] = 0x90; fix(f); rejected("a data byte over 127", f);
    f = good; f[6 + 7] = 120; fix(f); rejected("output level 120", f);
    f = good; f[6 + 46] = 60; fix(f); rejected("transpose out of range", f);
    f = good; f[3] = 0x09; rejected("a six-operator header", f);
    f = good; f[4] = 0x11; rejected("wrong byte count", f);
    rejected("empty file", std::vector<uint8_t>());
    { std::vector<uint8_t> z(70000); uint32_t s = 7; for (auto& x : z) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; x = (uint8_t)s; } rejected("70000 random bytes", z); }
    f = good; f[4] = 0x10; { Rig t; t.blank(); check(t.p->testOpen(write("mis.syx", f)), "the misprinted byte count 10 00 is accepted"); }
    f = {0x11, 0x22}; f.insert(f.end(), good.begin(), good.end()); { Rig t; t.blank(); check(t.p->testOpen(write("lead.syx", f)), "a bank after other bytes is found"); }
    {
        std::vector<uint8_t> extra; r.p->saveExtraState(extra);
        Rig t; t.p->loadExtraState(extra.data(), extra.size()); t.p->testWorker(); t.run(0.3); t.p->testAwake(); t.put(kvoice, 3); t.run(0.1);
        check(t.p->testName(0) == "TEST 03", "a project brings its bank back");
    }
    {   // the Banks folder and its knob
        std::filesystem::remove_all("build/tmp/plug");
        std::filesystem::create_directories("build/tmp/plug/Content/Banks/Inner");
        std::filesystem::create_directories("build/tmp/plug/Banks");
        std::vector<uint8_t> two = good; std::memcpy(&two[6 + 57], "SECOND 01 ", 10); fix(two);
        std::vector<uint8_t> bad = good; bad[4102] ^= 1;
        write("plug/Content/Banks/a_first.syx", good); write("plug/Content/Banks/b_bad.syx", bad); write("plug/Content/Banks/README.txt", {65});
        write("plug/Content/Banks/Inner/c_second.SYSEX", two); write("plug/Banks/d_own.syx", good);
        auto shown = [](Rig& t) { std::string s; t.p->formatValue(kBank, t.get(kBank), s); return s; };
        Rig t; t.blank(); t.p->testBanks("build/tmp/plug"); t.p->testWorker(); t.run(0.1); t.p->testAwake();
        check(shown(t) == "None", "Bank starts at None");
        t.put(kBank, 1); t.run(0.05); t.p->testWorker(); t.run(0.1);
        check(shown(t) == "a_first" && t.p->testName(0) == "TEST 01" && t.get(kvoice) == 1, "Bank 1 loads and plays its first voice");
        t.put(kvoice, 5); t.run(0.1); check(t.p->testName(0) == "TEST 05", "Voice then picks voice 5");
        t.put(kBank, 2); t.run(0.05); t.p->testWorker(); t.run(0.1);
        check(shown(t) == "c_second" && t.p->testName(0) == "SECOND 01", "a damaged file is skipped, a folder inside is read, .SYSEX counts");
        t.put(kBank, 3); t.run(0.05); t.p->testWorker(); t.run(0.1);
        check(shown(t) == "d_own" && t.p->testName(0) == "TEST 01", "a Banks folder straight in the plugin's folder works");
        t.put(kBank, 60); t.run(0.05); t.p->testWorker(); t.run(0.1);
        check(shown(t) == "--" && t.p->testName(0) == "TEST 01", "past the last bank nothing changes");
        t.put(kBank, 2); t.run(0.05); t.p->testWorker(); t.run(0.1);
        std::vector<uint8_t> extra; t.p->saveExtraState(extra);
        std::filesystem::rename("build/tmp/plug/Content/Banks/a_first.syx", "build/tmp/plug/Content/Banks/Inner/z.syx");
        Rig u; u.p->testBanks("build/tmp/plug"); u.p->loadExtraState(extra.data(), extra.size()); u.p->testWorker(); u.run(0.3);
        check(u.get(kBank) == 1 && shown(u) == "c_second", "a project finds its bank again after the folder changed");
        std::filesystem::copy_file("build/tmp/good.syx", "build/tmp/plug/Banks/e_new.syx");
        u.p->testAwake(); u.put(kBank, 0); u.run(0.05); u.p->testWorker(); u.put(kBank, 4); u.run(0.05); u.p->testWorker(); u.run(0.1);
        check(shown(u) == "e_new", "back at None it looks again: a new file appears");
    }
}

// ---- 13: steals, clicks, stuck notes, block sizes ----------------------------------------------------------------------------
static double clickOf(const Buf& b, size_t a, size_t e)     // largest second difference
{ double m = 0; for (size_t i = std::max<size_t>(2, a); i < std::min(e, b.size()); ++i) m = std::max(m, std::fabs((double)b[i] - 2 * b[i - 1] + b[i - 2])); return m; }
static void stress()
{
    {
        Rig r; r.blank(); r.put(knotes, 4); r.run(0.05); r.clear();
        for (int i = 0; i < 4; ++i) r.on(48 + 3 * i);
        r.run(0.4); const double steady = clickOf(r.L, 0, r.L.size());          // includes the instant attack of four notes
        const size_t at = r.L.size();
        for (int i = 0; i < 6; ++i) { r.on(65 + 2 * i); r.run(0.05); }
        check(clickOf(r.L, at, r.L.size()) < steady * 1.5, "steal: sharpest corner %.4f against %.4f at the first four notes", clickOf(r.L, at, r.L.size()), steady);
        check(r.sounding() <= 4 && r.held() <= 4, "never more than the limit");
    }
    {
        Rig r; r.blank(); r.run(0.05); r.clear(); r.on(60); r.run(0.3); const double steady = clickOf(r.L, 0, r.L.size());
        const size_t at = r.L.size();
        for (int i = 0; i < 10; ++i) { r.on(60); r.run(0.03); r.off(60); r.run(0.01); }
        check(clickOf(r.L, at, r.L.size()) < steady * 1.5, "the same key again: corner %.4f, first strike %.4f", clickOf(r.L, at, r.L.size()), steady);
        for (int a = 1; a <= 8; ++a) { r.put(A(c_alg), (float)a); r.run(0.02); }
        check(finite(r.L), "algorithm changes while sounding");
    }
    {
        Rig r; uint32_t s = 99; auto rnd = [&](int n) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (int)(s % (uint32_t)n); };
        double top = 0; bool fin = true;
        for (int round = 0; round < 40; ++round)
        {
            r.pick(rnd(64));
            for (int i = 0; i < 40; ++i) { const int c = rnd(kGlobal - 1) + 1; if (c != kvoice) r.p->setNormalised(c, rnd(1000) / 999.0f); }
            for (int i = 0; i < 60; ++i) { const int c = kPatch + rnd(2 * kPerPatch); r.p->setNormalised(c, rnd(1000) / 999.0f); }
            for (int i = 0; i < 30; ++i) { if (rnd(2)) r.on(20 + rnd(90), 1 + rnd(127)); else r.off(20 + rnd(90)); r.runN(1 + rnd(900)); }
            fin = fin && finite(r.L) && finite(r.R);
            top = std::max(top, peak(r.L));
            r.clear();
        }
        r.blank(); r.run(3.0);
        for (int i = 0; i < 128; ++i) r.off(i);
        r.send(MidiEvent::noteOn(0, 0, 0)); r.run(1.0);
        check(fin && top <= 1.2, "random settings: always finite, peak %.2f", top);
        check(r.held() == 0 && r.sounding() == 0, "no hanging note");
    }
    {
        Buf out[3]; static const int blocks[3] = {1, 64, 512};
        for (int k = 0; k < 3; ++k) { Rig r; r.pick(2); r.block = blocks[k]; r.on(50, 100); r.run(0.5); out[k] = r.L; }
        double d = 0; for (size_t i = 0; i < out[0].size(); ++i) d = std::max(d, std::max(std::fabs((double)out[0][i] - out[1][i]), std::fabs((double)out[0][i] - out[2][i])));
        check(d < 1e-6, "blocks of 1, 64 and 512 give the same audio (difference %.8f)", d);
        Rig r; r.pick(0); r.run(2.0); check(peak(r.L) == 0, "no notes, no sound");
    }
}

// ---- controls moved under a held note: no steps -------------------------------------------------------------------------
static void moves()
{
    struct C { const char* name; int id; float a, b; };
    const C c[] = {{"volume", kvolume, -6, -18}, {"cutoff", kcut, 18000, 900}, {"cutoff down to up", kcut, 900, 18000}, {"resonance", kres, 0, 60},
                   {"bright", kbright, 0, 30}, {"balance", kbalance, 0, 40}, {"pan A", kpana, 0, 50}, {"chorus", kchorus, 0, 60},
                   {"delay", kdmix, 0, 50}, {"reverb", krmix, 0, 50}, {"width", kwidth, 100, 0}, {"level op 1", O(1, p_out), 90, 70},
                   {"level op 2", O(2, p_out), 60, 75}, {"feedback", A(c_fb), 0, 4}, {"attack macro", kmatk, 0, 20}, {"converter", kconv, 0, 2}};
    for (const C& x : c)
    {
        Rig r; r.blank(); r.put(kcut, 18000); r.put(O(2, p_out), 60); r.put(O(4, p_out), 60); r.put(kvolume, -6); r.put(x.id, x.a);
        r.run(0.05); r.clear(); r.on(57, 100); r.run(0.5);
        const size_t s0 = r.L.size();
        r.put(x.id, x.b); r.run(0.5);
        const size_t s1 = r.L.size();
        r.put(x.id, x.a); r.run(0.5);
        const double a = clickOf(r.L, 11025, s0), b = clickOf(r.L, s0 + 4410, s1), moved = std::max(clickOf(r.L, s0 - 3, s0 + 4410), clickOf(r.L, s1 - 3, s1 + 4410));
        const double ratio = moved / std::max(1e-6, std::max(a, b));
        check(ratio < 1.6 || moved < 0.0006, (std::string("moving ") + x.name + " under a note: corner %.5f, standing %.5f").c_str(), moved, std::max(a, b));
    }
}

// ---- 14: cost -----------------------------------------------------------------------------------------------------------------
static void cost()
{
    double worst = 0; int who = 0;
    for (int i = -1; i < 64; ++i)
    {
        Rig r;
        if (i < 0) { r.blank(); r.put(kmode, 2); r.put(kchorus, 50); r.put(kdmix, 30); r.put(krmix, 30); r.put(kconv, 2); r.put(kcut, 3000); r.put(kres, 40);
                     for (int c = 0; c < 2; ++c) { const int base = kPatch + c * kPerPatch; r.put(base + c_fb, 7); r.put(base + c_pmd, 20); for (int o = 0; o < 4; ++o) r.put(base + kCommon + o * kOpN + p_out, 80); } }
        else r.pick(i);
        for (int n = 0; n < 16; ++n) r.on(36 + 3 * n, 100);
        double best = 1e9;
        for (int k = 0; k < 12; ++k)
        {
            r.clear();
            const auto a = std::chrono::steady_clock::now();
            r.run(i < 0 ? 4.0 : 1.0);
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count() / (i < 0 ? 4.0 : 1.0);
            best = std::min(best, t);
        }
        if (i < 0) check(best < 0.03, "16 voices, layer, every effect: %.2f %% of one core (quickest of 12); %.0f voices sounding", best * 100, r.sounding());
        else if (best > worst) { worst = best; who = i; }
    }
    check(worst < 0.03, "dearest program %.2f %% (program %.0f, 16 keys)", worst * 100, who + 1);
}

static void timing()
{
    struct V { const char* name; int voices; float conv, fx, cut; int outs; };
    const V v[7] = {{"nothing playing voices 1", 1, 0, 0, 18000, 80}, {"16 voices 1 op", 16, 0, 0, 18000, 0}, {"16 voices 4 ops", 16, 0, 0, 18000, 80},
                    {"+conv", 16, 2, 0, 18000, 80}, {"+fx", 16, 0, 30, 18000, 80}, {"+filter", 16, 0, 0, 3000, 80}, {"all", 16, 2, 30, 3000, 80}};
    for (const V& x : v)
    {
        Rig r; r.blank(); r.put(knotes, 16); r.put(kconv, x.conv); r.put(kchorus, x.fx); r.put(kdmix, x.fx); r.put(krmix, x.fx); r.put(kcut, x.cut);
        for (int o = 1; o <= 4; ++o) r.put(O(o, p_out), o == 1 ? 80 : (float)x.outs);
        for (int n = 0; n < x.voices; ++n) r.on(36 + 3 * n, 100);
        double best = 1e9;
        for (int k = 0; k < 12; ++k)
        {
            r.clear();
            const auto a = std::chrono::steady_clock::now();
            r.run(2.0);
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count() / 2);
        }
        std::printf("time %-26s %.2f %%\n", x.name, best * 100);
    }
}

// ---- demos and levels --------------------------------------------------------------------------------------------------------
static void wav(const std::string& path, const Buf& l, const Buf& r)
{
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    const uint32_t n = (uint32_t)l.size(), bytes = n * 4, sr = 44100, br = sr * 4, len = 36 + bytes, sixteen = 16;
    const uint16_t one = 1, two = 2, four = 4, bits = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&len, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&sixteen, 4, 1, f); std::fwrite(&one, 2, 1, f);
    std::fwrite(&two, 2, 1, f); std::fwrite(&sr, 4, 1, f); std::fwrite(&br, 4, 1, f); std::fwrite(&four, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&bytes, 4, 1, f);
    for (uint32_t i = 0; i < n; ++i) { int16_t s[2] = {(int16_t)(clampf(l[i], -1, 1) * 32767), (int16_t)(clampf(r[i], -1, 1) * 32767)}; std::fwrite(s, 4, 1, f); }
    std::fclose(f);
}
static int program(const char* name) { for (int i = 0; i < kProgramCount; ++i) if (!std::strcmp(kPrograms[i].name, name)) return i; return 0; }
static void demos(const std::string& dir)
{
    struct D { const char* file; const char* prog; std::vector<int> notes; bool chord; };
    const D d[5] = {{"1-bass", "Solid Floor", {36, 36, 39, 36, 43, 41, 36, 34}, false}, {"2-wood-bass", "Wood Upright", {36, 43, 48, 43, 41, 36, 39, 43}, false},
                    {"3-electric", "Glass Tines", {48, 55, 60, 64, 67}, true}, {"4-bells", "Ice Bell", {72, 76, 79, 84, 81}, false}, {"5-pad", "Smoke Pad", {48, 55, 59, 64}, true}};
    for (const D& x : d)
    {
        Rig r; r.pick(program(x.prog));
        if (x.chord) { for (int n : x.notes) { r.on(n, 100); r.run(0.02); } r.run(3.0); for (int n : x.notes) r.off(n); r.run(2.5); }
        else { for (int n : x.notes) { r.on(n, 104); r.run(0.32); r.off(n); r.run(0.05); } r.run(2.0); }
        wav(dir + "/" + x.file + ".wav", r.L, r.R);
        double sum = 0, hf = 0; float prev = 0, click = 0;
        for (size_t i = 0; i < r.L.size(); ++i) { sum += (double)r.L[i] * r.L[i]; const float dd = r.L[i] - prev; hf += (double)dd * dd; click = std::max(click, std::fabs(dd)); prev = r.L[i]; }
        std::printf("demo %-12s %-12s peak %.2f  rms %.1f dB  brightness %.0f Hz  largest step %.3f\n", x.file, x.prog, peak(r.L), db(std::sqrt(sum / r.L.size())),
                    std::sqrt(hf / std::max(1e-12, sum)) * 44100 / 6.2832, click);
    }
}
// ---- every Q-Linked control: does the sound follow it? ---------------------------------------------------------------------
// The handbook's qlink_live plays audio into a plugin and no notes, so an instrument is silent in it. This is the same
// question with notes: eleven positions of each control, a fresh instance each, tried in several setups.
static const int kSetups = 11;
static Buf phrase(int setup, int id, float n)
{
    Rig r; r.blank();
    for (int c = 0; c < 2; ++c)
    {
        const int base = kPatch + c * kPerPatch;
        r.put(base + c_fb, 3); r.put(base + c_pmd, 30); r.put(base + c_amd, 40); r.put(base + c_ams, 2); r.put(base + c_lspeed, 60);
        for (int o = 0; o < 4; ++o)
        {
            const int q = base + kCommon + o * kOpN;
            r.put(q + p_out, o ? 72.0f - 3 * o : 92.0f); r.put(q + p_coarse, (float)(4 + 4 * o)); r.put(q + p_ar, 24); r.put(q + p_d1r, 12);
            r.put(q + p_d1l, 9); r.put(q + p_d2r, 6); r.put(q + p_rr, 7); r.put(q + p_ame, 1); r.put(q + p_vel, 2);
        }
    }
    r.put(kmode, 2); r.put(kpana, -20); r.put(kpanb, 30); r.put(kchorus, 25); r.put(kdmix, 30); r.put(krmix, 25); r.put(kcut, 5000); r.put(knotes, 16);
    switch (setup)
    {
        case 1: r.put(kefx, 1); r.put(kelevel, 80); break;
        case 2: r.put(kefx, 2); break;
        case 3: r.put(kefx, 3); r.put(kch3, 12); break;
        case 4: r.put(kmode, 0); r.put(A(c_mono), 1); r.put(A(c_ptime), 60); break;
        case 5: r.put(kmode, 3); r.put(B(c_trans), 7); r.put(B(c_alg), 5); break;
        case 6: r.put(A(c_alg), 8); r.put(A(c_pl1), 80); r.put(A(c_pl2), 62); r.put(A(c_pl3), 30); r.put(A(c_pr1), 50); r.put(A(c_pr2), 40); r.put(A(c_pr3), 40);
                for (int o = 1; o <= 4; ++o) r.put(O(o, p_fixed), 1); break;
        case 7: r.put(kmode, 0); r.put(A(c_rev), 3); r.put(knotes, 3); for (int o = 1; o <= 4; ++o) r.put(O(o, p_d1l), 4); break;
        case 8: r.p->testOpen(write("ql.syx", makeBank())); break;
        case 9: r.put(A(c_pl1), 85); r.put(A(c_pl2), 66); r.put(A(c_pl3), 20); r.put(A(c_pr1), 99); r.put(A(c_pr2), 55); r.put(A(c_pr3), 45);
                r.put(A(c_bceg), 60); r.put(keop, 1); r.put(O(2, p_ebs), 4); r.put(kefx, 0); break;
        case 10: for (int o = 1; o <= 4; ++o) { r.put(O(o, p_out), 99); r.put(O(o, p_d1l), 15); } r.put(A(c_alg), 8); r.put(A(c_bceg), 60); r.put(kmode, 0); r.put(kcut, 18000); break;
        default: break;
    }
    r.run(0.1);
    if (id >= 0) r.p->setNormalised(id, n);
    r.run(0.05);
    if (id == kamount) r.put(kkmut, 1);
    r.run(0.05); r.clear();
    r.raw(0xB0, 1, 90); r.raw(0xB0, 2, 90); r.raw(0xB0, 4, 100); r.raw(0xD0, 60, 0); r.raw(0xE0, 0, 90);
    if (setup == 5 || setup == 7) { for (int k = 0; k < 16; ++k) { r.on(24 + 5 * k, 70 + 3 * k); r.run(0.03); } r.run(0.3); for (int k = 0; k < 16; ++k) r.off(24 + 5 * k); }
    else { r.on(48, 80); r.run(0.45); r.on(64, 120); r.run(0.45); r.off(48); r.run(0.1); r.off(64); }
    if (setup == 4) { r.run(0.2); r.on(52, 100); r.run(0.4); r.off(52); }
    r.run(1.0);
    Buf out = r.L; out.insert(out.end(), r.R.begin(), r.R.end());
    return out;
}
static int qlinks(int argc, char** argv)
{
    int bad = 0;
    for (int a = 2; a < argc; ++a)
    {
        const int id = std::atoi(argv[a]);
        int best = 0, need = 1, where = -1;
        for (int setup = 0; setup < kSetups && best < need; ++setup)
        {
            Buf last; std::string text, was; int moved = 0, texts = 0;
            for (int i = 0; i <= 10; ++i)
            {
                const Buf now = phrase(setup, id, i / 10.0f);
                Rig t; t.p->setNormalised(id, i / 10.0f); std::string s;
                if (!t.p->formatValue(id, t.p->get(id), s)) s = t.p->param(id).display(t.p->get(id));
                if (s != was) { ++texts; was = s; }
                if (i)
                {
                    double d = 0, x = 1e-12; for (size_t k = 0; k < std::min(now.size(), last.size()); ++k) { d += std::pow((double)now[k] - last[k], 2); x += std::max((double)now[k] * now[k], (double)last[k] * last[k]); }
                    moved += 10 * std::log10(d / x + 1e-15) > -60;
                }
                last = now;
            }
            // a delay longer than the phrase and a glide switch have fewer steps that can be heard
            const int n = !std::strcmp(kDesc[id].id, "e_ldelay") ? 4 : std::max(1, std::min(8, texts - 2));
            if (moved > best || where < 0) { best = moved; need = n; where = setup; }
        }
        const bool ok = best >= need;
        bad += !ok;
        std::printf("%s  %-18s sound changes in %2d of 10 steps (setup %d)\n", ok ? "ok  " : "LOOK", kDesc[id].name, best, where);
    }
    return bad;
}

static std::string lcdText(Rig& r)
{
    std::string t;
    for (int n = 0; n < kLcdN; ++n) t += (char)(32 + (int)std::lround(r.get(kLcd + n) * 94));
    return t;
}
static void panelParts()         // the DX-style panel: the editor page's edit set, the envelope pictures, the LCD
{
    Rig r; r.blank(); r.run(0.1); r.p->testWorker(); r.run(0.05);
    const int q3 = kQuick + 2 * kQuickN;
    r.put(q3 + 1, 71); r.run(0.05);
    check(r.get(O(3, p_out)) == 71 && r.get(O(1, p_out)) == 99, "editor: operator 3's level reaches operator 3 only");
    r.put(O(2, p_ar), 9); r.run(0.05);
    check(r.get(kQuick + kQuickN + 3) == 9, "editor: follows a change from outside");
    r.put(keop, 2); r.run(0.05); r.put(kEdit + kCommon + p_out, 44); r.run(0.05);
    check(r.get(q3 + 1) == 44, "editor: follows the operator page");
    r.p->testWorker(); r.run(0.05);
    check(lcdText(r) == "3 LEVEL       44", "LCD: names the turned setting");
    std::printf("      [%s]\n", lcdText(r).c_str());
    for (int n = 0; n < 60; ++n) r.p->testWorker();
    r.run(0.05);
    check(lcdText(r).substr(0, 2) == "A ", "LCD: goes back to the voice name");
    std::printf("      [%s]\n", lcdText(r).c_str());
    r.put(kepatch, 1); r.run(0.05); r.put(kQuick + 1, 12); r.run(0.05);
    check(r.get(B(kCommon + p_out)) == 12 && r.get(O(1, p_out)) == 99, "editor: patch B is its own");
    int odd = 0;
    std::string seen;
    for (int i = 0; i < kSound; ++i)                                     // every setting has a name and a value that fit
    {
        if ((i >= kEdit && i < kPatch) || (i < kGlobal && kLcdGlobal[i] == nullptr)) continue;
        const float hi = r.p->param(i).max, was = r.get(i);
        r.put(i, was != hi ? hi : r.p->param(i).min); r.run(0.004); r.p->testWorker(); r.run(0.004);
        const std::string t = lcdText(r);
        if (t[0] == ' ' || t.size() != 16 || t.find(' ') == std::string::npos || t.back() == ' ') { ++odd; seen += "[" + t + "] "; }
        r.put(i, was); r.run(0.004); r.p->testWorker(); r.run(0.004);
    }
    check(odd == 0, "LCD: %.0f settings do not fit", odd);
    if (odd) std::printf("      %s\n", seen.c_str());
    Rig c; c.blank();
    c.put(O(1, p_ar), 12); c.put(O(1, p_d1r), 14); c.put(O(1, p_d1l), 9); c.put(O(1, p_d2r), 6); c.run(0.1);
    float top = 0; for (int n = 0; n < kCurveN; ++n) top = std::max(top, c.get(kCurve + n));
    check(top > 0.9f && c.get(kCurve) < 0.5f && c.get(kCurve + 20) < 0.65f && c.get(kCurve + 20) > 0.2f && c.get(kCurve + 31) < 0.1f, "envelope picture rises, falls and is let go");
    c.pick(5); c.run(0.1);
    int drawn = 0; for (int n = 0; n < 4 * kCurveN; ++n) drawn += c.get(kCurve + n) > 0;
    check(drawn > 40, "envelope pictures are drawn again after a program (%.0f columns)", drawn);
}
static void dump(int i)          // what a program looks like to the skin: normalised value and its text, one line a parameter
{
    Rig r; r.pick(i); r.p->testWorker(); r.on(48, 100); r.on(60, 100); r.run(0.3);
    for (int k = 0; k < kCount; ++k)
    {
        std::string t;
        if (!r.p->formatValue(k, r.p->get(k), t)) t = r.p->param(k).display(r.p->get(k));
        std::printf("%.5f\t%s\n", r.p->getNormalised(k), t.c_str());
    }
}
static void level(int first, int step)
{
    for (int i = first; i < kProgramCount; i += step)
    {
        Rig r; r.pick(i);
        const bool bass = i < 16;
        double loud = 0;
        if (bass) r.on(36, 100); else { r.on(48, 100); r.on(60, 100); r.on(64, 100); r.on(67, 100); }
        r.run(1.0);
        Rig s; s.pick(i); s.on(36, 127); s.on(48, 127); s.on(55, 127); s.on(60, 127); s.run(1.0);
        // loudness: the loudest 100 ms
        for (size_t a = 0; a + 4410 <= r.L.size(); a += 2205) loud = std::max(loud, 0.5 * (rms(r.L, a, a + 4410) + rms(r.R, a, a + 4410)));
        std::printf("%d\t%s\t%.3f\t%.3f\t%.1f\n", i, kPrograms[i].name, db(loud), db(std::max(peak(s.L), peak(s.R))), r.get(kvolume));
    }
}

int main(int argc, char** argv)
{
    void (*parts[])() = {waves, algorithms, sidebands, tuning, levels, envelopes, motion, performance, compact, colour, state, files, stress, moves, panelParts, cost};
    const int n = (int)(sizeof parts / sizeof parts[0]);
    const std::string a = argc > 1 ? argv[1] : "";
    if (a == "--parts") { std::printf("%d\n", n); return 0; }
    if (a == "--qlinks") return qlinks(argc, argv);
    if (a == "--dump") { dump(std::atoi(argv[2])); return 0; }
    if (a == "--time") { timing(); return 0; }
    if (a == "--level") { level(std::atoi(argv[2]), std::atoi(argv[3])); return 0; }
    if (a == "--wav") { demos(argv[2]); return 0; }
    if (a == "--part") parts[std::atoi(argv[2]) - 1]();
    else for (auto f : parts) f();
    return fails;
}
