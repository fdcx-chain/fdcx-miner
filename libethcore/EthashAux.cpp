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

Result EthashAux::eval(int epoch, h256 const& _headerHash, uint64_t _nonce) noexcept
{
    (void)epoch;
    // TEMP (M6 step 3): a real FDCXHash verify hashes the full 80-byte block header.
    // Until WorkPackage.header widens from the 32-byte work hash, hash the work hash
    // plus the nonce so the FDCXHash host path links. Not a valid PoW check yet.
    uint8_t buf[40];
    std::memcpy(buf, _headerHash.data(), 32);
    std::memcpy(buf + 32, &_nonce, sizeof(_nonce));
    uint8_t out[32] = {0};
    FDCXHash::hash(out, FDCXHash::get_context(false), buf, sizeof(buf));
    h256 final{out, h256::ConstructFromPointer};
    return {final, h256{}};
}
