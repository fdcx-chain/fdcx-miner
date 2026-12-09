/*
    FdcxUtil.h - self-contained FDCX header serialization / hashing helpers.
    Part of fdcx-miner (GPL-3.0), Copyright (c) 2026 FearDC Team.

    Shared by the solo getblocktemplate client and the stratum client:
    hex, base64, SHA-256 (for coinbase txid / merkle roots), little-endian
    serialization, BIP34 script-num, the stratum per-word byte flip, and the
    difficulty->256-bit-target conversion (returned big-endian to match the
    miner's boundary compare).
*/
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace fdcxutil
{
inline std::string toHexStr(const uint8_t* b, size_t n)
{
    static const char* k_hex = "0123456789abcdef";
    std::string s(n * 2, '0');
    for (size_t i = 0; i < n; i++)
    {
        s[2 * i] = k_hex[b[i] >> 4];
        s[2 * i + 1] = k_hex[b[i] & 15];
    }
    return s;
}

inline std::vector<uint8_t> fromHexStr(const std::string& s)
{
    auto hv = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return 0;
    };
    std::vector<uint8_t> v;
    for (size_t i = 0; i + 1 < s.size(); i += 2)
        v.push_back((uint8_t)((hv(s[i]) << 4) | hv(s[i + 1])));
    return v;
}

inline std::string base64(const std::string& in)
{
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, bits = -6;
    for (unsigned char c : in)
    {
        val = (val << 8) + c;
        bits += 8;
        while (bits >= 0)
        {
            out.push_back(t[(val >> bits) & 0x3F]);
            bits -= 6;
        }
    }
    if (bits > -6)
        out.push_back(t[((val << 8) >> (bits + 8)) & 0x3F]);
    while (out.size() % 4)
        out.push_back('=');
    return out;
}

