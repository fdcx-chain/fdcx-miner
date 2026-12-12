/*
    libfdcxminer - fdcxminer as a shared library, see libfdcxminer.h.

    The network thread of the miner runs from the first start until the process ends;
    Farm and PoolManager of each start are made and deleted on it, so every timer and
    socket handler of them runs before or after them, never while they go away.
*/

#include "libfdcxminer.h"

#include <atomic>
#include <cstring>
#include <future>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

#include <fdcxminer/buildinfo.h>
#include <libcore/Farm.h>
#include <libfdcxhash-cl/CLMiner.h>
#include <libpoolprotocols/PoolManager.h>

#include "FdcxAddress.h"

using namespace std;
using namespace dev;
using namespace dev::fdcx;

// Globals the miner parts expect from their program
bool g_exitOnError = false;
boost::asio::io_context g_io_service;

namespace
{
using WorkGuard = boost::asio::executor_work_guard<boost::asio::io_context::executor_type>;

mutex s_lock;  // start, stop and the stats timer
std::thread s_ioThread;
unique_ptr<WorkGuard> s_work;
unique_ptr<boost::asio::steady_timer> s_statsTimer;

// Last resort when the host ended without fdcxminer_shutdown: a joinable thread object that
// goes away with the library would end the whole process through std::terminate
struct ExitGuard
{
    ~ExitGuard()
    {
        if (s_ioThread.joinable())
            s_ioThread.detach();
    }
} s_exitGuard;  // after s_ioThread, so it goes first
map<string, DeviceDescriptor> s_devices;  // Farm keeps a reference while it lives
Farm* s_farm = nullptr;
PoolManager* s_pool = nullptr;
atomic<fdcxminer_log_t> s_log{nullptr};
atomic<bool> s_ended{false};
atomic<bool> s_lowCpu{false};  // pacing of OpenCL miners, they read it on every launch
atomic<unsigned> s_usage{CL_USAGE_MAX};  // percent of time the GPUs work, read the same way; kept between starts

vector<int> s_minerDevices;  // device index of each miner of Farm, in the order Farm makes them
set<int> s_pausedDevices;    // paused by the host; Farm makes new miners at each pool connection

mutex s_statsLock;
fdcxminer_stats_t s_stats = {FDCXMINER_STOPPED, 0, 0, 0, 0, 0};
vector<fdcxminer_gpu_t> s_gpus;

void logSink(char const* _line)
{
    fdcxminer_log_t log = s_log.load();
    if (log)
        log(_line);
}

void quitHandler()
{
    s_ended = true;
}

void copyText(const string& _text, char* _buffer, int _size)
{
    if (!_buffer || _size <= 0)
        return;
    size_t n = min(_text.size(), (size_t)_size - 1);
    memcpy(_buffer, _text.data(), n);
    _buffer[n] = 0;
}

void setStats(const fdcxminer_stats_t& _stats, const vector<fdcxminer_gpu_t>& _gpus = {})
{
    lock_guard<mutex> l(s_statsLock);
    s_stats = _stats;
    s_gpus = _gpus;
}

// Runs on the network thread, the same thread that updates the telemetry of Farm
void statsTick(const boost::system::error_code& _ec)
{
    if (_ec)
        return;

    // stop holds the lock while it ends a session, the numbers of that moment are not read
    unique_lock<mutex> l(s_lock, try_to_lock);
    if (l.owns_lock() && s_farm)
    {
        fdcxminer_stats_t st = {};
        TelemetryType& t = s_farm->Telemetry();
        st.hashrate = t.farm.hashrate;
        st.accepted = t.farm.solutions.accepted;
        st.rejected = t.farm.solutions.rejected;
        st.failed = t.farm.solutions.failed;
        st.wasted = t.farm.solutions.wasted;
        if (s_ended)
            st.state = FDCXMINER_ENDED;
        else if (s_farm->isMining())
            st.state = FDCXMINER_MINING;
        else
            st.state = FDCXMINER_CONNECTING;

        // a miner made new after a reconnect keeps the pause the host asked for
        for (size_t i = 0; i < s_minerDevices.size(); i++)
        {
            if (!s_pausedDevices.count(s_minerDevices[i]))
                continue;
            auto miner = s_farm->getMiner((unsigned)i);
            if (miner && !miner->pauseTest(MinerPauseEnum::PauseDueToAPIRequest))
                miner->pause(MinerPauseEnum::PauseDueToAPIRequest);
        }

        // miners of Farm stand in the order of their devices
        vector<fdcxminer_gpu_t> gpus;
        for (size_t i = 0; i < t.miners.size() && i < s_minerDevices.size(); i++)
        {
            fdcxminer_gpu_t g = {};
            g.device = s_minerDevices[i];
            g.hashrate = t.miners[i].hashrate;
            g.temperature = t.miners[i].sensors.tempC;
            g.fan = t.miners[i].sensors.fanP;
            g.power = t.miners[i].sensors.powerW;
            g.accepted = t.miners[i].solutions.accepted;
            g.rejected = t.miners[i].solutions.rejected;
            g.paused = t.miners[i].paused ? 1 : 0;
            gpus.push_back(g);
        }
        setStats(st, gpus);
    }

    s_statsTimer->expires_after(chrono::seconds(1));
    s_statsTimer->async_wait(statsTick);
}

void startNetwork()
{
    if (s_ioThread.joinable())
        return;

    g_io_service.restart();  // after fdcxminer_shutdown it is stopped
    s_work.reset(new WorkGuard(g_io_service.get_executor()));
    s_statsTimer.reset(new boost::asio::steady_timer(g_io_service));
    s_statsTimer->expires_after(chrono::seconds(1));
    s_statsTimer->async_wait(statsTick);
    s_ioThread = std::thread{[] {
        dev::setThreadName("net");
        g_io_service.run();
    }};
}

// Called with s_lock held; deletes the objects of a session on the network thread
void endSession()
{
    if (s_pool && s_pool->isRunning())
        s_pool->stop();

    if (s_farm && s_farm->isMining())
        s_farm->stop();

    promise<void> done;
    boost::asio::post(g_io_service, [&done] {
        delete s_pool;
        s_pool = nullptr;
        delete s_farm;
        s_farm = nullptr;
        done.set_value();
    });
    done.get_future().wait();

    s_ended = false;
    setStats({FDCXMINER_STOPPED, 0, 0, 0, 0, 0});
}

}  // namespace

