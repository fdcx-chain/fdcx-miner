/*
    TlsRoots - root certificates of the system for TLS pools.
    Part of fdcx-miner (GPL-3.0), Copyright (c) 2026 FearDC Team.

    OpenSSL linked into the miner does not know where the system keeps its root certificates:
    Windows and macOS keep them in their own stores, Linux distributions in different files.
*/
#pragma once

#include <openssl/ssl.h>

namespace fdcxtls
{
// Adds the root certificates of the system to the context, returns how many were added
// (0 when none could be found; a pool certificate can not be checked then)
int loadSystemRoots(SSL_CTX* ctx);
}  // namespace fdcxtls
