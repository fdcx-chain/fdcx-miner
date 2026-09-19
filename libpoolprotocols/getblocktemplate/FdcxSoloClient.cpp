/*
    FdcxSoloClient - Bitcoin getblocktemplate/submitblock solo client for FDCX.
    Part of fdcx-miner (GPL-3.0), FearDC 2026.
*/

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <ostream>

#include "FdcxSoloClient.h"

using namespace std;
using namespace dev;
using namespace dev::eth;
using namespace boost::placeholders;
using boost::asio::ip::tcp;

// ---------------------------------------------------------------------------
//  small helpers (hex / base64 / SHA-256 / Bitcoin serialization)
// ---------------------------------------------------------------------------
namespace
{
const char* k_hex = "0123456789abcdef";

std::string toHexStr(const uint8_t* b, size_t n)
{
    std::string s(n * 2, '0');
    for (size_t i = 0; i < n; i++)
    {
        s[2 * i] = k_hex[b[i] >> 4];
        s[2 * i + 1] = k_hex[b[i] & 15];
    }
    return s;
}

std::string base64(const std::string& in)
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

void dsha256(const uint8_t* p, size_t n, uint8_t out[32])
{
    uint8_t t[32];
    SHA256 a; a.init(); a.update(p, n); a.fin(t);
    SHA256 b; b.init(); b.update(t, 32); b.fin(out);
}

void putU32LE(std::vector<uint8_t>& v, uint32_t x)
{
    v.push_back(x); v.push_back(x >> 8); v.push_back(x >> 16); v.push_back(x >> 24);
}
void putI64LE(std::vector<uint8_t>& v, int64_t x)
{
    for (int i = 0; i < 8; i++)
        v.push_back((x >> (8 * i)) & 0xff);
}
void putVarint(std::vector<uint8_t>& v, uint64_t x)
{
    if (x < 0xfd)
        v.push_back((uint8_t)x);
    else if (x <= 0xffff) { v.push_back(0xfd); v.push_back(x); v.push_back(x >> 8); }
    else if (x <= 0xffffffff) { v.push_back(0xfe); putU32LE(v, (uint32_t)x); }
    else { v.push_back(0xff); for (int i = 0; i < 8; i++) v.push_back((x >> (8 * i)) & 0xff); }
}

// BIP34 block height as a minimal little-endian CScriptNum.
std::vector<uint8_t> encodeScriptNum(int64_t h)
{
    std::vector<uint8_t> r;
    uint64_t a = (uint64_t)h;
    while (a) { r.push_back(a & 0xff); a >>= 8; }
    if (!r.empty() && (r.back() & 0x80))
        r.push_back(0x00);
    return r;
}

std::vector<uint8_t> fromHexStr(const std::string& s)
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
}  // namespace

// ---------------------------------------------------------------------------
FdcxSoloClient::FdcxSoloClient(
    int worktimeout, unsigned farmRecheckPeriod, std::vector<uint8_t> coinbaseScript)
  : PoolClient(),
    m_farmRecheckPeriod(farmRecheckPeriod),
    m_worktimeout(worktimeout),
    m_coinbaseScript(std::move(coinbaseScript)),
    m_txQueue(4),
    m_io_strand(g_io_service),
    m_socket(g_io_service),
    m_resolver(g_io_service),
    m_endpoints(),
    m_poll_timer(g_io_service)
{
}

FdcxSoloClient::~FdcxSoloClient()
{
    // g_io_service is global; do not stop it here.
}

std::string FdcxSoloClient::rpcRequest(const std::string& method, const std::string& params)
{
    // Bitcoin Core speaks JSON-RPC 1.0.
    return "{\"jsonrpc\":\"1.0\",\"id\":\"" + method + "\",\"method\":\"" + method +
           "\",\"params\":" + params + "}";
}

void FdcxSoloClient::requestTemplate()
{
    send(rpcRequest("getblocktemplate", "[{\"rules\":[\"segwit\"]}]"));
}

