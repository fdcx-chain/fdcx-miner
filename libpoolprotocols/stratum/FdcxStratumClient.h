/*
    FdcxStratumClient - Bitcoin Stratum V1 client for FDCX.
    Part of fdcx-miner (GPL-3.0), Copyright (c) 2026 FearDC Team.

    Speaks standard Bitcoin stratum (mining.subscribe / authorize / set_difficulty /
    notify / submit) against ckpool-family pools. On mining.notify it assembles the
    coinbase (coinb1 + extranonce1 + extranonce2 + coinb2), folds the merkle branches,
    builds the serialized 80-byte header and feeds it to the Farm as a WorkPackage;
    on a solution it sends mining.submit. Plain TCP, or TLS 1.2 and newer with the pool
    certificate checked against the root certificates of the system (stratum+tls://).
*/
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/bind/bind.hpp>
#include <boost/lockfree/queue.hpp>

#include <json/json.h>

#include "../PoolClient.h"

extern boost::asio::io_context g_io_service;

using namespace std;
using namespace dev;
using namespace fdcx;

class FdcxStratumClient : public PoolClient
{
public:
    FdcxStratumClient(int worktimeout, int responsetimeout, bool tlsNoVerify);
    ~FdcxStratumClient();

    void connect() override;
    void disconnect() override;

    bool isConnected() override
    {
        return PoolClient::isConnected() && !m_connecting.load(std::memory_order_relaxed);
    }
    bool isPendingState() override { return m_connecting.load(std::memory_order_relaxed); }

    void submitHashrate(uint64_t const& rate, string const& id) override;
    void submitSolution(const dev::fdcx::Solution& solution) override;
    void rollWork() override;

private:
    // transport
    void begin_connect();
    void handle_resolve(
        const boost::system::error_code& ec, boost::asio::ip::tcp::resolver::results_type results);
    void handle_connect(const boost::system::error_code& ec);
    void startTls();
    void handle_handshake(const boost::system::error_code& ec);
    void handshake_timer_elapsed(const boost::system::error_code& ec);
    void startSession();
    void writeBuffer();
    void recv();
    void onRecv(const boost::system::error_code& ec, std::size_t bytes_transferred);
    void send(const std::string& line);
    void onSend(const boost::system::error_code& ec);
    void workloop_timer_elapsed(const boost::system::error_code& ec);

    // protocol
    void sendSubscribe();
    void sendAuthorize();
    void processLine(const std::string& line);
    void processResponse(Json::Value& jRes);
    void processNotification(const std::string& method, Json::Value& jParams);
    void handleSubscribeResult(Json::Value& jResult);
    void handleSetDifficulty(double diff);
    void handleNotify(Json::Value& jParams);
    void buildWork(bool cleanJobs);

    int m_worktimeout;
    int m_workloop_interval = 1000;

    // connection / auth state
    std::atomic<bool> m_connecting = {false};
    std::atomic<bool> m_txPending = {false};
    int m_nextId = 1;
    int m_subscribeId = 0;
    int m_authorizeId = 0;

    std::string m_worker;    // stratum username (the FDCX payout address)
    std::string m_password;  // stratum password (usually "x")

    // stratum session
    std::vector<uint8_t> m_extraNonce1;  // from mining.subscribe
    unsigned m_extraNonce2Size = 0;
    double m_diff = 1.0;
    uint64_t m_extraNonce2 = 0;  // rolled per job

    // current job (from mining.notify)
    bool m_haveJob = false;
    std::string m_jobId;
    std::string m_prevHash, m_coinb1, m_coinb2, m_version, m_nbits, m_ntime;
    std::vector<std::string> m_merkle;

    dev::fdcx::WorkPackage m_current;
    std::chrono::steady_clock::time_point m_current_tstamp;

    // tls: one context per client, a new stream on the socket for every connection; handlers
    // keep the stream they were started on, a disconnect never frees it under them
    bool m_tlsNoVerify;
    std::atomic<bool> m_handshaking = {false};
    std::unique_ptr<boost::asio::ssl::context> m_sslContext;
    std::shared_ptr<boost::asio::ssl::stream<boost::asio::ip::tcp::socket&>> m_ssl;

    // io
    boost::asio::strand<boost::asio::io_context::executor_type> m_io_strand;
    boost::asio::ip::tcp::socket m_socket;
    boost::asio::ip::tcp::resolver m_resolver;
    std::queue<boost::asio::ip::basic_endpoint<boost::asio::ip::tcp>> m_endpoints;
    boost::asio::streambuf m_recvBuffer;
    boost::asio::streambuf m_sendBuffer;
    boost::lockfree::queue<std::string*> m_txQueue;
    boost::asio::steady_timer m_workloop_timer;
};
