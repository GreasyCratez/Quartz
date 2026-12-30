// qz_syx.h - 32-voice four-operator bank files (.syx): F0 43 0n 04 20 00, 4096 bytes (32 voices of 128), checksum, F7.
// The packed layout is the one printed in the instrument's owner's manual (our own reader). Everything is checked: header,
// length, every data byte below 0x80, checksum, end byte and the range of every field. A file that fails changes nothing.
// Some printings of the manual give the byte count as 10 00; 32 x 128 = 4096 is 20 00 in 7-bit form, both are accepted
// when the real length and checksum are right. Worker thread only (allocates, does I/O). No maker's voice is shipped.
// SPDX-License-Identifier: MIT, Copyright (c) 2026 GreasyCratez
#pragma once
#include "qz_params.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace qz {

struct Bank { float v[32][kPerPatch]; char name[32][11]; };

// the 128 bytes of one voice into a patch's settings; false: a field is out of range
inline bool readVoice(const uint8_t* b, float* v, char* name) {
    for (int j = 0; j < kPerPatch; j++) v[j] = kDesc[kPatch + j].def;
    bool ok = true;
    auto put = [&](int j, int x, int lo, int hi) { if (x < lo || x > hi) ok = false; else v[j] = float(x); };
    static const int order[4] = {3, 1, 2, 0};                     // the file holds operator 4, 2, 3, 1
    for (int k = 0; k < 4; k++) {
        const uint8_t* q = b + 10 * k;
        const int o = order[k], at = kCommon + o * kOpN;
        put(at + p_ar, q[0], 0, 31); put(at + p_d1r, q[1], 0, 31); put(at + p_d2r, q[2], 0, 31);
        if (q[3] > 15) ok = false;
        v[at + p_rr] = float(q[3] == 0 ? 1 : q[3] > 15 ? 15 : q[3]);        // the compact instruments allow 0
        put(at + p_d1l, q[4], 0, 15); put(at + p_ls, q[5], 0, 99);
        put(at + p_ame, q[6] >> 6 & 1, 0, 1); put(at + p_ebs, q[6] >> 3 & 7, 0, 7); put(at + p_vel, q[6] & 7, 0, 7);
        put(at + p_out, q[7], 0, 99); put(at + p_coarse, q[8], 0, 63);
        put(at + p_rs, q[9] >> 3 & 3, 0, 3); put(at + p_det, (q[9] & 7) - 3, -3, 3);
        const uint8_t* a = b + 73 + 2 * k;                          // the additional bytes, same operator order
        put(at + p_shift, a[0] >> 4 & 3, 0, 3); put(at + p_fixed, a[0] >> 3 & 1, 0, 1); put(at + p_range, a[0] & 7, 0, 7);
        put(at + p_wave, a[1] >> 4 & 7, 0, 7); put(at + p_fine, a[1] & 15, 0, 15);
        v[at + p_on] = 1;
    }
    put(c_lsync, b[40] >> 6 & 1, 0, 1); put(c_fb, b[40] >> 3 & 7, 0, 7); v[c_alg] = float((b[40] & 7) + 1);
    put(c_lspeed, b[41], 0, 99); put(c_ldelay, b[42], 0, 99); put(c_pmd, b[43], 0, 99); put(c_amd, b[44], 0, 99);
    put(c_pms, b[45] >> 4 & 7, 0, 7); put(c_ams, b[45] >> 2 & 3, 0, 3); put(c_lwave, b[45] & 3, 0, 3);
    put(c_trans, b[46] - 24, -24, 24); put(c_bendr, b[47], 0, 12);
    put(c_mono, b[48] >> 3 & 1, 0, 1); put(c_pmode, b[48] & 1, 0, 1);
    put(c_ptime, b[49], 0, 99); put(c_fcv, b[50], 0, 99); put(c_mwp, b[51], 0, 99); put(c_mwa, b[52], 0, 99);
    put(c_bcp, b[53], 0, 99); put(c_bca, b[54], 0, 99); put(c_bcpb, b[55] - 50, -50, 49); put(c_bceg, b[56], 0, 99);
    for (int i = 0; i < 3; i++) { put(c_pr1 + i, b[67 + i], 0, 99); put(c_pl1 + i, b[70 + i], 0, 99); }
    put(c_rev, b[81] & 7, 0, 7); put(c_fcp, b[82], 0, 99); put(c_fca, b[83], 0, 99);
    // a bank from the compact instruments has no pitch envelope data on some units: all zero means none
    bool nopeg = true;
    for (int i = 67; i < 73; i++) nopeg = nopeg && b[i] == 0;
    if (nopeg) for (int i = 0; i < 3; i++) { v[c_pr1 + i] = 99; v[c_pl1 + i] = 50; }
    int n = 0;
    for (; n < 10; n++) { const char c = char(b[57 + n]); name[n] = c >= 32 && c < 127 ? c : ' '; }
    while (n > 0 && name[n - 1] == ' ') n--;
    name[n] = 0;
    if (n == 0) std::snprintf(name, 11, "(no name)");
    return ok;
}

// The first whole, sound bank in the file. why: what to tell the player when there is none.
inline bool readBank(const std::vector<uint8_t>& f, Bank& out, const char** why) {
    const char* said = "No 4-op bank in this file";
    for (size_t i = 0; i + 6 <= f.size(); i++) {
        if (f[i] != 0xF0 || f[i + 1] != 0x43 || (f[i + 2] & 0xF0) != 0 || f[i + 3] != 0x04) continue;
        if (!((f[i + 4] == 0x20 || f[i + 4] == 0x10) && f[i + 5] == 0x00)) { said = "Wrong size in the header"; continue; }
        if (i + 6 + 4096 + 2 > f.size()) { said = "The file is cut short"; continue; }
        const uint8_t* d = &f[i + 6];
        unsigned sum = 0;
        bool high = false;
        for (int k = 0; k < 4096; k++) { sum += d[k]; high = high || (d[k] & 0x80); }
        if (high) { said = "Damaged: bad data byte"; continue; }
        if (((0u - sum) & 0x7F) != d[4096]) { said = "Damaged: checksum is wrong"; continue; }
        if (d[4097] != 0xF7) { said = "Damaged: no end byte"; continue; }
        bool ok = true;
        for (int n = 0; n < 32; n++) ok = readVoice(d + 128 * n, out.v[n], out.name[n]) && ok;
        if (!ok) { said = "A value is out of range"; continue; }
        return true;
    }
    if (why) *why = said;
    return false;
}

inline std::vector<uint8_t> readFile(const std::string& path) {
    std::vector<uint8_t> d;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
        d.resize(1 << 18);
        d.resize(std::fread(d.data(), 1, d.size(), f));
        std::fclose(f);
    }
    return d;
}
} // namespace qz
