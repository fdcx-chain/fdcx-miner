/*
    FdcxStratumClient - Bitcoin Stratum V1 client for FDCX.
    Part of fdcx-miner (GPL-3.0), Copyright (c) 2026 FearDC Team.
*/

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <chrono>
#include <istream>
#include <ostream>

#include "FdcxStratumClient.h"
#include "TlsRoots.h"
#include "../FdcxUtil.h"

using namespace std;
using namespace dev;
using namespace dev::fdcx;
using namespace fdcxutil;  // FDCX serialization / hashing helpers (../FdcxUtil.h)
using namespace boost::placeholders;
using boost::asio::ip::tcp;

// seconds a TLS handshake may take after the TCP connection is up
static const int TLS_HANDSHAKE_TIMEOUT = 10;

FdcxStratumClient::FdcxStratumClient(int worktimeout, int /*responsetimeout*/, bool tlsNoVerify)
  : PoolClient(),
    m_worktimeout(worktimeout),
    m_tlsNoVerify(tlsNoVerify),
    m_io_strand(boost::asio::make_strand(g_io_service)),
    m_socket(g_io_service),
    m_resolver(g_io_service),
    m_txQueue(4),
    m_workloop_timer(g_io_service)
{
}

FdcxStratumClient::~FdcxStratumClient()
{
    // g_io_service is global; do not stop it here.
}

void FdcxStratumClient::connect()
{
    bool expected = false;
    if (!m_connecting.compare_exchange_strong(expected, true, std::memory_order_relaxed))
        return;

    // Stratum username = the FDCX payout address (optionally address.worker); password
    // defaults to "x" like most pools when none is supplied in the -P url.
    m_worker = m_conn->UserDotWorker();
    m_password = m_conn->Pass().empty() ? "x" : m_conn->Pass();

    if (m_worker.empty())
    {
        cwarn << "stratum mining needs a payout address as the username: -P " << m_conn->Scheme()
              << "://<FDCX address>@host:port";
        m_connecting.store(false, std::memory_order_relaxed);
        disconnect();
        return;
    }

    m_haveJob = false;
    m_txPending.store(false, std::memory_order_relaxed);
    m_endpoints = std::queue<boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>>();

    if (m_conn->HostNameType() == dev::UriHostNameType::Dns ||
        m_conn->HostNameType() == dev::UriHostNameType::Basic)
    {
        m_resolver = boost::asio::ip::tcp::resolver(g_io_service);
        m_resolver.async_resolve(m_conn->Host(), toString(m_conn->Port()),
            boost::asio::bind_executor(m_io_strand, boost::bind(&FdcxStratumClient::handle_resolve, this,
                boost::asio::placeholders::error, boost::asio::placeholders::results)));
    }
    else
    {
        m_endpoints.push(boost::asio::ip::tcp::endpoint(
            boost::asio::ip::make_address(m_conn->Host()), m_conn->Port()));
        begin_connect();
    }
}

void FdcxStratumClient::disconnect()
{
    m_connected.store(false, std::memory_order_relaxed);
    m_connecting.store(false, std::memory_order_relaxed);
    m_txPending.store(false, std::memory_order_relaxed);
    m_handshaking.store(false, std::memory_order_relaxed);

    boost::system::error_code ec;
    m_workloop_timer.cancel();
    if (m_socket.is_open())
    {
        m_socket.shutdown(boost::asio::ip::tcp::socket::shutdown_both, ec);
        m_socket.close(ec);
    }

    if (m_session)
        m_conn->addDuration(m_session->duration());
    m_session = nullptr;

    m_txQueue.consume_all([](std::string* l) { delete l; });

    if (m_onDisconnected)
        m_onDisconnected();
}

