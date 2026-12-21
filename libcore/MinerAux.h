/*
    This file is part of ethminer.

    ethminer is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    ethminer is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with ethminer.  If not, see <http://www.gnu.org/licenses/>.
*/

#pragma once

#include <cstdint>
#include <libdevcore/Common.h>
#include <libdevcore/Exceptions.h>
#include <libdevcore/Worker.h>

#include <fdcxhash.h>

#include <array>
#include <vector>

namespace dev
{
namespace fdcx
{
struct Result
{
    h256 value;
    h256 mixHash;
};

class MinerAux
{
public:
    // Full FDCXHash verify of an 80-byte block header with _nonce injected at bytes 76-79.
    static Result eval(std::array<uint8_t, 80> const& _header80, uint64_t _nonce) noexcept;
};

struct EpochContext
{
    int epochNumber;
    int lightNumItems;
    size_t lightSize;
    const FDCXHash::hash512* lightCache;
    int dagNumItems;
    uint64_t dagSize;
};

struct WorkPackage
{
    WorkPackage() = default;

    explicit operator bool() const { return header != h256(); }

    std::string job;  // Job identifier can be anything. Not necessarily a hash

    h256 boundary;
    h256 header;  ///< When h256() means "pause until notified a new work package is available".
    std::array<uint8_t, 80> header80{};  ///< Full 80-byte FDCX block header (filled by the Bitcoin GBT client).
    std::vector<uint8_t> blockTxs;  ///< GBT client: transaction count and transactions of the block, coinbase first, for submit.
    std::string extraNonce2;  ///< Stratum: chosen extranonce2 (hex) for this job's coinbase.
    std::string ntimeHex;     ///< Stratum: ntime (hex) this job was built with (echoed back on submit).
    h256 seed;

    int epoch = -1;
    int block = -1;

    uint64_t startNonce = 0;
    uint16_t exSizeBytes = 0;

    std::string algo = "fdcxhash";
};

struct Solution
{
    uint64_t nonce;                                // Solution found nonce
    h256 mixHash;                                  // Mix hash
    WorkPackage work;                              // WorkPackage this solution refers to
    std::chrono::steady_clock::time_point tstamp;  // Timestamp of found solution
    unsigned midx;                                 // Originating miner Id
};

}  // namespace fdcx
}  // namespace dev
