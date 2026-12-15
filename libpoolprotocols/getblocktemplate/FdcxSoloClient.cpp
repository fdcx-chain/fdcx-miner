/*
    FdcxSoloClient - Bitcoin getblocktemplate/submitblock solo client for FDCX.
    Part of fdcx-miner (GPL-3.0), Copyright (c) 2026 FearDC Team.
*/

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <ostream>
#include <random>

#include "FdcxSoloClient.h"
#include "../FdcxUtil.h"

using namespace std;
using namespace dev;
using namespace dev::fdcx;
using namespace boost::placeholders;
using namespace fdcxutil;  // FDCX serialization / hashing helpers (../FdcxUtil.h)
using boost::asio::ip::tcp;

// ---------------------------------------------------------------------------
FdcxSoloClient::FdcxSoloClient(
    int worktimeout, unsigned farmRecheckPeriod, std::vector<uint8_t> coinbaseScript)
  : PoolClient(),
    m_farmRecheckPeriod(farmRecheckPeriod),
    m_worktimeout(worktimeout),
    m_coinbaseScript(std::move(coinbaseScript)),
    m_txQueue(4),
    m_io_strand(boost::asio::make_strand(g_io_service)),
    m_socket(g_io_service),
    m_resolver(g_io_service),
    m_endpoints(),
    m_poll_timer(g_io_service)
{
    // random first extranonce: two miners paying one address build different coinbases and headers
    m_extranonce = std::random_device{}();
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
        m_resolver.async_resolve(m_conn->Host(), toString(m_conn->Port()),
            boost::asio::bind_executor(m_io_strand, boost::bind(&FdcxSoloClient::handle_resolve, this,
                boost::asio::placeholders::error, boost::asio::placeholders::results)));
    }
    else
    {
        m_endpoints.push(boost::asio::ip::tcp::endpoint(
            boost::asio::ip::make_address(m_conn->Host()), m_conn->Port()));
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

void FdcxSoloClient::handle_resolve(
    const boost::system::error_code& ec, tcp::resolver::results_type results)
{
    if (!ec)
    {
        for (const auto& entry : results)
            m_endpoints.push(entry.endpoint());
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
            m_endpoint, boost::asio::bind_executor(m_io_strand, boost::bind(&FdcxSoloClient::handle_connect, this, _1)));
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
                        boost::asio::bind_executor(m_io_strand, boost::bind(&FdcxSoloClient::handle_write, this,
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
            boost::asio::bind_executor(m_io_strand, boost::bind(&FdcxSoloClient::handle_read, this,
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
            static_cast<const char*>(m_response.data().data()), bytes_transferred);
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
            m_poll_timer.expires_after(std::chrono::seconds(5));
            m_poll_timer.async_wait(boost::asio::bind_executor(m_io_strand, boost::bind(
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
            m_poll_timer.expires_after(std::chrono::seconds(5));
        }
        else
        {
            // A valid template means the node/connection is alive: reset the work-timeout
            // even if we keep mining the same block (buildWork may not emit new work).
            m_current_tstamp = std::chrono::steady_clock::now();
            Json::Value tmpl = jRes["result"];
            buildWork(tmpl);
            m_poll_timer.expires_after(std::chrono::milliseconds(m_farmRecheckPeriod));
        }
        m_poll_timer.async_wait(boost::asio::bind_executor(m_io_strand, 
            boost::bind(&FdcxSoloClient::poll_timer_elapsed, this, boost::asio::placeholders::error)));
    }
    else if (id == "submitblock")
    {
        // submitblock returns null on acceptance, else a string reason.
        if (!isError && jRes.isMember("result") && jRes["result"].isNull())
        {
            if (m_onSolutionAccepted)
                m_onSolutionAccepted(std::chrono::milliseconds(0), 0, false);
            cnote << FdcxGreen << "Block accepted by the network" << FdcxReset;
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
                m_onSolutionRejected(std::chrono::milliseconds(0), 0, false, "submitblock: " + reason);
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
    {
        // coinbasevalue holds the fees of every template transaction; a coinbase-only block may pay
        // only the subsidy, else the node refuses it (bad-cb-amount)
        long long fees = 0;
        for (const auto& tx : tmpl["transactions"])
            fees += tx.get("fee", 0).asInt64();
        if (fees < 0 || fees > cbval)
        {
            cwarn << "getblocktemplate: transaction fees " << fees << " do not fit coinbasevalue " << cbval;
            return;
        }
        cbval -= fees;
        // every poll returns the same template until a block or transaction comes, warn once per change
        std::string feeWarn = prevhash + ":" + std::to_string(tmpl["transactions"].size()) + ":" +
                              std::to_string(fees);
        if (feeWarn != m_lastFeeWarn)
        {
            m_lastFeeWarn = feeWarn;
            cwarn << "Template has " << tmpl["transactions"].size()
                  << " transaction(s); this solo client mines coinbase-only blocks, their fees ("
                  << fees << " fearcents) stay with the next block.";
        }
    }

    // Only emit new work on a new block to mine on, after a refresh interval (keeps the
    // timestamp fresh and re-rolls extranonce without restarting the nonce sweep each poll),
    // or when the miners searched all nonces of the job (rollWork).
    auto now = std::chrono::steady_clock::now();
    bool newBlock = (prevhash != m_lastPrevHash);
    bool stale = std::chrono::duration_cast<std::chrono::seconds>(now - m_lastBuild).count() >= 20;
    if (!newBlock && !stale && !m_rollWork && (bool)m_current)
        return;
    m_rollWork = false;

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
    auto hb = encodeBip34Height(height);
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

void FdcxSoloClient::rollWork()
{
    // A fresh template builds the job again with the next extranonce
    boost::asio::post(g_io_service, boost::asio::bind_executor(m_io_strand, [this]() {
        if (!(bool)m_current)
            return;
        m_rollWork = true;
        requestTemplate();
    }));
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