void FdcxStratumClient::handle_resolve(
    const boost::system::error_code& ec, tcp::resolver::results_type results)
{
    if (!ec)
    {
        for (const auto& entry : results)
            m_endpoints.push(entry.endpoint());
        m_resolver.cancel();
        begin_connect();
    }
    else
    {
        cwarn << "Could not resolve host " << m_conn->Host() << ", " << ec.message();
        disconnect();
    }
}

void FdcxStratumClient::begin_connect()
{
    if (!m_endpoints.empty())
    {
        m_endpoint = m_endpoints.front();
        m_socket.async_connect(
            m_endpoint, boost::asio::bind_executor(m_io_strand, boost::bind(&FdcxStratumClient::handle_connect, this, _1)));
    }
    else
    {
        cwarn << "No more IP addresses to try for host: " << m_conn->Host();
        disconnect();
    }
}

void FdcxStratumClient::handle_connect(const boost::system::error_code& ec)
{
    if (!ec && m_socket.is_open())
    {
        boost::system::error_code no_delay_ec;
        m_socket.set_option(boost::asio::ip::tcp::no_delay(true), no_delay_ec);

        if (m_conn->SecLevel() != dev::SecureLevel::NONE)
        {
            startTls();
            return;
        }
        m_ssl.reset();
        startSession();
    }
    else
    {
        if (ec != boost::asio::error::operation_aborted)
        {
            cwarn << "Error connecting to " << m_conn->Host() << ":" << toString(m_conn->Port())
                  << " : " << ec.message();
            // the socket was opened for the address family of this endpoint, the next one may
            // be of the other family (IPv6 then IPv4)
            boost::system::error_code close_ec;
            m_socket.close(close_ec);
            m_endpoints.pop();
            begin_connect();
        }
    }
}

void FdcxStratumClient::startTls()
{
    namespace ssl = boost::asio::ssl;

    if (!m_sslContext)
    {
        m_sslContext.reset(new ssl::context(ssl::context::tls_client));
        SSL_CTX_set_min_proto_version(m_sslContext->native_handle(), TLS1_2_VERSION);
        if (!m_tlsNoVerify && fdcxtls::loadSystemRoots(m_sslContext->native_handle()) == 0)
            cwarn << "No root certificates found on this system, the certificate of "
                  << m_conn->Host() << " can not be checked";
    }

    m_ssl = std::make_shared<ssl::stream<tcp::socket&>>(m_socket, *m_sslContext);
    if (m_conn->HostNameType() == dev::UriHostNameType::Dns ||
        m_conn->HostNameType() == dev::UriHostNameType::Basic)
        SSL_set_tlsext_host_name(m_ssl->native_handle(), m_conn->Host().c_str());
    if (m_tlsNoVerify)
        m_ssl->set_verify_mode(ssl::verify_none);
    else
    {
        // OpenSSL checks the name (or address) in the certificate, a wrong one fails with its reason
        m_ssl->set_verify_mode(ssl::verify_peer);
        if (m_conn->HostNameType() == dev::UriHostNameType::Dns ||
            m_conn->HostNameType() == dev::UriHostNameType::Basic)
            X509_VERIFY_PARAM_set1_host(SSL_get0_param(m_ssl->native_handle()), m_conn->Host().c_str(), 0);
        else
            X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(m_ssl->native_handle()), m_conn->Host().c_str());
    }

    m_handshaking.store(true, std::memory_order_relaxed);
    m_workloop_timer.expires_after(std::chrono::seconds(TLS_HANDSHAKE_TIMEOUT));
    m_workloop_timer.async_wait(boost::asio::bind_executor(m_io_strand, boost::bind(
        &FdcxStratumClient::handshake_timer_elapsed, this, boost::asio::placeholders::error)));

    auto stream = m_ssl;
    stream->async_handshake(ssl::stream_base::client,
        boost::asio::bind_executor(m_io_strand, [this, stream](const boost::system::error_code& ec) {
            (void)stream;  // kept alive until the handshake ends
            handle_handshake(ec);
        }));
}