// SHA-256 (self-contained; for coinbase txid / merkle root).
struct SHA256
{
    uint32_t s[8];
    uint64_t len;
    uint8_t buf[64];
    size_t bl;
    static uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void init()
    {
        s[0] = 0x6a09e667; s[1] = 0xbb67ae85; s[2] = 0x3c6ef372; s[3] = 0xa54ff53a;
        s[4] = 0x510e527f; s[5] = 0x9b05688c; s[6] = 0x1f83d9ab; s[7] = 0x5be0cd19;
        len = 0; bl = 0;
    }
    void block(const uint8_t* p)
    {
        static const uint32_t K[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
            0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
            0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
            0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
            0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
            0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
            0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
            0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
            0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; i++)
            w[i] = (p[4 * i] << 24) | (p[4 * i + 1] << 16) | (p[4 * i + 2] << 8) | p[4 * i + 3];
        for (int i = 16; i < 64; i++)
        {
            uint32_t a = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t b = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + a + w[i - 7] + b;
        }
        uint32_t a = s[0], b = s[1], c = s[2], d = s[3], e = s[4], f = s[5], g = s[6], h = s[7];
        for (int i = 0; i < 64; i++)
        {
            uint32_t S1 = ror(e, 6) ^ ror(e, 11) ^ ror(e, 25), ch = (e & f) ^ ((~e) & g),
                     t1 = h + S1 + ch + K[i] + w[i];
            uint32_t S0 = ror(a, 2) ^ ror(a, 13) ^ ror(a, 22), mj = (a & b) ^ (a & c) ^ (b & c),
                     t2 = S0 + mj;
            h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        s[0] += a; s[1] += b; s[2] += c; s[3] += d; s[4] += e; s[5] += f; s[6] += g; s[7] += h;
    }
    void update(const uint8_t* p, size_t n)
    {
        len += n;
        while (n)
        {
            size_t k = 64 - bl;
            if (k > n)
                k = n;
            memcpy(buf + bl, p, k);
            bl += k; p += k; n -= k;
            if (bl == 64) { block(buf); bl = 0; }
        }
    }
    void fin(uint8_t out[32])
    {
        uint64_t bits = len * 8;
        uint8_t pad = 0x80;
        update(&pad, 1);
        uint8_t z = 0;
        while (bl != 56)
            update(&z, 1);
        uint8_t L[8];
        for (int i = 0; i < 8; i++)
            L[i] = (bits >> (56 - 8 * i)) & 0xff;
        update(L, 8);
        for (int i = 0; i < 8; i++)
        {
            out[4 * i] = s[i] >> 24; out[4 * i + 1] = s[i] >> 16;
            out[4 * i + 2] = s[i] >> 8; out[4 * i + 3] = s[i];
        }
    }
};

inline void sha256(const uint8_t* p, size_t n, uint8_t out[32])
{
    SHA256 a; a.init(); a.update(p, n); a.fin(out);
}

inline void dsha256(const uint8_t* p, size_t n, uint8_t out[32])
{
    uint8_t t[32];
    SHA256 a; a.init(); a.update(p, n); a.fin(t);
    SHA256 b; b.init(); b.update(t, 32); b.fin(out);
}

inline void putU32LE(std::vector<uint8_t>& v, uint32_t x)
{
    v.push_back(x); v.push_back(x >> 8); v.push_back(x >> 16); v.push_back(x >> 24);
}
inline void putI64LE(std::vector<uint8_t>& v, int64_t x)
{
    for (int i = 0; i < 8; i++)
        v.push_back((x >> (8 * i)) & 0xff);
}
inline void putVarint(std::vector<uint8_t>& v, uint64_t x)
{
    if (x < 0xfd)
        v.push_back((uint8_t)x);
    else if (x <= 0xffff) { v.push_back(0xfd); v.push_back(x); v.push_back(x >> 8); }
    else if (x <= 0xffffffff) { v.push_back(0xfe); putU32LE(v, (uint32_t)x); }
    else { v.push_back(0xff); for (int i = 0; i < 8; i++) v.push_back((x >> (8 * i)) & 0xff); }
}

// BIP34 block height push for the coinbase scriptSig, exactly as the node writes it
// (CScript() << height): OP_0 for 0, OP_1..OP_16 for 1-16, else length + minimal
// little-endian CScriptNum. BIP34 is active from block 1 on every FDCX network.
inline std::vector<uint8_t> encodeBip34Height(int64_t h)
{
    if (h == 0)
        return {0x00};
    if (h >= 1 && h <= 16)
        return {(uint8_t)(0x50 + h)};

    std::vector<uint8_t> r;
    uint64_t a = (uint64_t)h;
    while (a) { r.push_back(a & 0xff); a >>= 8; }
    if (r.back() & 0x80)
        r.push_back(0x00);
    r.insert(r.begin(), (uint8_t)r.size());
    return r;
}

// Per-32-bit-word byte reversal over 32 bytes. Bitcoin stratum sends prevhash as
// flip32(serialized-header prevhash); flip32 is its own inverse, so applying it to
// the notify field yields the serialized-header (internal little-endian) prevhash.
inline void flip32(uint8_t* dst, const uint8_t* src)
{
    for (int w = 0; w < 8; w++)
    {
        dst[w * 4 + 0] = src[w * 4 + 3];
        dst[w * 4 + 1] = src[w * 4 + 2];
        dst[w * 4 + 2] = src[w * 4 + 1];
        dst[w * 4 + 3] = src[w * 4 + 0];
    }
}

// Convert a stratum difficulty to a 256-bit target, big-endian (MSB first) to match
// the miner's boundary (h256, compared value <= boundary). Mirrors ckpool
// target_from_diff() (which builds it little-endian), then reverses the bytes.
inline std::array<uint8_t, 32> boundaryFromDiff(double diff)
{
    static const double truediffone =
        26959535291011309493156476344723991336010898738574164086137773096960.0;
    static const double bits192 = 6277101735386680763835789423207666416102355444464034512896.0;
    static const double bits128 = 340282366920938463463374607431768211456.0;
    static const double bits64 = 18446744073709551616.0;

    std::array<uint8_t, 32> be;
    if (diff <= 0.0)
    {
        be.fill(0xff);
        return be;
    }

    uint8_t le[32] = {0};
    auto putLE64 = [&](int off, uint64_t h) {
        for (int i = 0; i < 8; i++)
            le[off + i] = (uint8_t)(h >> (8 * i));
    };

    double d64 = truediffone / diff, dcut64;
    uint64_t h64;
    dcut64 = d64 / bits192; h64 = (uint64_t)dcut64; putLE64(24, h64); d64 -= (double)h64 * bits192;
    dcut64 = d64 / bits128; h64 = (uint64_t)dcut64; putLE64(16, h64); d64 -= (double)h64 * bits128;
    dcut64 = d64 / bits64;  h64 = (uint64_t)dcut64; putLE64(8, h64);  d64 -= (double)h64 * bits64;
    h64 = (uint64_t)d64; putLE64(0, h64);

    for (int i = 0; i < 32; i++)
        be[i] = le[31 - i];
    return be;
}
}  // namespace fdcxutil
