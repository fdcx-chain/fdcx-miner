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

#include <cstdint>
#include <cstring>
#include "EthashAux.h"

using namespace dev;
using namespace eth;

Result EthashAux::eval(std::array<uint8_t, 80> const& _header80, uint64_t _nonce) noexcept
{
    // Mirror the GPU: inject the 32-bit nonce at bytes 76-79 (little-endian), then
    // full FDCXHash over the 80-byte header. Compared big-endian against the boundary.
    uint8_t hdr[80];
    std::memcpy(hdr, _header80.data(), 80);
    hdr[76] = (uint8_t)(_nonce & 0xff);
    hdr[77] = (uint8_t)((_nonce >> 8) & 0xff);
    hdr[78] = (uint8_t)((_nonce >> 16) & 0xff);
    hdr[79] = (uint8_t)((_nonce >> 24) & 0xff);
    uint8_t out[32] = {0};
    FDCXHash::hash(out, FDCXHash::get_context(false), hdr, sizeof(hdr));
    // FDCXHash output is little-endian (Bitcoin reads the PoW hash as a little-endian
    // 256-bit number vs the target). Reverse to big-endian so the h256 compare, which is
    // byte-wise MSB-first, matches `value <= boundary` (boundary = target, big-endian).
    uint8_t be[32];
    for (int i = 0; i < 32; i++)
        be[i] = out[31 - i];
    h256 final{be, h256::ConstructFromPointer};
    return {final, h256{}};
}