void FdcxSoloClient::connect()
{
    bool expected = false;
    if (!m_connecting.compare_exchange_strong(expected, true, memory_order::memory_order_relaxed))
        return;

    if (m_coinbaseScript.empty())
    {
        cwarn << "gbt:// solo mining needs a payout address: pass --wallet <FDCX address>.";
        m_connecting.store(false, std::memory_order_relaxed);
        disconnect();
        return;
    }

    // Precompute the HTTP Basic auth header from the connection's user:pass.
    m_authHeader = "Basic " + base64(m_conn->User() + ":" + m_conn->Pass());

    m_poll_timer.cancel();
    m_endpoints = std::queue<boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>>();
    m_endpoint = boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>();

    if (m_conn->HostNameType() == dev::UriHostNameType::Dns ||
        m_conn->HostNameType() == dev::UriHostNameType::Basic)
    {
        m_resolver = boost::asio::ip::tcp::resolver(g_io_service);
        boost::asio::ip::tcp::resolver::query q(m_conn->Host(), toString(m_conn->Port()));
        m_resolver.async_resolve(
            q, m_io_strand.wrap(boost::bind(&FdcxSoloClient::handle_resolve, this,
                   boost::asio::placeholders::error, boost::asio::placeholders::iterator)));
    }
    else
    {
        m_endpoints.push(boost::asio::ip::tcp::endpoint(
            boost::asio::ip::address::from_string(m_conn->Host()), m_conn->Port()));
        requestTemplate();
    }
}

void FdcxSoloClient::disconnect()
{
    m_connected.store(false, memory_order_relaxed);
    if (m_session)
        m_conn->addDuration(m_session->duration());
    m_session = nullptr;

    m_connecting.store(false, std::memory_order_relaxed);
    m_txPending.store(false, std::memory_order_relaxed);
    m_poll_timer.cancel();

    m_txQueue.consume_all([](std::string* l) { delete l; });
    m_request.consume(m_request.capacity());
    m_response.consume(m_response.capacity());

    if (m_onDisconnected)
        m_onDisconnected();
}

void FdcxSoloClient::handle_resolve(const boost::system::error_code& ec, tcp::resolver::iterator i)
{
    if (!ec)
    {
        while (i != tcp::resolver::iterator())
        {
            m_endpoints.push(i->endpoint());
            i++;
        }
        m_resolver.cancel();
        requestTemplate();
    }
    else
    {
        cwarn << "Could not resolve host " << m_conn->Host() << ", " << ec.message();
        disconnect();
    }
}

void FdcxSoloClient::begin_connect()
{
    if (!m_endpoints.empty())
    {
        m_endpoint = m_endpoints.front();
        m_socket.async_connect(
            m_endpoint, m_io_strand.wrap(boost::bind(&FdcxSoloClient::handle_connect, this, _1)));
    }
    else
    {
        cwarn << "No more IP addresses to try for host: " << m_conn->Host();
        disconnect();
    }
}

void FdcxSoloClient::handle_connect(const boost::system::error_code& ec)
{
    if (!ec && m_socket.is_open())
    {
        if (m_connecting.load(std::memory_order_relaxed))
        {
            m_connected.store(true, memory_order_relaxed);
            m_session = unique_ptr<Session>(new Session);
            m_session->subscribed.store(true, memory_order_relaxed);
            m_session->authorized.store(true, memory_order_relaxed);
            m_connecting.store(false, std::memory_order_relaxed);

            if (m_onConnected)
                m_onConnected();
            m_current_tstamp = std::chrono::steady_clock::now();
        }

        std::string* line;
        std::ostream os(&m_request);
        if (!m_txQueue.empty())
        {
            while (m_txQueue.pop(line))
            {
                if (line->size())
                {
                    string _path = (m_conn->Path().empty() ? "/" : m_conn->Path());
                    os << "POST " << _path << " HTTP/1.1\r\n";
                    os << "Host: " << m_conn->Host() << "\r\n";
                    os << "Authorization: " << m_authHeader << "\r\n";
                    os << "Content-Type: application/json\r\n";
                    os << "Content-Length: " << line->length() << "\r\n";
                    os << "Connection: close\r\n\r\n";
                    os << *line;

                    if (g_logOptions & LOG_JSON)
                        cnote << " >> " << *line;

                    delete line;

                    async_write(m_socket, m_request,
                        m_io_strand.wrap(boost::bind(&FdcxSoloClient::handle_write, this,
                            boost::asio::placeholders::error)));
                    break;
                }
                delete line;
            }
        }
        else
        {
            m_txPending.store(false, std::memory_order_relaxed);
        }
    }
    else
    {
        if (ec != boost::asio::error::operation_aborted)
        {
            cwarn << "Error connecting to " << m_conn->Host() << ":" << toString(m_conn->Port())
                  << " : " << ec.message();
            m_endpoints.pop();
            begin_connect();
        }
    }
}

