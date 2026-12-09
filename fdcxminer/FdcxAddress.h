/*
    FdcxAddress.h - decode an FDCX address to a scriptPubKey (for --wallet).
    Part of fdcx-miner (GPL-3.0), Copyright (c) 2026 FearDC Team.

    Supports base58check (P2PKH / P2SH) and bech32/bech32m (segwit v0..v16).
    Network-agnostic: accepts mainnet, testnet and regtest prefixes/HRPs, since the
    resulting scriptPubKey bytes are the same regardless of network.
*/
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace fdcxaddr
{
// ---- SHA-256 (single-shot) for base58check ----
struct Sha256
{
    uint32_t s[8];
    static uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    static void hash(const uint8_t* data, size_t len, uint8_t out[32])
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
        uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                         0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
        std::vector<uint8_t> m(data, data + len);
        uint64_t bits = (uint64_t)len * 8;
        m.push_back(0x80);
        while (m.size() % 64 != 56)
            m.push_back(0);
        for (int i = 7; i >= 0; i--)
            m.push_back((bits >> (8 * i)) & 0xff);
        for (size_t off = 0; off < m.size(); off += 64)
        {
            const uint8_t* p = m.data() + off;
            uint32_t w[64];
            for (int i = 0; i < 16; i++)
                w[i] = (p[4 * i] << 24) | (p[4 * i + 1] << 16) | (p[4 * i + 2] << 8) | p[4 * i + 3];
            for (int i = 16; i < 64; i++)
            {
                uint32_t a = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
                uint32_t b = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
                w[i] = w[i - 16] + a + w[i - 7] + b;
            }
            uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
            for (int i = 0; i < 64; i++)
            {
                uint32_t S1 = ror(e, 6) ^ ror(e, 11) ^ ror(e, 25), ch = (e & f) ^ ((~e) & g),
                         t1 = hh + S1 + ch + K[i] + w[i];
                uint32_t S0 = ror(a, 2) ^ ror(a, 13) ^ ror(a, 22), mj = (a & b) ^ (a & c) ^ (b & c),
                         t2 = S0 + mj;
                hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
            }
            h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
        }
        for (int i = 0; i < 8; i++)
        {
            out[4 * i] = h[i] >> 24; out[4 * i + 1] = h[i] >> 16;
            out[4 * i + 2] = h[i] >> 8; out[4 * i + 3] = h[i];
        }
    }
};

inline void sha256d(const uint8_t* p, size_t n, uint8_t out[32])
{
    uint8_t t[32];
    Sha256::hash(p, n, t);
    Sha256::hash(t, 32, out);
}

// ---- base58check ----
inline bool base58Decode(const std::string& s, std::vector<uint8_t>& out)
{
    static const char* B58 = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
    std::vector<uint8_t> b256;
    for (char ch : s)
    {
        const char* p = strchr(B58, ch);
        if (!p || ch == 0)
            return false;
        int carry = (int)(p - B58);
        for (size_t i = 0; i < b256.size(); i++)
        {
            carry += b256[i] * 58;
            b256[i] = carry & 0xff;
            carry >>= 8;
        }
        while (carry)
        {
            b256.push_back(carry & 0xff);
            carry >>= 8;
        }
    }
    for (char ch : s)
    {
        if (ch == '1')
            b256.push_back(0);
        else
            break;
    }
    out.assign(b256.rbegin(), b256.rend());
    return true;
}

// ---- bech32 / bech32m ----
inline uint32_t bech32Polymod(const std::vector<uint8_t>& values)
{
    static const uint32_t G[5] = {0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3};
    uint32_t chk = 1;
    for (uint8_t v : values)
    {
        uint8_t top = chk >> 25;
        chk = ((chk & 0x1ffffff) << 5) ^ v;
        for (int i = 0; i < 5; i++)
            if ((top >> i) & 1)
                chk ^= G[i];
    }
    return chk;
}

