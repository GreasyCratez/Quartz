// GreasyCratez Quartz: a four-operator FM synthesizer with two voices to layer or split. SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
//
// Signal flow:
//   keys -> note effect (echo, chord) -> voices: patch A and/or B (Play Mode), four operators each, one of 8 algorithms
//   (qz_engine.h) -> DC block on the carriers -> place -> converter colour -> low-pass -> chorus, delay, reverb (qz_fx.h) -> out
//
// The voice pages show ONE patch and ONE of its operators (the "edit set" of parameters, e_ / o_). syncEdit() copies between
// them and the real settings (a_ / b_, a1_ .. b4_), both ways, once a block.
//
// Threads:
//   audio   plays, keeps the edit set, loads voices from the bank it was handed; it alone calls the host: at most 48 parameter
//           reports a block, lamps ten times a second, none in the two seconds after a load
//   worker  the file browser; reads a bank file and hands it over through pending_ / retired_
//
// The parameter list comes from tools/panel.py (src/qz_params.h), the programs from tools/bank.py (src/qz_bank.h).
// Parameter 0 is Volume, which the MPC nudges on every load.
#include "qz_engine.h"
#include "gc_levels.h"
#include "qz_fx.h"
#include "qz_params.h"
#include "qz_syx.h"
#include "qz_bank.h"
#include "gc_browser.h"
#include "mpc_resources.h"
#include "gc_preset_report.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#if defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

using namespace qz;
#if defined(_WIN32)
using namespace winfs;        // opendir and friends
#endif

class Quartz : public mpc::Plugin
{
    // a short text any thread may read while the audio thread writes it
    struct Name {
        std::atomic<uint64_t> w[2]{};
        void set(const char* s) { char b[16] = {0}; std::strncpy(b, s, 15); uint64_t q[2]; std::memcpy(q, b, sizeof q); w[0].store(q[0]); w[1].store(q[1]); }
        std::string get() const { uint64_t q[2] = {w[0].load(), w[1].load()}; char b[17] = {0}; std::memcpy(b, q, sizeof q); return b; }
    };

    Engine engine_;
    Converter conv_;
    Lowpass lowpass_;
    Fx fx_;
    Fx::Set fxs_{};
    Hands to_;                                        // where the wheels are going
    float breathCc_ = 0, pressure_ = 0, express_ = 1, expressTo_ = 1, volume_ = 1;
    float cut_ = 18000, res_ = 0, p_[kSound] = {0};
    float bpm_ = 0, sr_ = 44100;
    bool stale_ = true;
    std::atomic<bool> clear_{true}, picking_{false}, stop_{false};
    float bufL_[TICK] = {0}, bufR_[TICK] = {0};       // sound is made TICK samples at a time, whatever the block size
    int bufPos_ = TICK, silent_ = 0, quiet_ = 0, liveClock_ = 0, meterShown_[4] = {-1, -1, -1, -1};

    std::atomic<bool> dirty_[kCount];
    std::atomic<int> nDirty_{0};
    int next_ = 0;

    int editPatch_ = 0, editOp_ = 0, lastVoice_ = 0, heldKey_ = -1;
    float lastE_[kEditN] = {0}, lastR_[kEditN] = {0};
    float lastQ_[4 * kQuickN] = {0}, lastQR_[4 * kQuickN] = {0};     // the EDITOR page's own edit set: all four operators
    int curveOf_[4] = {-1, -1, -1, -1}, curveNext_ = 0;              // what each drawn envelope was made from
    std::atomic<int> touched_{-1};                    // the setting that moved last, for the LCD
    std::atomic<uint64_t> lcd_[2]{};                  // its 16 characters: the worker writes, the audio thread shows
    uint64_t lcdShown_[2] = {0, 0};
    int lcdTouch_ = -1, lcdHold_ = 0;                 // the worker's
    Name chName_[2], undoName_[2];
    float undo_[2 * kPerPatch] = {0};
    bool haveUndo_ = false;
    uint32_t rnd_ = 0x2545F491u;