void FdcxStratumClient::handshake_timer_elapsed(const boost::system::error_code& ec)
{
    if (ec || !m_handshaking.load(std::memory_order_relaxed))
        return;
    cwarn << "TLS handshake with " << m_conn->Host() << ":" << toString(m_conn->Port())
          << " got no answer in " << TLS_HANDSHAKE_TIMEOUT << " seconds";
    disconnect();
}

void FdcxStratumClient::handle_handshake(const boost::system::error_code& ec)
{
    if (!m_handshaking.exchange(false, std::memory_order_relaxed))
        return;  // timed out or disconnected meanwhile
    m_workloop_timer.cancel();

    if (ec)
    {
        std::string why = ec.message();
        long verify = SSL_get_verify_result(m_ssl->native_handle());
        if (verify != X509_V_OK)
            why = std::string("certificate not accepted: ") + X509_verify_cert_error_string(verify) +
                  " (--tls-noverify skips this check)";
        cwarn << "TLS handshake with " << m_conn->Host() << ":" << toString(m_conn->Port())
              << " failed: " << why;
        disconnect();
        return;
    }

    cnote << "Connected to " << m_conn->Host() << " with " << SSL_get_version(m_ssl->native_handle())
          << " " << SSL_get_cipher_name(m_ssl->native_handle())
          << (m_tlsNoVerify ? ", certificate not checked" : "");
    startSession();
}

void FdcxStratumClient::startSession()
{
    m_connected.store(true, std::memory_order_relaxed);
    m_connecting.store(false, std::memory_order_relaxed);
    m_session = unique_ptr<Session>(new Session);
    m_current_tstamp = std::chrono::steady_clock::now();

    recv();
    sendSubscribe();

    // Start the farm now (mirrors the solo client): the miners must exist BEFORE the
    // first mining.notify, so the epoch transition (-1 -> 0) in Farm::setWork pushes
    // the DAG context to them. If we waited until authorize, the first job would set
    // the epoch with no miners present and later same-epoch jobs never call setEpoch
    // -> DAG size 0 -> crash. Shares are still gated on isAuthorized() in submitSolution.
    if (m_onConnected)
        m_onConnected();

    // Watchdog: drop the connection if no work arrives within the work timeout.
    m_workloop_timer.expires_after(std::chrono::milliseconds(m_workloop_interval));
    m_workloop_timer.async_wait(boost::asio::bind_executor(m_io_strand, boost::bind(
        &FdcxStratumClient::workloop_timer_elapsed, this, boost::asio::placeholders::error)));
}

void FdcxStratumClient::recv()
{
    if (m_ssl)
    {
        auto stream = m_ssl;
        async_read_until(*stream, m_recvBuffer, "\n",
            boost::asio::bind_executor(m_io_strand,
                [this, stream](const boost::system::error_code& ec, std::size_t n) {
                    (void)stream;  // kept alive until the read ends
                    onRecv(ec, n);
                }));
        return;
    }
    async_read_until(m_socket, m_recvBuffer, "\n",
        boost::asio::bind_executor(m_io_strand, boost::bind(&FdcxStratumClient::onRecv, this,
            boost::asio::placeholders::error, boost::asio::placeholders::bytes_transferred)));
}

void FdcxStratumClient::writeBuffer()
{
    if (m_ssl)
    {
        auto stream = m_ssl;
        async_write(*stream, m_sendBuffer,
            boost::asio::bind_executor(m_io_strand,
                [this, stream](const boost::system::error_code& ec, std::size_t) {
                    (void)stream;  // kept alive until the write ends
                    onSend(ec);
                }));
        return;
    }
    async_write(m_socket, m_sendBuffer,
        boost::asio::bind_executor(m_io_strand, boost::bind(&FdcxStratumClient::onSend, this,
            boost::asio::placeholders::error)));
}