void FdcxSoloClient::handle_write(const boost::system::error_code& ec)
{
    if (!ec)
    {
        async_read(m_socket, m_response, boost::asio::transfer_all(),
            m_io_strand.wrap(boost::bind(&FdcxSoloClient::handle_read, this,
                boost::asio::placeholders::error, boost::asio::placeholders::bytes_transferred)));
    }
    else
    {
        if (ec != boost::asio::error::operation_aborted)
        {
            cwarn << "Error writing to " << m_conn->Host() << ":" << toString(m_conn->Port())
                  << " : " << ec.message();
            m_endpoints.pop();
            begin_connect();
        }
    }
}

void FdcxSoloClient::handle_read(const boost::system::error_code& ec, std::size_t bytes_transferred)
{
    if (!ec || ec == boost::asio::error::eof)
    {
        if (m_socket.is_open())
            m_socket.close();

        std::string rx_message(
            boost::asio::buffer_cast<const char*>(m_response.data()), bytes_transferred);
        m_response.consume(bytes_transferred);

        if (!rx_message.size())
        {
            cwarn << "Invalid response from " << m_conn->Host() << ":" << toString(m_conn->Port());
            disconnect();
            return;
        }

        // Split HTTP headers from body at the blank line; keep the whole body.
        std::size_t hdr_end = rx_message.find("\r\n\r\n");
        std::string status_line = rx_message.substr(0, rx_message.find("\r\n"));
        if (status_line.substr(0, 7) != "HTTP/1.")
        {
            cwarn << "Invalid response from " << m_conn->Host() << ":" << toString(m_conn->Port());
            disconnect();
            return;
        }
        // Bitcoin RPC returns 200 on success and 500 on RPC error (still with a JSON body),
        // so parse the body regardless of status and let the JSON "error" field decide.
        std::string body =
            (hdr_end == std::string::npos) ? "" : rx_message.substr(hdr_end + 4);

        if (g_logOptions & LOG_JSON)
            cnote << " << " << body;

        Json::Value jRes;
        Json::Reader jRdr;
        if (jRdr.parse(body, jRes))
        {
            processResponse(jRes);
        }
        else
        {
            // Non-JSON body (e.g. HTTP 401 on bad rpc credentials). Warn and retry the
            // poll rather than silently stalling with no work.
            cwarn << "Non-JSON reply from " << m_conn->Host() << ":" << toString(m_conn->Port())
                  << " - check gbt:// rpc user/password. Retrying in 5s.";
            m_poll_timer.expires_from_now(boost::posix_time::seconds(5));
            m_poll_timer.async_wait(m_io_strand.wrap(boost::bind(
                &FdcxSoloClient::poll_timer_elapsed, this, boost::asio::placeholders::error)));
        }

        if (!m_txQueue.empty())
            begin_connect();
        else
            m_txPending.store(false, std::memory_order_relaxed);
    }
    else
    {
        if (ec != boost::asio::error::operation_aborted)
        {
            cwarn << "Error reading from :" << m_conn->Host() << ":" << toString(m_conn->Port())
                  << " : " << ec.message();
            disconnect();
        }
    }
}

