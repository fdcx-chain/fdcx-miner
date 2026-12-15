/*
    FdcxSoloClient - Bitcoin getblocktemplate/submitblock solo client for FDCX.
    Part of fdcx-miner (GPL-3.0), Copyright (c) 2026 FearDC Team.

    Polls the node's getblocktemplate, assembles a coinbase-only block
    (BIP34 height + payout scriptPubKey) and 80-byte header, and feeds it to the
    Farm as a WorkPackage. On a solution it rebuilds the block and submitblock's it.
    Async HTTP JSON-RPC transport over Boost.Asio (no libcurl).
*/
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <boost/asio.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/lexical_cast.hpp>
#include <boost/lockfree/queue.hpp>

#include <json/json.h>

#include "../PoolClient.h"

extern boost::asio::io_context g_io_service;

using namespace std;
using namespace dev;
using namespace fdcx;

class FdcxSoloClient : public PoolClient
{
public:
    FdcxSoloClient(int worktimeout, unsigned farmRecheckPeriod, std::vector<uint8_t> coinbaseScript);
    ~FdcxSoloClient();

    void connect() override;
    void disconnect() override;

    void submitHashrate(uint64_t const& rate, string const& id) override;
    void submitSolution(const dev::fdcx::Solution& solution) override;
    void rollWork() override;

private:
    // async HTTP JSON-RPC transport
    void begin_connect();
    void handle_resolve(
        const boost::system::error_code& ec, boost::asio::ip::tcp::resolver::results_type results);
    void handle_connect(const boost::system::error_code& ec);
    void handle_write(const boost::system::error_code& ec);
    void handle_read(const boost::system::error_code& ec, std::size_t bytes_transferred);
    void send(std::string const& sReq);
    void poll_timer_elapsed(const boost::system::error_code& ec);

    // RPC / block assembly
    std::string rpcRequest(const std::string& method, const std::string& params);
    void requestTemplate();
    void processResponse(Json::Value& jRes);
    void buildWork(Json::Value& tmpl);

    unsigned m_farmRecheckPeriod = 2000;  // ms between getblocktemplate polls
    int m_worktimeout;

    std::vector<uint8_t> m_coinbaseScript;  // payout scriptPubKey
    std::string m_authHeader;               // "Authorization: Basic <base64(user:pass)>"

    dev::fdcx::WorkPackage m_current;
    std::string m_lastPrevHash;             // detect new block to mine on
    std::string m_lastSubmittedJob;         // submit only one block per job (low-diff flood guard)
    std::string m_lastFeeWarn;              // block and fees of the last fee warning, printed once each
    uint32_t m_extranonce = 0;
    bool m_rollWork = false;                // next template builds a job even when nothing changed
    std::chrono::steady_clock::time_point m_lastBuild;
    std::chrono::steady_clock::time_point m_current_tstamp;

    std::atomic<bool> m_connecting = {false};
    std::atomic<bool> m_txPending = {false};
    boost::lockfree::queue<std::string*> m_txQueue;

    boost::asio::strand<boost::asio::io_context::executor_type> m_io_strand;
    boost::asio::ip::tcp::socket m_socket;
    boost::asio::ip::tcp::resolver m_resolver;
    std::queue<boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>> m_endpoints;

    boost::asio::streambuf m_request;
    boost::asio::streambuf m_response;

    boost::asio::steady_timer m_poll_timer;
};