void FdcxStratumClient::onRecv(const boost::system::error_code& ec, std::size_t)
{
    if (ec)
    {
        if (ec != boost::asio::error::operation_aborted)
        {
            cwarn << "Read error from " << m_conn->Host() << ": " << ec.message();
            disconnect();
        }
        return;
    }

    std::istream is(&m_recvBuffer);
    std::string line;
    std::getline(is, line);
    if (!line.empty() && line.back() == '\r')
        line.pop_back();
    if (!line.empty())
        processLine(line);

    if (m_connected.load(std::memory_order_relaxed))
        recv();
}

void FdcxStratumClient::send(const std::string& line)
{
    std::string* l = new std::string(line + "\n");
    m_txQueue.push(l);
    // Serialize all socket writes onto the io strand.
    boost::asio::post(g_io_service, boost::asio::bind_executor(m_io_strand, [this]() {
        if (!m_connected.load(std::memory_order_relaxed))
            return;
        if (m_txPending.load(std::memory_order_relaxed))
            return;  // a write is in flight; onSend() will drain the queue
        std::string* next = nullptr;
        if (!m_txQueue.pop(next))
            return;
        m_txPending.store(true, std::memory_order_relaxed);
        std::ostream os(&m_sendBuffer);
        os << *next;
        if (g_logOptions & LOG_JSON)
            cnote << " >> " << *next;
        delete next;
        writeBuffer();
    }));
}

void FdcxStratumClient::onSend(const boost::system::error_code& ec)
{
    if (ec)
    {
        if (ec != boost::asio::error::operation_aborted)
        {
            cwarn << "Write error to " << m_conn->Host() << ": " << ec.message();
            disconnect();
        }
        return;
    }
    m_txPending.store(false, std::memory_order_relaxed);
    // Drain the next queued line, if any.
    std::string* next = nullptr;
    if (m_txQueue.pop(next))
    {
        m_txPending.store(true, std::memory_order_relaxed);
        std::ostream os(&m_sendBuffer);
        os << *next;
        if (g_logOptions & LOG_JSON)
            cnote << " >> " << *next;
        delete next;
        writeBuffer();
    }
}

void FdcxStratumClient::sendSubscribe()
{
    m_subscribeId = m_nextId++;
    send("{\"id\":" + to_string(m_subscribeId) +
         ",\"method\":\"mining.subscribe\",\"params\":[\"fdcxminer/1.0.0\"]}");
}

void FdcxStratumClient::sendAuthorize()
{
    m_authorizeId = m_nextId++;
    send("{\"id\":" + to_string(m_authorizeId) +
         ",\"method\":\"mining.authorize\",\"params\":[\"" + m_worker + "\",\"" + m_password +
         "\"]}");
}

namespace
{
// Text from the pool as one printable line of at most max bytes: control characters (line breaks,
// terminal escapes) become spaces.
string poolText(string text, size_t max)
{
    for (char& ch : text)
        if (static_cast<unsigned char>(ch) < 0x20 || ch == 0x7f)
            ch = ' ';
    if (text.size() > max)
        text.resize(max);
    return text;
}
}  // namespace

void FdcxStratumClient::processLine(const std::string& line)
{
    if (g_logOptions & LOG_JSON)
        cnote << " << " << poolText(line, line.size());

    Json::Value jMsg;
    Json::Reader jRdr;
    if (!jRdr.parse(line, jMsg))
    {
        cwarn << "Non-JSON line from pool: " << poolText(line, 200);
        return;
    }

    // A message with a non-null "method" is a server notification; otherwise it is a
    // response to one of our requests (matched by "id").
    if (jMsg.isMember("method") && jMsg["method"].isString())
    {
        Json::Value jParams = jMsg["params"];
        processNotification(jMsg["method"].asString(), jParams);
    }
    else
    {
        processResponse(jMsg);
    }
}