    // voice files
    Bank* bank_ = nullptr;                            // the audio thread's
    std::atomic<Bank*> pending_{nullptr}, retired_{nullptr};
    gcb::Browser browser_{brAccepts};                 // the worker's
    std::string brText_[gcb::kRows + 1], bankPath_, wanted_;     // under txt_
    std::atomic<unsigned> brCmd_{0};
    std::atomic<bool> brNew_{false}, opened_{false}, restore_{false};
    std::atomic<bool> silentBank_{false};
    // the Bank knob: the banks in the plugin's own Banks folder
    static constexpr int kMaxBanks = 99;
    std::string plugin_;                              // this plugin's folder
    std::vector<std::string> bankFiles_;              // the worker's
    std::vector<std::string> bankNames_;              // under txt_
    std::atomic<bool> look_{true};                    // look in the folders again
    std::atomic<int> wantBank_{0}, bankAt_{-1};       // the knob asks for a bank; where a bank opened another way is on the knob
    int lastBank_ = 0;                                // the audio thread's
    mutable std::mutex txt_;
    std::mutex wakeMutex_;
    std::condition_variable wake_;
    std::thread worker_;

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Quartz";
        i.vendor = "GreasyCratez";
        i.isInstrument = true;
        i.uniqueId = MPC_FOURCC('Q', 'r', 't', 'z');
        i.version = 2020;                             // 0.2.2 = X*10000 + Y*1000 + Z*10
        i.numInputs = 0;
        i.numOutputs = 2;
        i.tailSamples = 441000;
        return i;
    }
    static int whole(float x) { return (int)std::floor(x + 0.5f); }
    int at(int j) const { return whole(get(j)); }
    static int real(int k, int patch, int op) { return kPatch + patch * kPerPatch + (k < kCommon ? k : k + op * kOpN); }

    // ----- reports to the MPC -----------------------------------------------------------------------------------------
    void mark(int j) { if (!dirty_[j].exchange(true, std::memory_order_acq_rel)) nDirty_.fetch_add(1, std::memory_order_acq_rel); }
    void put(int j, float v) { if (get(j) != v) { set(j, v); mark(j); } }
    void flip(int j) { set(j, get(j) > 0.5f ? 0.0f : 1.0f); mark(j); }           // a label re-reads its text when its value moves
    void report()
    {
        if (quiet_ > 0 || nDirty_.load(std::memory_order_acquire) <= 0) return;
        for (int sent = 0, drawn = 0, i = 0; i < kCount && sent < 48; ++i)
        {
            const int j = next_;
            next_ = (next_ + 1) % kCount;
            if (j >= kCurve && drawn >= 8) continue;                    // pictures wait: at most eight a block
            if (!dirty_[j].exchange(false, std::memory_order_acq_rel)) continue;
            nDirty_.fetch_sub(1, std::memory_order_acq_rel);
            notifyHostParameterChanged(j);
            ++sent;
            drawn += j >= kCurve;
        }
    }

    // ----- the edit set -----------------------------------------------------------------------------------------------
    void seedEdit()
    {
        editPatch_ = clampi(at(kepatch), 0, 1); editOp_ = clampi(at(keop), 0, 3);
        for (int k = 0; k < kEditN; ++k)
        {
            const float v = get(real(k, editPatch_, editOp_));
            if (get(kEdit + k) != v) { put(kEdit + k, v); mark(kEdit + k); }
            lastE_[k] = lastR_[k] = v;
        }
        seedQuick();
        retell();
        flip(kName + 2);
    }
    static int quickReal(int k, int patch) { return real(kCommon + kQuickField[k % kQuickN], patch, k / kQuickN); }
    void seedQuick()
    {
        for (int k = 0; k < 4 * kQuickN; ++k) { const float v = get(quickReal(k, editPatch_)); put(kQuick + k, v); lastQ_[k] = lastQR_[k] = v; }
    }
    void syncQuick()
    {
        for (int k = 0; k < 4 * kQuickN; ++k)
        {
            const int r = quickReal(k, editPatch_);
            const float e = get(kQuick + k), v = get(r);
            if (e != lastQ_[k]) { put(r, e); lastQ_[k] = lastQR_[k] = e; }
            else if (v != lastQR_[k]) { put(kQuick + k, v); lastQ_[k] = lastQR_[k] = v; }
        }
    }
    // One operator's envelope as 32 heights: attack, two decays, key off at 24, release. A sketch of the shape, not to time scale.
    void drawCurve()
    {
        const int o = curveNext_;
        curveNext_ = (curveNext_ + 1) & 3;
        const int b = real(kCommon, editPatch_, o);
        const int ar = clampi(at(b + p_ar), 0, 31), d1 = clampi(at(b + p_d1r), 0, 31), dl = clampi(at(b + p_d1l), 0, 15),
                  d2 = clampi(at(b + p_d2r), 0, 31), rr = clampi(at(b + p_rr), 1, 15);
        const int from = ar | d1 << 5 | dl << 10 | d2 << 14 | rr << 19;
        if (from == curveOf_[o]) return;
        curveOf_[o] = from;
        const float ta = (31 - ar) * 0.26f, td = (31 - d1) * 0.36f, low = dl / 15.0f, fall = d2 * d2 * 0.00035f + (d2 ? 0.004f : 0.0f), tr = (15 - rr) * 0.45f + 0.7f;
        auto held = [&](float t) {
            if (ar == 0) return 0.0f;
            if (t < ta) { const float x = 1 - t / ta; return 1 - x * x; }
            t -= ta;
            if (d1 == 0 || dl == 15) return dl == 15 ? std::max(0.0f, 1 - t * fall) : 1.0f;      // decay 1 at 0 never gets to decay 2
            if (t < td) return 1 - (1 - low) * t / td;
            return std::max(0.0f, low - (t - td) * fall);
        };
        const float off = held(24.0f);
        for (int n = 0; n < kCurveN; ++n)
        {
            const float t = n + 0.5f, y = t < 24 ? held(t) : off * std::max(0.0f, 1 - (t - 24) / tr);
            put(kCurve + o * kCurveN + n, (float)whole(clampf(y, 0.0f, 1.0f) * 40) / 40.0f);
        }
    }
    void showLcd()
    {
        for (int w = 0; w < 2; ++w)
        {
            const uint64_t now = lcd_[w].load(std::memory_order_acquire);
            if (now == lcdShown_[w]) continue;
            lcdShown_[w] = now;
            char c[8];
            std::memcpy(c, &now, 8);
            for (int n = 0; n < 8; ++n) put(kLcd + 8 * w + n, (float)(clampi((unsigned char)c[n], 32, 126) - 32) / 94.0f);
        }
    }
    // worker: the voice's name, or for two seconds the setting that was just turned
    void lcdRound()
    {
        const int t = touched_.exchange(-1, std::memory_order_acq_rel);
        if (t >= 0) { lcdTouch_ = t; lcdHold_ = 50; }
        else if (lcdHold_ > 0) --lcdHold_;
        char s[40];
        if (lcdHold_ > 0 && lcdTouch_ >= 0)
        {
            const int i = lcdTouch_;
            char name[16] = {0};
            if (i < kGlobal) std::snprintf(name, sizeof name, "%s", kLcdGlobal[i] ? kLcdGlobal[i] : "");
            else
            {
                const int k = (i - kPatch) % kPerPatch;
                if (k < kCommon) std::snprintf(name, sizeof name, "%s", kLcdCommon[k]);
                else std::snprintf(name, sizeof name, "%d %s", (k - kCommon) / kOpN + 1, kLcdOp[(k - kCommon) % kOpN]);
            }
            std::string v;
            if (!formatValue(i, get(i), v)) v = param(i).display(get(i));
            const int room = 15 - (int)std::strlen(name);
            if ((int)v.size() > room) v.erase(std::remove(v.begin(), v.end(), ' '), v.end());
            if ((int)v.size() > room) v.resize((size_t)room);
            std::snprintf(s, sizeof s, "%s%*s", name, 16 - (int)std::strlen(name), v.c_str());
        }
        else
        {
            const int c = clampi(at(kepatch), 0, 1);
            std::snprintf(s, sizeof s, "%c %-14.14s", 'A' + c, chName_[c].get().c_str());
        }
        uint64_t q[2];
        std::memcpy(q, s, sizeof q);
        lcd_[0].store(q[0], std::memory_order_release); lcd_[1].store(q[1], std::memory_order_release);
    }
    void retell()                                    // texts that depend on another control
    {
        mark(kEdit + kCommon + p_coarse); mark(kEdit + kCommon + p_fine);
        for (int o = 0; o < 4; ++o) mark(kQuick + o * kQuickN + 2);
    }
    void syncEdit()
    {
        if (at(kepatch) != editPatch_ || at(keop) != editOp_) { seedEdit(); return; }
        for (int k = 0; k < kEditN; ++k)
        {
            const int r = real(k, editPatch_, editOp_);
            const float e = get(kEdit + k), v = get(r);
            const bool other = k >= kCommon && (k - kCommon == p_fixed || k - kCommon == p_range || k - kCommon == p_coarse);
            if (e != lastE_[k]) { put(r, e); lastE_[k] = lastR_[k] = e; if (other) retell(); }
            else if (v != lastR_[k]) { put(kEdit + k, v); lastE_[k] = lastR_[k] = v; if (other) retell(); }
        }
        syncQuick();
    }

    // ----- voices and tools (audio thread) ----------------------------------------------------------------------------
    void rename(int c, const char* n) { chName_[c].set(n); flip(kName + c); if (c == editPatch_) flip(kName + 2); }
    void loadVoice(int c, int n)                      // voice n (1..32) of the opened bank into patch c
    {
        if (!bank_ || n < 1 || n > 32) return;
        for (int j = 0; j < kPerPatch; ++j) put(kPatch + c * kPerPatch + j, bank_->v[n - 1][j]);
        rename(c, bank_->name[n - 1]);
        seedEdit();
    }
    float dice() { rnd_ ^= rnd_ << 13; rnd_ ^= rnd_ >> 17; rnd_ ^= rnd_ << 5; return (float)(rnd_ >> 8) / 16777216.0f; }
    void nudge(int j, float by, float chance)
    {
        if (dice() > chance) return;
        put(j, (float)clampi(at(j) + whole((dice() * 2 - 1) * by), (int)param(j).min, (int)param(j).max));
    }
    void mutate(int c, float a)
    {
        if (a <= 0) return;
        const int base = kPatch + c * kPerPatch;
        const int alg = clampi(at(base + c_alg) - 1, 0, 7);
        for (int o = 0; o < 4; ++o)
        {
            const int q = base + kCommon + o * kOpN;
            const bool carrier = kCarriers[alg] >> o & 1;
            if (!carrier)
            {
                nudge(q + p_out, 22 * a, 0.8f);
                if (dice() < 0.6f * a) { static const int pick[10] = {4, 8, 10, 13, 16, 19, 22, 26, 0, 40}; put(q + p_coarse, (float)pick[(int)(dice() * 9.99f)]); }
                nudge(q + p_wave, 7, 0.25f * a);
                nudge(q + p_vel, 3, 0.4f * a);
                nudge(q + p_d1l, 5 * a, 0.6f);
                nudge(q + p_d1r, 9 * a, 0.6f);
            }
            nudge(q + p_det, 3 * a, 0.5f);
            nudge(q + p_rr, 3 * a, 0.3f);
        }
        nudge(base + c_fb, 4 * a, 0.7f);
        rename(c, "Mutant");
    }
    void doKey(int k)
    {
        const int c = editPatch_;
        if (k == kkback)
        {
            if (!haveUndo_) return;
            for (int j = 0; j < 2 * kPerPatch; ++j) { const float now = get(kPatch + j); put(kPatch + j, undo_[j]); undo_[j] = now; }
            for (int q = 0; q < 2; ++q)
            {
                const std::string now = chName_[q].get(), old = undoName_[q].get();
                rename(q, old.c_str()); undoName_[q].set(now.c_str());
            }
        }
        else
        {
            for (int j = 0; j < 2 * kPerPatch; ++j) undo_[j] = get(kPatch + j);
            for (int q = 0; q < 2; ++q) undoName_[q].set(chName_[q].get().c_str());
            haveUndo_ = true;
            mutate(c, clampf(get(kamount) * 0.01f, 0.0f, 1.0f));
        }
        seedEdit();
    }
    void hands()                                      // once a block, before the settings are read
    {
        if (picking_.load(std::memory_order_acquire)) return;
        if (retired_.load(std::memory_order_acquire) == nullptr)
            if (Bank* b = pending_.exchange(nullptr, std::memory_order_acq_rel))
            {
                retired_.store(bank_, std::memory_order_release);
                bank_ = b;
                if (!silentBank_.exchange(false)) opened_.store(true);
            }
        for (int k = kkmut; k <= kkback; ++k)
        {
            if (get(k) < 0.5f) { if (heldKey_ == k) heldKey_ = -1; continue; }
            if (quiet_ <= 0 && heldKey_ != k) { heldKey_ = k; doKey(k); }
            set(k, 0.0f); mark(k);
        }
        syncEdit();
        drawCurve();
        showLcd();
        for (int k = 0; k < gcb::kKeys; ++k)
        {
            if (get(kBrKey + k) < 0.5f) continue;
            if (quiet_ <= 0) brCmd_.fetch_or(1u << k, std::memory_order_acq_rel);
            set(kBrKey + k, 0.0f); mark(kBrKey + k);
        }
        if (brNew_.exchange(false, std::memory_order_acq_rel))
            for (int r = 0; r <= gcb::kRows; ++r) flip(kBrTxt + r);
        if (opened_.exchange(false, std::memory_order_acq_rel))          // a file was opened: its first voice plays at once
        {
            put(kvoice, 1.0f); lastVoice_ = 1;
            loadVoice(editPatch_, 1);
            if ((editPatch_ == 0 && at(kmode) == 1) || (editPatch_ == 1 && at(kmode) == 0)) put(kmode, (float)editPatch_);
        }
        const int shown = bankAt_.exchange(-1, std::memory_order_acq_rel);
        if (shown >= 0) { put(kBank, (float)shown); lastBank_ = shown; }          // the knob follows the file page and the project
        const int b = at(kBank);
        if (b != lastBank_)
        {
            lastBank_ = b;
            if (quiet_ <= 0) { if (b > 0) wantBank_.store(b, std::memory_order_release); else look_.store(true); }   // back at None: look again
        }
        const int n = at(kvoice);
        if (n != lastVoice_)
        {
            lastVoice_ = n;
            if (quiet_ <= 0 && n > 0) loadVoice(editPatch_, n);           // a project coming in is not a hand on the knob
        }
    }

    // ----- settings ---------------------------------------------------------------------------------------------------
    void derive(const float* p, float bpm)
    {
        auto n = [&](int j) { return whole(p[j]); };
        auto pc = [&](int j) { return p[j] * 0.01f; };
        Set& s = engine_.s;
        s.mode = n(kmode); s.split = n(ksplit); s.notes = n(knotes); s.compact = n(kmodel); s.conv = n(kconv);
        s.detune = p[kdetune] * 0.01f; s.shift = (float)n(kshift); s.balance = p[kbalance] / 50.0f;
        s.pan[0] = p[kpana] / 50.0f; s.pan[1] = p[kpanb] / 50.0f;
        s.bright = p[kbright]; s.matk = p[kmatk]; s.mdec = p[kmdec]; s.mrel = p[kmrel];
        s.efx = n(kefx); s.etime = p[ketime] * 0.001f; s.epitch = n(kepitch); s.efb = n(kefb); s.elevel = p[kelevel] / 99.0f;
        s.epsel = n(kepsel); s.epdir = n(kepdir); s.eprange = p[keprange] / 99.0f;
        s.ch[0] = n(kch1); s.ch[1] = n(kch2); s.ch[2] = n(kch3);
        for (int c = 0; c < 2; ++c)
        {
            const float* q = p + kPatch + c * kPerPatch;
            auto z = [&](int j) { return whole(q[j]); };
            PatchSet& d = s.patch[c];
            d.alg = z(c_alg) - 1; d.fb = z(c_fb); d.lwave = z(c_lwave); d.lsync = z(c_lsync); d.pms = z(c_pms); d.ams = z(c_ams);
            d.trans = z(c_trans); d.mono = z(c_mono); d.pmode = z(c_pmode); d.ptime = z(c_ptime); d.bendr = z(c_bendr); d.rev = z(c_rev);
            for (int k = 0; k < 3; ++k) { d.pr[k] = z(c_pr1 + k); d.pl[k] = z(c_pl1 + k); }
            d.lhz = lfoHz(z(c_lspeed)); d.ldelay = lfoDelaySec(z(c_ldelay));
            d.pmd = q[c_pmd] / 99; d.amd = q[c_amd] / 99; d.mwp = q[c_mwp] / 99; d.mwa = q[c_mwa] / 99; d.bcp = q[c_bcp] / 99;
            d.bca = q[c_bca] / 99; d.bcpb = q[c_bcpb] / 50; d.bceg = q[c_bceg] / 99; d.fcv = q[c_fcv] / 99; d.fcp = q[c_fcp] / 99; d.fca = q[c_fca] / 99;
            for (int o = 0; o < 4; ++o)
            {
                const float* w = q + kCommon + o * kOpN;
                auto u = [&](int j) { return whole(w[j]); };
                OpSet& t = d.op[o];
                t.on = u(p_on) != 0; t.wave = u(p_wave); t.fixed = u(p_fixed) != 0; t.range = u(p_range); t.coarse = u(p_coarse);
                t.fine = u(p_fine); t.det = u(p_det); t.ar = u(p_ar); t.d1r = u(p_d1r); t.d1l = u(p_d1l); t.d2r = u(p_d2r); t.rr = u(p_rr);
                t.shift = u(p_shift); t.rs = u(p_rs); t.ls = u(p_ls); t.out = u(p_out); t.vel = u(p_vel); t.ebs = u(p_ebs); t.ame = u(p_ame) != 0;
            }
        }
        static const float beats[7] = {0.25f, 1 / 3.0f, 0.5f, 0.75f, 1, 1.5f, 2};
        cut_ = p[kcut]; res_ = pc(kres);
        fxs_.drive = 0; fxs_.chorus = pc(kchorus); fxs_.chRate = p[kchrate]; fxs_.chDepth = pc(kchdepth); fxs_.width = pc(kwidth);
        fxs_.dMix = pc(kdmix); fxs_.dFb = pc(kdfb); fxs_.dTone = pc(kdtone);
        fxs_.dSamples = std::min((float)(Fx::kDl - 4), beats[clampi(n(kdtime), 0, 6)] * 60.0f / bpm * sr_);
        fxs_.rMix = pc(krmix); fxs_.rSize = pc(krsize); fxs_.rDamp = pc(krdamp); fxs_.rMod = 0.3f;
        fxs_.low = 0; fxs_.high = 0;
        volume_ = p[kvolume] <= -39.95f ? 0.0f : std::pow(10.0f, p[kvolume] / 20.0f);
    }

    // ----- playing ----------------------------------------------------------------------------------------------------
    void handleMidi(const mpc::MidiEvent& e)
    {
        if (e.isNoteOn()) { engine_.noteOn(e.note(), (float)e.velocity() / 127.0f); silent_ = 0; }
        else if (e.isNoteOff()) engine_.noteOff(e.note());
        else if (e.isAllNotesOff()) engine_.allOff();
        else if (e.isPitchBend()) to_.bend = clampf((float)e.pitchBend() / 8191.0f, -1.0f, 1.0f);
        else if (e.status() == 0xD0) pressure_ = (float)e.data[1] / 127.0f;
        else if (e.status() == 0xA0) pressure_ = (float)e.data[2] / 127.0f;
        else if (e.isController())
        {
            const float v = (float)e.controllerValue() / 127.0f;
            switch (e.controller())
            {
                case 1: to_.wheel = v; break;
                case 2: breathCc_ = v; break;
                case 4: to_.foot = v; break;
                case 11: expressTo_ = v; break;
                case 64: engine_.pedal(v >= 0.5f); break;
                default: break;
            }
        }
    }
    void makeTick()
    {
        const float k = std::min(1.0f, TICK / (sr_ * 0.006f));          // hands arrive in steps of 1/127
        Hands& h = engine_.hands;
        h.wheel += (to_.wheel - h.wheel) * k;
        h.breath += (std::max(breathCc_, pressure_) - h.breath) * k;
        h.foot += (to_.foot - h.foot) * k;
        h.bend += (to_.bend - h.bend) * k;
        express_ += (expressTo_ - express_) * k;
        engine_.meterPatch = editPatch_;
        engine_.render(bufL_, bufR_);
        conv_.process(bufL_, bufR_, TICK, engine_.s.conv, sr_);
        lowpass_.process(bufL_, bufR_, TICK, cut_, res_, sr_);
        const float vol = volume_ * express_;
        fxs_.volume = vol;
        fx_.process(bufL_, bufR_, TICK, fxs_);
        float top = 0;
        for (int i = 0; i < TICK; ++i) top = std::max(top, std::fabs(bufL_[i]) + std::fabs(bufR_[i]));
        if (!(top < 1e4f))                            // never let a broken number out
        {
            engine_.reset(); fx_.clear(); conv_.clear(); lowpass_.clear();
            for (int i = 0; i < TICK; ++i) bufL_[i] = bufR_[i] = 0;
        }
        silent_ = engine_.any() || top > 1e-5f ? 0 : silent_ + TICK;
    }
    void startClean(float rate)
    {
        sr_ = rate;
        engine_.start(rate);
        fx_.sr = rate; fx_.clear(); conv_.clear(); lowpass_.clear();
        to_ = Hands(); engine_.hands = Hands();
        breathCc_ = pressure_ = 0; express_ = expressTo_ = 1;
        quiet_ = (int)(2.0f * rate); liveClock_ = 0; heldKey_ = -1;
        for (int& m : meterShown_) m = -1;
        bufPos_ = TICK; silent_ = 1 << 28; stale_ = true;
    }
    void lamps(int n)
    {
        if (quiet_ > 0) { quiet_ -= n; return; }
        liveClock_ += n;
        if (liveClock_ < (int)(0.1f * sr_)) return;
        liveClock_ = 0;
        const bool any = engine_.any();
        for (int o = 0; o < 4; ++o)
        {
            const int f = any ? clampi(whole(engine_.meter[o] * 12), 0, 12) : 0;
            if (f == meterShown_[o]) continue;
            meterShown_[o] = f;
            set(kMeter + o, (float)f / 12.0f);
            notifyHostParameterChanged(kMeter + o);
        }
    }

    // ----- the Banks folder (worker) ----------------------------------------------------------------------------------
    void findBanks(const std::string& dir, int depth, std::vector<std::string>& out)
    {
        DIR* d = opendir(dir.c_str());
        if (!d) return;
        std::vector<std::string> files, dirs;
        while (dirent* e = readdir(d))
        {
            const std::string n = e->d_name;
            if (n.empty() || n[0] == '.') continue;
            if (brAccepts(n)) files.push_back(dir + "/" + n);
            else if (e->d_type != DT_REG && depth > 0) dirs.push_back(dir + "/" + n);
            if (files.size() + dirs.size() > 2000) break;
        }
        closedir(d);
        std::sort(files.begin(), files.end());
        std::sort(dirs.begin(), dirs.end());
        std::unique_ptr<Bank> b(new Bank());
        for (const std::string& f : files)            // only files Quartz can play get a place on the knob
            if ((int)out.size() < kMaxBanks && readBank(readFile(f), *b, nullptr)) out.push_back(f);
        for (const std::string& q : dirs) if ((int)out.size() < kMaxBanks) findBanks(q, depth - 1, out);
    }
    void lookForBanks()
    {
        std::vector<std::string> found, names;
        if (!plugin_.empty()) for (const char* sub : {"/Content/Banks", "/Banks"}) findBanks(plugin_ + sub, 3, found);
        for (const std::string& f : found)
        {
            const std::string n = f.substr(f.find_last_of('/') + 1);
            names.push_back(n.substr(0, n.find_last_of('.')));
        }
        bankFiles_.swap(found);
        { std::lock_guard<std::mutex> lk(txt_); bankNames_.swap(names); }
        if (at(kBank) > 0) mark(kBank);               // its text may be another now
    }
    int placeOf(const std::string& path) const
    {
        for (size_t i = 0; i < bankFiles_.size(); ++i) if (bankFiles_[i] == path) return (int)i + 1;
        return 0;
    }

    // ----- worker -----------------------------------------------------------------------------------------------------
    static bool brAccepts(const std::string& n)
    {
        auto ends = [&](const char* suf) {
            const size_t l = std::strlen(suf);
            if (n.size() < l) return false;
            for (size_t i = 0; i < l; ++i) { char c = n[n.size() - l + i]; if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a'); if (c != suf[i]) return false; }
            return true;
        };
        return ends(".syx") || ends(".sysex");
    }
    void brTexts()
    {
        std::lock_guard<std::mutex> lk(txt_);
        for (int r = 0; r < gcb::kRows; ++r) brText_[r] = browser_.row(r);
        brText_[gcb::kRows] = browser_.where();
    }
    bool openFile(const std::string& path, bool quietly)
    {
        std::unique_ptr<Bank> b(new Bank());
        const char* why = "Cannot read this file";
        if (!readBank(readFile(path), *b, &why)) { browser_.say(why); return false; }
        { std::lock_guard<std::mutex> lk(txt_); bankPath_ = path; }
        browser_.say(std::string("32 voices: ") + b->name[0]);
        if (quietly) silentBank_.store(true);
        delete pending_.exchange(b.release(), std::memory_order_acq_rel);
        return true;
    }
    void workerRound()
    {
        delete retired_.exchange(nullptr, std::memory_order_acq_rel);
        bool changed = false;
        if (look_.exchange(false)) lookForBanks();
        if (restore_.exchange(false))                 // a project names a bank: read it again, keep the project's sound
        {
            std::string path;
            { std::lock_guard<std::mutex> lk(txt_); path = wanted_; }
            if (!path.empty()) { bankAt_.store(openFile(path, true) ? placeOf(path) : 0); changed = true; }
        }
        const unsigned cmd = brCmd_.exchange(0, std::memory_order_acq_rel);
        if (cmd != 0)
        {
            const std::string path = browser_.run(cmd);
            if (!path.empty() && openFile(path, false)) bankAt_.store(placeOf(path));
            changed = true;
        }
        const int want = wantBank_.exchange(0, std::memory_order_acq_rel);
        if (want > 0 && want <= (int)bankFiles_.size()) { openFile(bankFiles_[(size_t)(want - 1)], false); changed = true; }
        if (changed) { brTexts(); brNew_.store(true, std::memory_order_release); }
        lcdRound();
    }
    void workerLoop()
    {
#if defined(__linux__)
        setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
        std::unique_lock<std::mutex> lk(wakeMutex_);
        while (!stop_.load())
        {
            lk.unlock();
            if (!picking_.load(std::memory_order_acquire)) workerRound();
            lk.lock();
            wake_.wait_for(lk, std::chrono::milliseconds(40), [this] { return stop_.load(); });
        }
    }

public:
    Quartz() : mpc::Plugin(makeInfo())
    {
        for (auto& d : dirty_) d.store(false);
        plugin_ = mpc::detail::computePluginFolder();   // (not mpc::pluginFolder(): its static crashes on unload)
        std::vector<float> base;
        for (int i = 0; i < kCount; ++i)
        {
            mpc::Param d = descriptor(i);
            if (i >= kSound || i == kmodel || i == kepatch || i == keop || i == kkmut || i == kkback) d.automatable = false;
            if (i >= kQuick && i < kCurve && kQuickField[(i - kQuick) % kQuickN] != p_on) d.automatable = true;      // the EDITOR page's Q-Links
            if (i == kBank) d.automatable = true;     // so hosts without this skin list it, like Voice
            addParam(d);
            base.push_back(d.def);
        }
        for (const Program& f : kPrograms)
        {
            std::vector<float> v = base;
            for (int j = 0; j < f.count; ++j) v[(size_t)f.set[j].id] = f.set[j].v;
            for (int k = 0; k < kEditN; ++k) v[(size_t)(kEdit + k)] = v[(size_t)real(k, 0, 0)];
            for (int k = 0; k < 4 * kQuickN; ++k) v[(size_t)(kQuick + k)] = v[(size_t)quickReal(k, 0)];
            addProgram(f.name, gclev::level(f.name, v));
        }
        namesOf(0);
        for (int j = 0; j < kSound; ++j) set(j, programValue(0, j));
        seedEdit();
        for (int o = 0; o < 4; ++o) drawCurve();
        lcdRound();
        showLcd();
        for (auto& d : dirty_) d.store(false);
        nDirty_.store(0);
        brTexts();
    }
    ~Quartz() override
    {
        stopWorker();
        delete pending_.exchange(nullptr);
        delete retired_.exchange(nullptr);
        delete bank_;
    }
    void startWorker() { if (!worker_.joinable()) worker_ = std::thread([this] { workerLoop(); }); }
    void stopWorker()
    {
        { std::lock_guard<std::mutex> lk(wakeMutex_); stop_.store(true); }
        wake_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    static float programValue(int program, int j)
    {
        if (j >= kEdit && j < kPatch) j = real(j - kEdit, 0, 0);
        const Program& f = kPrograms[program];
        for (int k = 0; k < f.count; ++k) if (f.set[k].id == j) return f.set[k].v;
        return kDesc[j].def;
    }
    // the probe runs without the worker: one of its rounds now, an end to the quiet after a load
    void testWorker() { workerRound(); }
    bool testOpen(const std::string& path) { const bool ok = openFile(path, false); brTexts(); return ok; }
    void testAwake() { quiet_ = 0; }
    void testBanks(const std::string& folder) { plugin_ = folder; look_.store(true); }
    std::string testName(int c) const { return chName_[c].get(); }
    Engine& testEngine() { return engine_; }

    // ----- a program or a project comes in (the host's thread) --------------------------------------------------------
    void namesOf(int program)
    {
        if (program < 0 || program >= kProgramCount) return;
        chName_[0].set(kPrograms[program].name);
        chName_[1].set(kPrograms[program].second);
    }
    void beforeLoad() { picking_.store(true, std::memory_order_release); }
    void afterLoad(int program)                      // -1: a project
    {
        if (program >= 0) namesOf(program);
        set(kkmut, 0.0f); set(kkback, 0.0f);
        for (int k = 0; k < gcb::kKeys; ++k) set(kBrKey + k, 0.0f);
        lastVoice_ = at(kvoice); lastBank_ = at(kBank);
        editPatch_ = clampi(at(kepatch), 0, 1); editOp_ = clampi(at(keop), 0, 3);
        for (int k = 0; k < kEditN; ++k) { const float v = get(real(k, editPatch_, editOp_)); set(kEdit + k, v); lastE_[k] = lastR_[k] = v; }
        for (int k = 0; k < 4 * kQuickN; ++k) { const float v = get(quickReal(k, editPatch_)); set(kQuick + k, v); lastQ_[k] = lastQR_[k] = v; }
        haveUndo_ = false;
        for (int& c : curveOf_) c = -1;                                // the pictures were wiped with the rest: draw them again
        lcdShown_[0] = lcdShown_[1] = 0;
        flip(kName); flip(kName + 1); flip(kName + 2);
        picking_.store(false, std::memory_order_release);
    }
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        out.assign(4 + 2 * 16, 0);
        std::memcpy(out.data(), "QZ01", 4);
        for (int c = 0; c < 2; ++c) { const std::string s = chName_[c].get(); std::memcpy(&out[(size_t)(4 + 16 * c)], s.c_str(), std::min<size_t>(15, s.size())); }
        std::lock_guard<std::mutex> lk(txt_);
        out.insert(out.end(), bankPath_.begin(), bankPath_.end());
    }
    void loadExtraState(const uint8_t* d, size_t size) override
    {
        if (size < 36 || size > 4096 || std::memcmp(d, "QZ01", 4) != 0) return;
        for (int c = 0; c < 2; ++c) { char s[17] = {0}; std::memcpy(s, d + 4 + 16 * c, 15); chName_[c].set(s); }
        if (size > 36)
        {
            { std::lock_guard<std::mutex> lk(txt_); wanted_.assign((const char*)d + 36, size - 36); }
            restore_.store(true);
        }
    }

    bool formatValue(int i, float v, std::string& out) override
    {
        char b[40];
        const int n = whole(v);
        auto say = [&](const char* f, double x) { std::snprintf(b, sizeof b, f, x); out = b; return true; };
        auto text = [&](const char* t) { out = t; return true; };
        auto signedN = [&](const char* unit) { if (n == 0) std::snprintf(b, sizeof b, "0%s", unit); else std::snprintf(b, sizeof b, "%+d%s", n, unit); out = b; return true; };
        if (i >= kBrTxt && i <= kBrTxt + gcb::kRows) { std::lock_guard<std::mutex> lk(txt_); out = brText_[i - kBrTxt]; return true; }
        if (i == kName) { out = chName_[0].get(); return true; }
        if (i == kName + 1) { out = chName_[1].get(); return true; }
        if (i == kName + 2) { out = chName_[clampi(at(kepatch), 0, 1)].get(); return true; }
        if (i >= kMeter && i < kName) { out.clear(); return true; }
        if (i == kBank)
        {
            if (n <= 0) return text("None");
            std::lock_guard<std::mutex> lk(txt_);
            out = n <= (int)bankNames_.size() ? bankNames_[(size_t)(n - 1)] : "--";
            if (out.size() > 14) out.resize(14);
            return true;
        }
        if (i >= kCurve) { out.clear(); return true; }
        if (i >= kQuick) return formatValue(quickReal(i - kQuick, clampi(at(kepatch), 0, 1)), v, out);
        // a patch setting, seen through the edit set or directly
        int k = -1, base = 0;
        if (i >= kEdit && i < kPatch) { k = i - kEdit; base = kEdit; }
        else if (i >= kPatch && i < kSound) { base = kPatch + (i - kPatch) / kPerPatch * kPerPatch; k = i - base; }
        if (k >= 0 && k < kCommon)
        {
            switch (k)
            {
                case c_alg: return say("%.0f", n);
                case c_fb: return n ? say("%.0f", n) : text("Off");
                case c_lspeed: { const double f = lfoHz(n); return say(f < 1 ? "%.3f Hz" : f < 10 ? "%.2f Hz" : "%.1f Hz", f); }
                case c_ldelay: return n ? say("%.2f s", lfoDelaySec(n)) : text("Off");
                case c_trans: return signedN(" st");
                case c_bcpb: return signedN("");
                case c_ptime: { if (!n) return text("Off"); const double s = portaSec3Oct(n); return say(s < 1 ? "%.2f s" : "%.1f s", s); }
                case c_bendr: return n ? say("%.0f st", n) : text("Off");
                case c_pl1: case c_pl2: case c_pl3: { const double o = pegOct(n); return n == 50 ? text("0") : std::fabs(o) < 1 ? say("%+.1f st", o * 12) : say("%+.2f oct", o); }
                default: return false;
            }
        }
        if (k >= kCommon)
        {
            const int q = (k - kCommon) % kOpN, op = i - q;
            const bool compact = at(kmodel) != 0;
            switch (q)
            {
                case p_fixed: return text(n && !compact ? "Fixed" : "Ratio");
                case p_coarse:
                    if (at(op + p_fixed) && !compact) return say("%.0f Hz", fixedHz(n, at(op + p_fine), at(op + p_range)));
                    return say("%.2f", ratios().val[clampi(n, 0, 63)]);
                case p_fine:
                    if (at(op + p_fixed) && !compact) return say("%.0f Hz", fixedHz(at(op + p_coarse), n, at(op + p_range)));
                    return say("%.2f x", ratioOf(at(op + p_coarse), compact ? 0 : n));
                case p_range: { const int top = 255 << clampi(n, 0, 7); return top < 1000 ? say("%.0f Hz", top) : say("%.1f kHz", top / 1000.0); }
                case p_det: return signedN("");
                case p_d1l: return n == 0 ? text("Silent") : n == 15 ? text("0 dB") : say("-%.0f dB", (15 - n) * 3);
                case p_d2r: return n ? say("%.0f", n) : text("Hold");
                case p_wave: return compact ? text("W1") : say("W%.0f", n + 1);
                default: return false;
            }
        }
        switch (i)
        {
            case kvolume: if (v <= -39.95f) return text("Off"); return say("%.1f dB", v);
            case ksplit: { static const char* const nm[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}; std::snprintf(b, sizeof b, "%s%d", nm[n % 12], n / 12 - 2); out = b; return true; }
            case kdetune: return signedN(" ct");
            case kshift: case kepitch: return signedN(" st");
            case kch1: case kch2: case kch3: return n ? signedN(" st") : text("None");
            case kbalance: return n == 0 ? text("Even") : say(n < 0 ? "A %.0f" : "B %.0f", std::abs(n));
            case kpana: case kpanb: return n == 0 ? text("Centre") : say(n < 0 ? "L %.0f" : "R %.0f", std::abs(n));
            case kbright: case kmatk: case kmdec: case kmrel: return signedN("");
            case ketime: return say("%.0f ms", v);
            case kcut: return v >= 17990 ? text("Open") : v < 999.5f ? say("%.0f Hz", v) : say("%.1f kHz", v * 0.001);
            case kchrate: return say("%.2f Hz", v);
            case kvoice: return n <= 0 ? text("--") : say("%.0f", n);
            case kres: case kchorus: case kchdepth: case kwidth: case kdmix: case kdfb: case kdtone: case krmix: case krsize: case krdamp: case kamount:
                return say("%.0f %%", v);
            default: return false;
        }
    }

    void prepare(double, int) override { reset(); }
    void reset() override { clear_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        if (ctx.numOutputs < 1 || ctx.numFrames <= 0) return;
        mpc::ScopedDenormalsOff noDenormals;
        const float rate = ctx.sampleRate >= 16000.0 && ctx.sampleRate <= 192000.0 ? (float)ctx.sampleRate : 44100.0f;
        if (clear_.exchange(false, std::memory_order_acq_rel) || sr_ != rate) startClean(rate);
        hands();
        report();
        bool moved = stale_;
        int turned = 0, last = -1;
        for (int i = 0; i < kSound; ++i)
        {
            if (i >= kEdit && i < kPatch) continue;
            const float x = get(i);
            const float y = std::isfinite(x) ? clampf(x, kDesc[i].lo, kDesc[i].hi) : kDesc[i].def;
            if (y != p_[i]) { p_[i] = y; moved = true; ++turned; last = i; }
        }
        if (turned == 1 && !stale_ && quiet_ <= 0 && (last >= kPatch || kLcdGlobal[last] != nullptr)) touched_.store(last, std::memory_order_release);
        const float hostBpm = (float)ctx.transport.bpm, bpm = ctx.transport.tempoValid && hostBpm >= 20 && hostBpm <= 400 ? hostBpm : 120.0f;
        if (moved || bpm != bpm_) { derive(p_, bpm); bpm_ = bpm; stale_ = false; }
        int ev = 0;
        for (int done = 0; done < ctx.numFrames;)
        {
            if (bufPos_ >= TICK)
            {
                while (ev < ctx.numMidiEvents && ctx.midi[ev].sampleOffset <= done) handleMidi(ctx.midi[ev++]);
                if (silent_ < (int)(6.0f * sr_)) makeTick();
                else for (int i = 0; i < TICK; ++i) bufL_[i] = bufR_[i] = 0;
                bufPos_ = 0;
            }
            const int n = std::min(TICK - bufPos_, ctx.numFrames - done);
            for (int i = 0; i < n; ++i)
            {
                ctx.outputs[0][done + i] = bufL_[bufPos_ + i];
                if (ctx.numOutputs > 1) ctx.outputs[1][done + i] = bufR_[bufPos_ + i];
            }
            bufPos_ += n; done += n;
        }
        while (ev < ctx.numMidiEvents) handleMidi(ctx.midi[ev++]);
        lamps(ctx.numFrames);
    }
};

