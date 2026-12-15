#pragma once

#include <cstdint>
#include <iostream>

#include <libdevcore/Worker.h>
#include <libcore/MinerAux.h>
#include <libcore/Farm.h>
#include <libcore/Miner.h>

#include "../PoolClient.h"

using namespace std;
using namespace dev;
using namespace fdcx;

class SimulateClient : public PoolClient, Worker
{
public:
    SimulateClient(unsigned const& block);
    ~SimulateClient() override;

    void connect() override;
    void disconnect() override;

    bool isPendingState() override { return false; }
    string ActiveEndPoint() override { return ""; };

    void submitHashrate(uint64_t const& rate, string const& id) override;
    void submitSolution(const Solution& solution) override;
    void rollWork() override;

private:

    void workLoop() override;
    unsigned m_block;
    WorkPackage m_current;  // the fake job
    std::chrono::steady_clock::time_point m_start_time;

    float hr_alpha = 0.45f;
    float hr_max = 0.0f;
    float hr_mean = 0.0f;
};