namespace
{
// Pool's refusal of a share as one short line, and whether it is a stale share. Stratum pools answer
// "error": [code, "message", traceback] (code 21 = job not found; ckpool says "Stale"), some an object with
// "message", a plain string, or "result": false with "reject-reason".
string shareRejectReason(const Json::Value& jRes, bool& stale)
{
    const Json::Value& err = jRes["error"];
    string text;
    int code = 0;

    if (err.isArray() && err.size() >= 2)
    {
        if (err[0u].isIntegral())
            code = err[0u].asInt();
        else if (err[0u].isString())
            code = atoi(err[0u].asCString());
        if (err[1u].isString())
            text = err[1u].asString();
    }
    else if (err.isObject())
    {
        if (err["code"].isIntegral())
            code = err["code"].asInt();
        if (err["message"].isString())
            text = err["message"].asString();
    }
    else if (err.isString())
        text = err.asString();

    if (text.empty() && jRes["reject-reason"].isString())
        text = jRes["reject-reason"].asString();
    if (text.empty())
        text = "rejected";

    string lower(text);
    for (char& ch : lower)
        ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
    stale = (code == 21) || (lower.find("stale") != string::npos);

    if (code)
        text = to_string(code) + " " + text;
    return poolText(text, 200);  // one line, whatever the pool sent
}
}  // namespace

void FdcxStratumClient::processResponse(Json::Value& jRes)
{
    int id = jRes.get("id", 0).asInt();
    bool isError = jRes.isMember("error") && !jRes["error"].isNull();

    if (id == m_subscribeId)
    {
        if (isError || !jRes.isMember("result") || !jRes["result"].isArray())
        {
            cwarn << "mining.subscribe failed; disconnecting.";
            disconnect();
            return;
        }
        Json::Value r = jRes["result"];
        handleSubscribeResult(r);
        if (m_session)
            m_session->subscribed.store(true, std::memory_order_relaxed);
        sendAuthorize();
    }
    else if (id == m_authorizeId)
    {
        bool ok = !isError && jRes.isMember("result") && jRes["result"].asBool();
        if (!ok)
        {
            cwarn << "mining.authorize rejected for worker " << m_worker
                  << " - check the payout address; disconnecting.";
            disconnect();
            return;
        }
        if (m_session)
            m_session->authorized.store(true, std::memory_order_relaxed);
        cnote << "Authorized as " << m_worker;
    }
    else
    {
        // Anything else is a share (mining.submit) acknowledgement.
        bool accepted = !isError && jRes.isMember("result") && jRes["result"].asBool();
        if (accepted)
        {
            if (m_onSolutionAccepted)
                m_onSolutionAccepted(std::chrono::milliseconds(0), 0, false);
        }
        else
        {
            bool stale = false;
            std::string reason = shareRejectReason(jRes, stale);
            if (m_onSolutionRejected)
                m_onSolutionRejected(std::chrono::milliseconds(0), 0, stale, reason);
        }
    }
}

void FdcxStratumClient::processNotification(const std::string& method, Json::Value& jParams)
{
    if (method == "mining.notify")
    {
        handleNotify(jParams);
    }
    else if (method == "mining.set_difficulty")
    {
        if (jParams.isArray() && jParams.size() >= 1)
            handleSetDifficulty(jParams[0u].asDouble());
    }
    else if (method == "client.reconnect")
    {
        cnote << "Pool requested reconnect.";
        disconnect();
    }
    else if (method == "mining.set_version_mask" || method == "mining.set_extranonce")
    {
        // Version-rolling / mid-session extranonce changes are not yet supported;
        // ignoring is safe (we simply do not roll version bits / keep enonce1).
        // TODO(fdcx): support mining.set_extranonce + version rolling.
    }
    else if (method == "client.show_message")
    {
        // Free-text notice from the pool (block-solve broadcasts, and the FDCX
        // live earnings estimate when the pool has "sendestimate" on). Print it as one line.
        if (jParams.isArray() && jParams.size() >= 1 && jParams[0u].isString())
            cnote << FdcxYellow << "<pool> " << poolText(jParams[0u].asString(), 300) << FdcxReset;
    }
    // mining.ping etc. are ignored.
}