void FdcxSoloClient::processResponse(Json::Value& jRes)
{
    std::string id = jRes.get("id", "").asString();
    bool isError = jRes.isMember("error") && !jRes["error"].isNull();

    if (id == "getblocktemplate")
    {
        if (isError || !jRes.isMember("result") || jRes["result"].isNull())
        {
            std::string reason = isError ? jRes["error"].get("message", "error").asString()
                                         : "empty result";
            cwarn << "getblocktemplate: " << reason << " (node syncing?) - retrying in 5s";
            m_poll_timer.expires_from_now(boost::posix_time::seconds(5));
        }
        else
        {
            // A valid template means the node/connection is alive: reset the work-timeout
            // even if we keep mining the same block (buildWork may not emit new work).
            m_current_tstamp = std::chrono::steady_clock::now();
            Json::Value tmpl = jRes["result"];
            buildWork(tmpl);
            m_poll_timer.expires_from_now(boost::posix_time::milliseconds(m_farmRecheckPeriod));
        }
        m_poll_timer.async_wait(m_io_strand.wrap(
            boost::bind(&FdcxSoloClient::poll_timer_elapsed, this, boost::asio::placeholders::error)));
    }
    else if (id == "submitblock")
    {
        // submitblock returns null on acceptance, else a string reason.
        if (!isError && jRes.isMember("result") && jRes["result"].isNull())
        {
            if (m_onSolutionAccepted)
                m_onSolutionAccepted(std::chrono::milliseconds(0), 0, false);
            cnote << EthGreen << "Block accepted by the network" << EthReset;
            // Advance to the next height immediately instead of waiting for the poll timer,
            // so we stop mining the just-solved height.
            requestTemplate();
        }
        else
        {
            std::string reason = jRes.isMember("result") && jRes["result"].isString()
                                     ? jRes["result"].asString()
                                     : (isError ? jRes["error"].get("message", "error").asString()
                                                : "rejected");
            if (m_onSolutionRejected)
                m_onSolutionRejected(std::chrono::milliseconds(0), 0);
            cwarn << "submitblock rejected: " << reason;
        }
    }
}

void FdcxSoloClient::buildWork(Json::Value& tmpl)
{
    long long version = tmpl.get("version", 0).asInt64();
    long long curtime = tmpl.get("curtime", 0).asInt64();
    long long height = tmpl.get("height", 0).asInt64();
    long long cbval = tmpl.get("coinbasevalue", 0).asInt64();
    std::string prevhash = tmpl.get("previousblockhash", "").asString();
    std::string bitsHex = tmpl.get("bits", "").asString();
    std::string targetHex = tmpl.get("target", "").asString();

    if (prevhash.size() != 64 || targetHex.size() != 64 || bitsHex.size() != 8)
    {
        cwarn << "getblocktemplate: malformed fields";
        return;
    }
    if (tmpl.isMember("transactions") && tmpl["transactions"].isArray() &&
        tmpl["transactions"].size() > 0)
        cwarn << "Template has " << tmpl["transactions"].size()
              << " transaction(s); this solo client mines coinbase-only blocks (no fees).";

    // Only emit new work on a new block to mine on, or after a refresh interval (keeps
    // the timestamp fresh and re-rolls extranonce without restarting the nonce sweep each poll).
    auto now = std::chrono::steady_clock::now();
    bool newBlock = (prevhash != m_lastPrevHash);
    bool stale = std::chrono::duration_cast<std::chrono::seconds>(now - m_lastBuild).count() >= 20;
    if (!newBlock && !stale && (bool)m_current)
        return;

    uint32_t bits = (uint32_t)strtoul(bitsHex.c_str(), nullptr, 16);
    auto tgtBE = fromHexStr(targetHex);  // 32 bytes big-endian

    // coinbase (v2, coinbase-only, pre-segwit): 1 null input, 1 output to the payout script.
    std::vector<uint8_t> cb;
    putU32LE(cb, 2);
    putVarint(cb, 1);
    for (int i = 0; i < 32; i++)
        cb.push_back(0);
    putU32LE(cb, 0xffffffff);
    std::vector<uint8_t> ss;
    auto hb = encodeScriptNum(height);
    ss.push_back((uint8_t)hb.size());
    ss.insert(ss.end(), hb.begin(), hb.end());
    ss.push_back(0x04);
    putU32LE(ss, m_extranonce);
    putVarint(cb, ss.size());
    cb.insert(cb.end(), ss.begin(), ss.end());
    putU32LE(cb, 0xffffffff);
    putVarint(cb, 1);
    putI64LE(cb, (int64_t)cbval);
    putVarint(cb, m_coinbaseScript.size());
    cb.insert(cb.end(), m_coinbaseScript.begin(), m_coinbaseScript.end());
    putU32LE(cb, 0);

    uint8_t merkle[32];
    dsha256(cb.data(), cb.size(), merkle);

    // 80-byte header (nonce left zero; the miner fills it).
    std::array<uint8_t, 80> hdr{};
    size_t o = 0;
    hdr[o++] = version; hdr[o++] = version >> 8; hdr[o++] = version >> 16; hdr[o++] = version >> 24;
    auto ph = fromHexStr(prevhash);
    for (int i = 0; i < 32; i++)
        hdr[o++] = ph[31 - i];  // display (big-endian) -> internal little-endian
    for (int i = 0; i < 32; i++)
        hdr[o++] = merkle[i];
    hdr[o++] = curtime; hdr[o++] = curtime >> 8; hdr[o++] = curtime >> 16; hdr[o++] = curtime >> 24;
    hdr[o++] = bits; hdr[o++] = bits >> 8; hdr[o++] = bits >> 16; hdr[o++] = bits >> 24;
    // bytes 76-79 nonce stay 0

    // Job id = dsha256 of the header without the nonce; changes iff the header changes.
    uint8_t jobid[32];
    dsha256(hdr.data(), 76, jobid);

    WorkPackage wp;
    wp.header = h256{jobid, h256::ConstructFromPointer};
    wp.job = wp.header.hex();
    wp.header80 = hdr;
    wp.coinbase = cb;
    wp.boundary = h256("0x" + targetHex);
    wp.startNonce = 0;
    wp.block = (int)height;
    // Static DAG: fixed epoch so the miner builds the DAG once (on the first work, when
    // the miner's current epoch is still -1) and never rebuilds it afterwards.
    wp.epoch = 0;
    wp.algo = "fdcxhash";

    m_current = wp;
    m_lastPrevHash = prevhash;
    m_lastBuild = now;
    m_current_tstamp = now;
    m_extranonce++;

    if (m_onWorkReceived)
        m_onWorkReceived(wp);
}