inline bool bech32Decode(
    const std::string& addr, std::string& hrp, std::vector<uint8_t>& data5, uint32_t& constOut)
{
    static const char* CS = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
    bool lower = false, upper = false;
    for (char c : addr)
    {
        if (c >= 'a' && c <= 'z') lower = true;
        if (c >= 'A' && c <= 'Z') upper = true;
        if (c < 33 || c > 126) return false;
    }
    if (lower && upper)
        return false;
    std::string a = addr;
    for (char& c : a)
        if (c >= 'A' && c <= 'Z') c += 32;
    size_t pos = a.rfind('1');
    if (pos == std::string::npos || pos == 0 || pos + 7 > a.size())
        return false;
    hrp = a.substr(0, pos);
    std::vector<uint8_t> values;
    for (size_t i = pos + 1; i < a.size(); i++)
    {
        const char* p = strchr(CS, a[i]);
        if (!p)
            return false;
        values.push_back((uint8_t)(p - CS));
    }
    std::vector<uint8_t> exp;
    for (char c : hrp) exp.push_back(c >> 5);
    exp.push_back(0);
    for (char c : hrp) exp.push_back(c & 31);
    exp.insert(exp.end(), values.begin(), values.end());
    constOut = bech32Polymod(exp);
    if (constOut != 1 && constOut != 0x2bc830a3)
        return false;
    data5.assign(values.begin(), values.end() - 6);  // strip 6-char checksum
    return true;
}

inline bool convertBits(
    const std::vector<uint8_t>& in, int from, int to, bool pad, std::vector<uint8_t>& out)
{
    uint32_t acc = 0;
    int bits = 0;
    const uint32_t maxv = (1u << to) - 1;
    for (uint8_t v : in)
    {
        if (v >> from)
            return false;
        acc = (acc << from) | v;
        bits += from;
        while (bits >= to)
        {
            bits -= to;
            out.push_back((acc >> bits) & maxv);
        }
    }
    if (pad)
    {
        if (bits)
            out.push_back((acc << (to - bits)) & maxv);
    }
    else if (bits >= from || ((acc << (to - bits)) & maxv))
        return false;
    return true;
}

// Decode an FDCX address to its scriptPubKey. Returns false on any invalid input.
inline bool toScript(const std::string& addr, std::vector<uint8_t>& script)
{
    // --- bech32 segwit ---
    std::string hrp;
    std::vector<uint8_t> data5;
    uint32_t bconst = 0;
    if (bech32Decode(addr, hrp, data5, bconst) &&
        (hrp == "fdcx" || hrp == "tfdcx" || hrp == "rfdcx"))
    {
        if (data5.empty())
            return false;
        int witver = data5[0];
        if (witver > 16)
            return false;
        // BIP350: v0 uses bech32 (const 1), v1+ uses bech32m (const 0x2bc830a3).
        if ((witver == 0 && bconst != 1) || (witver != 0 && bconst != 0x2bc830a3))
            return false;
        std::vector<uint8_t> prog;
        std::vector<uint8_t> rest(data5.begin() + 1, data5.end());
        if (!convertBits(rest, 5, 8, false, prog))
            return false;
        if (prog.size() < 2 || prog.size() > 40)
            return false;
        if (witver == 0 && prog.size() != 20 && prog.size() != 32)
            return false;
        script.clear();
        script.push_back(witver == 0 ? 0x00 : (uint8_t)(0x50 + witver));
        script.push_back((uint8_t)prog.size());
        script.insert(script.end(), prog.begin(), prog.end());
        return true;
    }

    // --- base58check (P2PKH / P2SH) ---
    std::vector<uint8_t> payload;
    if (base58Decode(addr, payload) && payload.size() == 25)
    {
        uint8_t chk[32];
        sha256d(payload.data(), 21, chk);
        if (memcmp(chk, payload.data() + 21, 4) != 0)
            return false;
        uint8_t ver = payload[0];
        const uint8_t* h160 = payload.data() + 1;
        if (ver == 35 || ver == 111)  // PUBKEY_ADDRESS (main / test) -> P2PKH
        {
            script.clear();
            script.push_back(0x76);  // OP_DUP
            script.push_back(0xa9);  // OP_HASH160
            script.push_back(0x14);  // push 20
            script.insert(script.end(), h160, h160 + 20);
            script.push_back(0x88);  // OP_EQUALVERIFY
            script.push_back(0xac);  // OP_CHECKSIG
            return true;
        }
        if (ver == 40 || ver == 196)  // SCRIPT_ADDRESS (main / test) -> P2SH
        {
            script.clear();
            script.push_back(0xa9);  // OP_HASH160
            script.push_back(0x14);  // push 20
            script.insert(script.end(), h160, h160 + 20);
            script.push_back(0x87);  // OP_EQUAL
            return true;
        }
    }
    return false;
}
}  // namespace fdcxaddr