void FdcxStratumClient::handleSubscribeResult(Json::Value& jResult)
{
    // result = [ subscriptions, extranonce1_hex, extranonce2_size ]
    std::string enonce1 = jResult.get(Json::ArrayIndex(1), "").asString();
    m_extraNonce1 = fromHexStr(enonce1);
    m_extraNonce2Size = jResult.get(Json::ArrayIndex(2), 0).asUInt();
    cnote << "Subscribed: extranonce1=" << poolText(enonce1, 64) << " extranonce2_size=" << m_extraNonce2Size;
}

void FdcxStratumClient::handleSetDifficulty(double diff)
{
    if (diff <= 0.0)
        return;
    m_diff = diff;
    cnote << "Difficulty set to " << diff;
    if (m_haveJob)
        buildWork(false);  // push a fresh boundary on the current job
}

void FdcxStratumClient::handleNotify(Json::Value& jParams)
{
    // params = [ job_id, prevhash, coinb1, coinb2, [merkle...], version, nbits, ntime, clean ]
    if (!jParams.isArray() || jParams.size() < 9)
    {
        cwarn << "Malformed mining.notify";
        return;
    }
    m_jobId = jParams[0u].asString();
    m_prevHash = jParams[1u].asString();
    m_coinb1 = jParams[2u].asString();
    m_coinb2 = jParams[3u].asString();
    m_merkle.clear();
    Json::Value mb = jParams[4u];
    if (mb.isArray())
        for (Json::ArrayIndex k = 0; k < mb.size(); k++)
            m_merkle.push_back(mb[k].asString());
    m_version = jParams[5u].asString();
    m_nbits = jParams[6u].asString();
    m_ntime = jParams[7u].asString();
    bool clean = jParams[8u].asBool();

    if (m_prevHash.size() != 64 || m_version.size() != 8 || m_nbits.size() != 8 ||
        m_ntime.size() != 8)
    {
        cwarn << "mining.notify: malformed fields";
        return;
    }
    m_haveJob = true;
    buildWork(clean);
}

void FdcxStratumClient::buildWork(bool /*cleanJobs*/)
{
    // extranonce2 (rolled per job), little-endian in the chosen width.
    std::vector<uint8_t> en2(m_extraNonce2Size, 0);
    for (unsigned i = 0; i < m_extraNonce2Size; i++)
        en2[i] = (uint8_t)((m_extraNonce2 >> (8 * i)) & 0xff);
    std::string en2hex = toHexStr(en2.data(), en2.size());

    // coinbase = coinb1 + extranonce1 + extranonce2 + coinb2
    std::vector<uint8_t> cb = fromHexStr(m_coinb1);
    cb.insert(cb.end(), m_extraNonce1.begin(), m_extraNonce1.end());
    cb.insert(cb.end(), en2.begin(), en2.end());
    auto cb2 = fromHexStr(m_coinb2);
    cb.insert(cb.end(), cb2.begin(), cb2.end());

    // merkle root = fold coinbase txid through the branch (all sha256d, natural order).
    uint8_t root[32];
    dsha256(cb.data(), cb.size(), root);
    for (const auto& b : m_merkle)
    {
        auto bb = fromHexStr(b);
        if (bb.size() != 32)
            continue;
        uint8_t cat[64];
        memcpy(cat, root, 32);
        memcpy(cat + 32, bb.data(), 32);
        dsha256(cat, 64, root);
    }

    // Serialized 80-byte header (nonce left zero; the miner fills it).
    uint32_t version = (uint32_t)strtoul(m_version.c_str(), nullptr, 16);
    uint32_t ntime = (uint32_t)strtoul(m_ntime.c_str(), nullptr, 16);
    uint32_t nbits = (uint32_t)strtoul(m_nbits.c_str(), nullptr, 16);

    std::array<uint8_t, 80> hdr{};
    size_t o = 0;
    hdr[o++] = version; hdr[o++] = version >> 8; hdr[o++] = version >> 16; hdr[o++] = version >> 24;
    auto ph = fromHexStr(m_prevHash);  // stratum prevhash = flip32(serialized prevhash)
    uint8_t serPrev[32];
    flip32(serPrev, ph.data());
    for (int i = 0; i < 32; i++)
        hdr[o++] = serPrev[i];
    for (int i = 0; i < 32; i++)
        hdr[o++] = root[i];
    hdr[o++] = ntime; hdr[o++] = ntime >> 8; hdr[o++] = ntime >> 16; hdr[o++] = ntime >> 24;
    hdr[o++] = nbits; hdr[o++] = nbits >> 8; hdr[o++] = nbits >> 16; hdr[o++] = nbits >> 24;
    // bytes 76-79 nonce stay 0

    auto beTarget = boundaryFromDiff(m_diff);

    uint8_t jobHash[32];
    dsha256(hdr.data(), 76, jobHash);

    WorkPackage wp;
    wp.job = m_jobId;
    wp.header = h256{jobHash, h256::ConstructFromPointer};
    wp.header80 = hdr;
    wp.extraNonce2 = en2hex;
    wp.ntimeHex = m_ntime;
    wp.boundary = h256{beTarget.data(), h256::ConstructFromPointer};
    wp.startNonce = 0;
    // Static DAG: fixed epoch so the miner builds the DAG once and never rebuilds.
    wp.epoch = 0;
    wp.algo = "fdcxhash";

    m_current = wp;
    m_current_tstamp = std::chrono::steady_clock::now();
    m_extraNonce2++;

    if (m_onWorkReceived)
        m_onWorkReceived(wp);
}