void FdcxSoloClient::submitSolution(const Solution& solution)
{
    // On a fresh min-difficulty chain the GPU finds many valid nonces for the same job;
    // only the first can win the height (the rest return "inconclusive"). Submit one block
    // per job to avoid flooding the node and log.
    if (solution.work.job == m_lastSubmittedJob)
        return;
    m_lastSubmittedJob = solution.work.job;

    // Rebuild the block: header (with the winning nonce) + txcount(1) + coinbase.
    std::array<uint8_t, 80> hdr = solution.work.header80;
    uint32_t nonce = (uint32_t)solution.nonce;
    hdr[76] = nonce; hdr[77] = nonce >> 8; hdr[78] = nonce >> 16; hdr[79] = nonce >> 24;

    std::vector<uint8_t> block(hdr.begin(), hdr.end());
    putVarint(block, 1);
    block.insert(block.end(), solution.work.coinbase.begin(), solution.work.coinbase.end());

    std::string params = "[\"" + toHexStr(block.data(), block.size()) + "\"]";
    send(rpcRequest("submitblock", params));

    cnote << "Submitting block for height " << solution.work.block << " (nonce 0x" << toHex(nonce)
          << ")";
}

void FdcxSoloClient::submitHashrate(uint64_t const&, string const&)
{
    // No hashrate reporting for solo mining.
}

void FdcxSoloClient::send(std::string const& sReq)
{
    std::string* line = new std::string(sReq);
    m_txQueue.push(line);

    bool ex = false;
    if (m_txPending.compare_exchange_strong(ex, true, std::memory_order_relaxed))
        begin_connect();
}

void FdcxSoloClient::poll_timer_elapsed(const boost::system::error_code& ec)
{
    if (!ec)
    {
        std::chrono::seconds delay = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - m_current_tstamp);
        if (delay.count() > m_worktimeout)
        {
            cwarn << "No new work received in " << m_worktimeout << " seconds.";
            disconnect();
        }
        else
        {
            requestTemplate();
        }
    }
}