extern "C" {

FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_api(void)
{
    return FDCXMINER_API_VERSION;
}

FDCXMINER_EXPORT const char* FDCXMINER_CALL fdcxminer_version(void)
{
    return fdcxminer_get_buildinfo()->project_version;
}

FDCXMINER_EXPORT void FDCXMINER_CALL fdcxminer_set_log(fdcxminer_log_t log)
{
    s_log = log;
    g_logSink = logSink;
    g_logNoColor = true;
}

FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_devices(char* buffer, int size)
{
    string text;
    try
    {
        map<string, DeviceDescriptor> devices;
        CLMiner::enumDevices(devices);
        ostringstream os;
        unsigned index = 0;
        for (auto& it : devices)
            os << index++ << '\t' << it.second.name << '\t' << it.second.totalMemory << '\t'
               << (it.second.clDeviceIntegrated ? 1 : 0) << '\n';
        text = os.str();
    }
    catch (const std::exception& ex)
    {
        cwarn << "Listing GPUs failed: " << ex.what();
    }
    copyText(text, buffer, size);
    return (int)text.size() + 1;
}

FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_start(
    const char* pool, const char* wallet, const char* devices, int lowcpu, char* error, int errorsize)
{
    lock_guard<mutex> l(s_lock);

    if (s_farm || s_pool)
    {
        copyText("Miner runs already", error, errorsize);
        return 1;
    }

    dev::g_quitHandler = quitHandler;
    dev::setenv("GPU_MAX_HEAP_SIZE", "100");
    dev::setenv("GPU_MAX_ALLOC_PERCENT", "100");
    dev::setenv("GPU_SINGLE_ALLOC_PERCENT", "100");

    try
    {
        PoolSettings poolSettings;
        shared_ptr<URI> uri(new URI(pool ? pool : ""));
        // the stratum client has no TLS: an encrypted scheme would connect in plain text
        if (uri->SecLevel() != dev::SecureLevel::NONE)
            throw runtime_error("Encrypted stratum (" + uri->Scheme() + ") is not supported, use stratum+tcp://");
        poolSettings.connections.push_back(uri);

        string payout = wallet ? wallet : "";
        if (!payout.empty() && !fdcxaddr::toScript(payout, poolSettings.coinbaseScript))
            throw runtime_error("Not a valid FDCX address: " + payout);

        s_devices.clear();
        CLMiner::enumDevices(s_devices);
        if (s_devices.empty())
            throw runtime_error("No usable mining devices found");

        // GPUs asked for by index, else every GPU with memory of its own
        string list = devices ? devices : "";
        unsigned subscribed = 0;
        if (!list.empty())
        {
            stringstream ss(list);
            string item;
            while (getline(ss, item, ','))
            {
                unsigned index = (unsigned)stoul(item);
                if (index >= s_devices.size())
                    throw runtime_error("No GPU with index " + item);
                auto it = s_devices.begin();
                advance(it, index);
                if (!it->second.clDetected)
                    throw runtime_error("GPU " + item + " has no OpenCL");
                if (it->second.subscriptionType == DeviceSubscriptionTypeEnum::None)
                    subscribed++;
                it->second.subscriptionType = DeviceSubscriptionTypeEnum::OpenCL;
            }
        }
        unsigned skippedIntegrated = 0;
        if (list.empty())
        {
            for (auto& it : s_devices)
            {
                if (!it.second.clDetected)
                    continue;
                if (it.second.clDeviceIntegrated)
                {
                    skippedIntegrated++;
                    continue;
                }
                it.second.subscriptionType = DeviceSubscriptionTypeEnum::OpenCL;
                subscribed++;
            }
        }
        if (!subscribed && skippedIntegrated)
            throw runtime_error("No mining device selected: " + to_string(skippedIntegrated) +
                                " built-in GPU(s) skipped, they share memory with the processor; "
                                "name one by its index to mine on it anyway");
        if (!subscribed)
            throw runtime_error("No mining device selected");

        s_minerDevices.clear();
        s_pausedDevices.clear();
        int index = 0;
        for (auto& it : s_devices)
        {
            if (it.second.subscriptionType == DeviceSubscriptionTypeEnum::OpenCL)
                s_minerDevices.push_back(index);
            index++;
        }

        FarmSettings farmSettings;
        farmSettings.hwMon = 2;  // temperature, fan and power where the driver tells them
        CLSettings clSettings;
        s_lowCpu = lowcpu != 0;
        clSettings.lowCpu = lowcpu != 0;
        clSettings.lowCpuLive = &s_lowCpu;
        clSettings.usage = s_usage;
        clSettings.usageLive = &s_usage;

        startNetwork();
        s_ended = false;
        setStats({FDCXMINER_CONNECTING, 0, 0, 0, 0, 0});

        // made on the network thread like they are deleted there
        promise<void> made;
        boost::asio::post(g_io_service, [&] {
            try
            {
                s_farm = new Farm(s_devices, farmSettings, CUSettings(), clSettings, CPSettings());
                s_pool = new PoolManager(poolSettings);
                made.set_value();
            }
            catch (...)
            {
                made.set_exception(current_exception());
            }
        });
        made.get_future().get();

        cnote << "Configured pool " << uri->Host() + ":" + to_string(uri->Port());
        s_pool->start();
        return 0;
    }
    catch (const std::exception& ex)
    {
        if (s_farm || s_pool)
            endSession();
        copyText(ex.what(), error, errorsize);
        return 1;
    }
}

FDCXMINER_EXPORT void FDCXMINER_CALL fdcxminer_stop(void)
{
    lock_guard<mutex> l(s_lock);

    if (!s_farm && !s_pool)
        return;

    endSession();
    cnote << "Terminated!";
}

FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_stats(fdcxminer_stats_t* stats)
{
    lock_guard<mutex> l(s_statsLock);
    if (stats)
        *stats = s_stats;
    return s_stats.state;
}

FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_pause(int device, int paused)
{
    lock_guard<mutex> l(s_lock);

    if (!s_farm)
        return 1;

    for (size_t i = 0; i < s_minerDevices.size(); i++)
    {
        if (s_minerDevices[i] != device)
            continue;

        // miners exist once the pool connected; the pause is kept and applied to them then
        if (paused)
        {
            s_pausedDevices.insert(device);
            auto miner = s_farm->getMiner((unsigned)i);
            if (miner)
                miner->pause(MinerPauseEnum::PauseDueToAPIRequest);
            cnote << "GPU " << device << " paused";
        }
        else
        {
            s_pausedDevices.erase(device);
            s_farm->resumeMiner((unsigned)i);
            cnote << "GPU " << device << " resumed";
        }
        return 0;
    }
    return 1;
}

FDCXMINER_EXPORT void FDCXMINER_CALL fdcxminer_shutdown(void)
{
    lock_guard<mutex> l(s_lock);

    if (s_farm || s_pool)
    {
        endSession();
        cnote << "Terminated!";
    }

    if (!s_ioThread.joinable())
        return;

    // the stats timer belongs to the network thread, it goes there
    promise<void> done;
    boost::asio::post(g_io_service, [&done] {
        s_statsTimer.reset();
        done.set_value();
    });
    done.get_future().wait();

    s_work.reset();
    g_io_service.stop();
    s_ioThread.join();
}

FDCXMINER_EXPORT void FDCXMINER_CALL fdcxminer_set_lowcpu(int lowcpu)
{
    s_lowCpu = lowcpu != 0;
    cnote << (lowcpu ? "Low-CPU pacing on" : "Low-CPU pacing off");
}

FDCXMINER_EXPORT void FDCXMINER_CALL fdcxminer_set_usage(int percent)
{
    const unsigned usage = (unsigned)min(max(percent, (int)CL_USAGE_MIN), (int)CL_USAGE_MAX);
    if (s_usage.exchange(usage) != usage)
        cnote << "GPU usage " << usage << "%";
}

FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_gpus(fdcxminer_gpu_t* list, int count)
{
    lock_guard<mutex> l(s_statsLock);
    for (int i = 0; list && i < count && i < (int)s_gpus.size(); i++)
        list[i] = s_gpus[i];
    return (int)s_gpus.size();
}

}  // extern "C"