void FdcxStratumClient::submitSolution(const Solution& solution)
{
    if (!isConnected() || !isAuthorized())
        return;

    char nonceHex[9];
    snprintf(nonceHex, sizeof(nonceHex), "%08x", (uint32_t)solution.nonce);

    // mining.submit params: [worker, job_id, extranonce2, ntime, nonce]
    std::string msg = "{\"id\":" + to_string(m_nextId++) +
                      ",\"method\":\"mining.submit\",\"params\":[\"" + m_worker + "\",\"" +
                      solution.work.job + "\",\"" + solution.work.extraNonce2 + "\",\"" +
                      solution.work.ntimeHex + "\",\"" + std::string(nonceHex) + "\"]}";
    send(msg);
}

void FdcxStratumClient::rollWork()
{
    // Same job with the next extranonce2 (buildWork rolls it), the pool takes shares of any
    // extranonce2; on the io strand like the notify that set the job
    boost::asio::post(g_io_service, boost::asio::bind_executor(m_io_strand, [this]() {
        if (!m_haveJob || !isConnected())
            return;
        // A rolled job is no word from the pool, the work timeout still counts from the last one
        auto tstamp = m_current_tstamp;
        buildWork(false);
        m_current_tstamp = tstamp;
    }));
}

void FdcxStratumClient::submitHashrate(uint64_t const&, string const&)
{
    // ckpool infers hashrate from shares; no explicit submit needed.
}

void FdcxStratumClient::workloop_timer_elapsed(const boost::system::error_code& ec)
{
    if (ec)
        return;
    if (!m_connected.load(std::memory_order_relaxed))
        return;

    auto age = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - m_current_tstamp)
                   .count();
    if (age > m_worktimeout)
    {
        cwarn << "No new work in " << m_worktimeout << " seconds; reconnecting.";
        disconnect();
        return;
    }

    m_workloop_timer.expires_after(std::chrono::milliseconds(m_workloop_interval));
    m_workloop_timer.async_wait(boost::asio::bind_executor(m_io_strand, boost::bind(
        &FdcxStratumClient::workloop_timer_elapsed, this, boost::asio::placeholders::error)));
}