// The entry: GC_PLUGIN_ENTRY's, plus the worker (started once the object is completely built, stopped on effClose before it is
// deleted) and a guard round a program pick or a project load, so the edit set and the Voice knob never act on half of one.
#if !defined(QUARTZ_PROBE)
namespace {
VstIntPtr qzDispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    Quartz* p = e != nullptr && e->object != nullptr ? static_cast<Quartz*>(static_cast<mpc::Plugin*>(e->object)) : nullptr;
    if (p != nullptr && opcode == effClose) p->stopWorker();
    const bool load = p != nullptr && (opcode == effSetProgram || opcode == effSetChunk);
    if (load) p->beforeLoad();
    const VstIntPtr r = gc::PresetReporting<Quartz>::dispatcher(e, opcode, index, value, ptr, opt);
    if (load) p->afterLoad(opcode == effSetProgram ? (int)value : -1);
    return r;
}
}  // namespace

extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    AEffect* e = gc::PresetReporting<Quartz>::create(host);
    if (e == nullptr) return nullptr;
    e->dispatcher = &qzDispatcher;
    if (e->object != nullptr) static_cast<Quartz*>(static_cast<mpc::Plugin*>(e->object))->startWorker();
    return e;
}
#if defined(__APPLE__)
extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) { return VSTPluginMain(host); }
#endif
#endif
