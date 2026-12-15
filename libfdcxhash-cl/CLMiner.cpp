/// OpenCL miner implementation.
///
/// @file
/// @copyright GNU General Public License

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <thread>

#include <libcore/Farm.h>

#include "CLMiner.h"
#include "fdcxhash_cl.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

// Sleeps of the GPU loop. Low-CPU pacing: sleep most of the (true, GPU-profiled) kernel time
// before the blocking read, so the driver's busy-wait window is short. Usage below 100%: rest
// between launches. Windows needs a high-resolution timer because std::this_thread::sleep_for
// rounds to the ~15.6 ms system tick. Every mining thread has a Sleeper of its own: one firing
// of a timer wakes one waiting thread only.
#if defined(_WIN32)
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#endif
namespace
{
class Sleeper
{
public:
    Sleeper() = default;
    Sleeper(Sleeper const&) = delete;
    Sleeper& operator=(Sleeper const&) = delete;

#if defined(_WIN32)
    ~Sleeper()
    {
        if (m_timer)
            CloseHandle(m_timer);
    }
#endif

    void sleepMs(double ms)
    {
        if (ms <= 0.0)
            return;
#if defined(_WIN32)
        if (!m_timer)
            m_timer = CreateWaitableTimerExW(
                nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (m_timer)
        {
            LARGE_INTEGER due;
            due.QuadPart = -(LONGLONG)(ms * 10000.0);  // relative, 100 ns units
            if (SetWaitableTimer(m_timer, &due, 0, nullptr, nullptr, FALSE))
            {
                WaitForSingleObject(m_timer, INFINITE);
                return;
            }
        }
#endif
        std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(ms));
    }

private:
#if defined(_WIN32)
    HANDLE m_timer = nullptr;
#endif
};
}  // namespace

using namespace dev;
using namespace fdcx;

namespace dev
{
namespace fdcx
{

struct CLChannel : public LogChannel
{
    static const char* name() { return FdcxOrange "cl"; }
    static const int verbosity = 2;
    static const bool debug = false;
};
#define cllog clog(CLChannel)

/**
 * Returns the name of a numerical cl_int error
 * Takes constants from CL/cl.h and returns them in a readable format
 */
static const char* strClError(cl_int err)
{
    switch (err)
    {
    case CL_SUCCESS:
        return "CL_SUCCESS";
    case CL_DEVICE_NOT_FOUND:
        return "CL_DEVICE_NOT_FOUND";
    case CL_DEVICE_NOT_AVAILABLE:
        return "CL_DEVICE_NOT_AVAILABLE";
    case CL_COMPILER_NOT_AVAILABLE:
        return "CL_COMPILER_NOT_AVAILABLE";
    case CL_MEM_OBJECT_ALLOCATION_FAILURE:
        return "CL_MEM_OBJECT_ALLOCATION_FAILURE";
    case CL_OUT_OF_RESOURCES:
        return "CL_OUT_OF_RESOURCES";
    case CL_OUT_OF_HOST_MEMORY:
        return "CL_OUT_OF_HOST_MEMORY";
    case CL_PROFILING_INFO_NOT_AVAILABLE:
        return "CL_PROFILING_INFO_NOT_AVAILABLE";
    case CL_MEM_COPY_OVERLAP:
        return "CL_MEM_COPY_OVERLAP";
    case CL_IMAGE_FORMAT_MISMATCH:
        return "CL_IMAGE_FORMAT_MISMATCH";
    case CL_IMAGE_FORMAT_NOT_SUPPORTED:
        return "CL_IMAGE_FORMAT_NOT_SUPPORTED";
    case CL_BUILD_PROGRAM_FAILURE:
        return "CL_BUILD_PROGRAM_FAILURE";
    case CL_MAP_FAILURE:
        return "CL_MAP_FAILURE";
    case CL_MISALIGNED_SUB_BUFFER_OFFSET:
        return "CL_MISALIGNED_SUB_BUFFER_OFFSET";
    case CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST:
        return "CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST";

#ifdef CL_VERSION_1_2
    case CL_COMPILE_PROGRAM_FAILURE:
        return "CL_COMPILE_PROGRAM_FAILURE";
    case CL_LINKER_NOT_AVAILABLE:
        return "CL_LINKER_NOT_AVAILABLE";
    case CL_LINK_PROGRAM_FAILURE:
        return "CL_LINK_PROGRAM_FAILURE";
    case CL_DEVICE_PARTITION_FAILED:
        return "CL_DEVICE_PARTITION_FAILED";
    case CL_KERNEL_ARG_INFO_NOT_AVAILABLE:
        return "CL_KERNEL_ARG_INFO_NOT_AVAILABLE";
#endif  // CL_VERSION_1_2

    case CL_INVALID_VALUE:
        return "CL_INVALID_VALUE";
    case CL_INVALID_DEVICE_TYPE:
        return "CL_INVALID_DEVICE_TYPE";
    case CL_INVALID_PLATFORM:
        return "CL_INVALID_PLATFORM";
    case CL_INVALID_DEVICE:
        return "CL_INVALID_DEVICE";
    case CL_INVALID_CONTEXT:
        return "CL_INVALID_CONTEXT";
    case CL_INVALID_QUEUE_PROPERTIES:
        return "CL_INVALID_QUEUE_PROPERTIES";
    case CL_INVALID_COMMAND_QUEUE:
        return "CL_INVALID_COMMAND_QUEUE";
    case CL_INVALID_HOST_PTR:
        return "CL_INVALID_HOST_PTR";
    case CL_INVALID_MEM_OBJECT:
        return "CL_INVALID_MEM_OBJECT";
    case CL_INVALID_IMAGE_FORMAT_DESCRIPTOR:
        return "CL_INVALID_IMAGE_FORMAT_DESCRIPTOR";
    case CL_INVALID_IMAGE_SIZE:
        return "CL_INVALID_IMAGE_SIZE";
    case CL_INVALID_SAMPLER:
        return "CL_INVALID_SAMPLER";
    case CL_INVALID_BINARY:
        return "CL_INVALID_BINARY";
    case CL_INVALID_BUILD_OPTIONS:
        return "CL_INVALID_BUILD_OPTIONS";
    case CL_INVALID_PROGRAM:
        return "CL_INVALID_PROGRAM";
    case CL_INVALID_PROGRAM_EXECUTABLE:
        return "CL_INVALID_PROGRAM_EXECUTABLE";
    case CL_INVALID_KERNEL_NAME:
        return "CL_INVALID_KERNEL_NAME";
    case CL_INVALID_KERNEL_DEFINITION:
        return "CL_INVALID_KERNEL_DEFINITION";
    case CL_INVALID_KERNEL:
        return "CL_INVALID_KERNEL";
    case CL_INVALID_ARG_INDEX:
        return "CL_INVALID_ARG_INDEX";
    case CL_INVALID_ARG_VALUE:
        return "CL_INVALID_ARG_VALUE";
    case CL_INVALID_ARG_SIZE:
        return "CL_INVALID_ARG_SIZE";
    case CL_INVALID_KERNEL_ARGS:
        return "CL_INVALID_KERNEL_ARGS";
    case CL_INVALID_WORK_DIMENSION:
        return "CL_INVALID_WORK_DIMENSION";
    case CL_INVALID_WORK_GROUP_SIZE:
        return "CL_INVALID_WORK_GROUP_SIZE";
    case CL_INVALID_WORK_ITEM_SIZE:
        return "CL_INVALID_WORK_ITEM_SIZE";
    case CL_INVALID_GLOBAL_OFFSET:
        return "CL_INVALID_GLOBAL_OFFSET";
    case CL_INVALID_EVENT_WAIT_LIST:
        return "CL_INVALID_EVENT_WAIT_LIST";
    case CL_INVALID_EVENT:
        return "CL_INVALID_EVENT";
    case CL_INVALID_OPERATION:
        return "CL_INVALID_OPERATION";
    case CL_INVALID_GL_OBJECT:
        return "CL_INVALID_GL_OBJECT";
    case CL_INVALID_BUFFER_SIZE:
        return "CL_INVALID_BUFFER_SIZE";
    case CL_INVALID_MIP_LEVEL:
        return "CL_INVALID_MIP_LEVEL";
    case CL_INVALID_GLOBAL_WORK_SIZE:
        return "CL_INVALID_GLOBAL_WORK_SIZE";
    case CL_INVALID_PROPERTY:
        return "CL_INVALID_PROPERTY";

#ifdef CL_VERSION_1_2
    case CL_INVALID_IMAGE_DESCRIPTOR:
        return "CL_INVALID_IMAGE_DESCRIPTOR";
    case CL_INVALID_COMPILER_OPTIONS:
        return "CL_INVALID_COMPILER_OPTIONS";
    case CL_INVALID_LINKER_OPTIONS:
        return "CL_INVALID_LINKER_OPTIONS";
    case CL_INVALID_DEVICE_PARTITION_COUNT:
        return "CL_INVALID_DEVICE_PARTITION_COUNT";
#endif  // CL_VERSION_1_2

#ifdef CL_VERSION_2_0
    case CL_INVALID_PIPE_SIZE:
        return "CL_INVALID_PIPE_SIZE";
    case CL_INVALID_DEVICE_QUEUE:
        return "CL_INVALID_DEVICE_QUEUE";
#endif  // CL_VERSION_2_0

#ifdef CL_VERSION_2_2
    case CL_INVALID_SPEC_ID:
        return "CL_INVALID_SPEC_ID";
    case CL_MAX_SIZE_RESTRICTION_EXCEEDED:
        return "CL_MAX_SIZE_RESTRICTION_EXCEEDED";
#endif  // CL_VERSION_2_2
    }

    return "Unknown CL error encountered";
}

/**
 * Prints cl::Errors in a uniform way
 * @param msg text prepending the error message
 * @param clerr cl:Error object
 *
 * Prints errors in the format:
 *      msg: what(), string err() (numeric err())
 */
static std::string ethCLErrorHelper(const char* msg, cl::Error const& clerr)
{
    std::ostringstream osstream;
    osstream << msg << ": " << clerr.what() << ": " << strClError(clerr.err()) << " ("
             << clerr.err() << ")";
    return osstream.str();
}

namespace
{
std::vector<cl::Platform> getPlatforms()
{
    vector<cl::Platform> platforms;
    try
    {
        cl::Platform::get(&platforms);
    }
    catch (cl::Error const& err)
    {
#if defined(CL_PLATFORM_NOT_FOUND_KHR)
        if (err.err() == CL_PLATFORM_NOT_FOUND_KHR)
            cwarn << "No OpenCL platforms found";
        else
#endif
            cwarn << "OpenCL error : " << err.what();
    }
    return platforms;
}

std::vector<cl::Device> getDevices(
    std::vector<cl::Platform> const& _platforms, unsigned _platformId)
{
    vector<cl::Device> devices;
    size_t platform_num = min<size_t>(_platformId, _platforms.size() - 1);
    try
    {
        _platforms[platform_num].getDevices(
            CL_DEVICE_TYPE_GPU | CL_DEVICE_TYPE_ACCELERATOR, &devices);
    }
    catch (cl::Error const& err)
    {
        // if simply no devices found return empty vector
        if (err.err() != CL_DEVICE_NOT_FOUND)
            throw err;
    }
    return devices;
}

}  // namespace

}  // namespace fdcx
}  // namespace dev

CLMiner::CLMiner(unsigned _index, CLSettings _settings, DeviceDescriptor& _device)
  : Miner("cl-", _index), m_settings(_settings)
{
    m_deviceDescriptor = _device;
    m_settings.localWorkSize = ((m_settings.localWorkSize + 7) / 8) * 8;
    m_settings.globalWorkSize = m_settings.localWorkSize * m_settings.globalWorkSizeMultiplier;
}

CLMiner::~CLMiner()
{
    DEV_BUILD_LOG_PROGRAMFLOW(cllog, "cl-" << m_index << " CLMiner::~CLMiner() begin");
    stopWorking();
    kick_miner();
    DEV_BUILD_LOG_PROGRAMFLOW(cllog, "cl-" << m_index << " CLMiner::~CLMiner() end");
}

// FDCXHash search results buffer (see fdcxhash.cl `search`): 16 x uint32 =
// out[0] = solution count, out[1..15] = candidate nonces.

unsigned CLMiner::currentUsage() const
{
    // A host program may change it while mining, a launch reads it once
    const unsigned usage = m_settings.usageLive ?
                               m_settings.usageLive->load(std::memory_order_relaxed) :
                               m_settings.usage;
    return std::min(std::max(usage, CL_USAGE_MIN), CL_USAGE_MAX);
}

void CLMiner::workLoop()
{
    uint32_t zero = 0;  // to reset the results count between runs

    // Cooperative kernel: COOP threads per hash. MUST match `#define COOP` in fdcxhash.cl.
    const uint32_t COOP = 4;

    uint64_t startNonce = 0;

    // Nonces of this miner's range of the current job not searched yet; asked: the job with
    // the next extranonce was asked for
    uint64_t rangeLeft = 0;
    bool rangeAsked = false;

    // The work package currently processed by GPU.
    WorkPackage current;

    // Pacing (default): launches run back-to-back — each iteration does a
    // blocking read of the previous kernel's results (the in-order queue is the sync
    // point) then immediately enqueues the next kernel, so the GPU is never idle. No
    // sleep: idle gaps make the driver downclock (severe on headless WDDM / Blackwell),
    // and a wall-clock-derived sleep ratchets itself upward. Costs ~1 CPU core.
    //
    // lowCpu (--cl-low-cpu, or the library's switch): sleep ~90% of the previous kernel's TRUE GPU time (from event profiling,
    // not wall-clock — no ratchet) before the blocking read, so the driver busy-waits only
    // briefly. ~6% CPU; wakes just before the kernel ends so the GPU barely idles.
    cl::Event searchEvent;
    bool havePending = false;
    double lastKernelMs = 0.0;
    Sleeper sleeper;

    // usage (--cl-usage, or the library's setting): below 100% the GPU rests after each launch, so it
    // works that share of the time. A launch is timed from its enqueue to its results; the queue is
    // empty at both ends, so the rest itself is never in the measured time. At 100% nothing rests.
    const double REST_MAX_MS = 10000.0;  // a PC that slept during a launch measures hours
    std::chrono::steady_clock::time_point launchedAt;
    bool launched = false;

    if (!initDevice())
    return;

    try
    {
        while (!shouldStop())
        {
            // A host program may switch pacing while mining, a launch reads it once
            const bool lowCpu = m_settings.lowCpuLive ?
                                    m_settings.lowCpuLive->load(std::memory_order_relaxed) :
                                    m_settings.lowCpu;
            const unsigned usage = currentUsage();

            // Read results from the previous kernel run: out[0]=count, out[1..15]=nonces.
            // The blocking read waits for that kernel to finish (in-order queue).
            uint32_t results[16] = {0};

            // Report candidate nonces of that run; the host re-verifies in Farm::eval.
            auto reportResults = [&]() {
                uint32_t count = results[0];
                if (count > 15)
                    count = 15;
                for (uint32_t i = 0; i < count; i++)
                {
                    uint64_t nonce = results[1 + i];
                    if (nonce != m_lastNonce)
                    {
                        m_lastNonce = nonce;
                        Farm::f().submitProof(Solution{
                            nonce, h256(), current, std::chrono::steady_clock::now(), m_index});
                        cllog << FdcxWhite << "Job: " << current.header.abridged() << " Sol: 0x"
                              << toHex(nonce) << FdcxReset;
                    }
                }
                results[0] = 0;
            };

            if (m_queue.size())
            {
                // Idle most of the expected kernel time; the blocking read waits the rest.
                if (lowCpu && havePending && lastKernelMs > 0.2)
                    sleeper.sleepMs(lastKernelMs * 0.9);
                m_queue[0].enqueueReadBuffer(m_searchBuffer[0], CL_TRUE, 0, 64, results);
                if (lowCpu && havePending)
                {
                    // True GPU execution time of the launch we just waited on (ns -> ms).
                    cl_ulong t0 = searchEvent.getProfilingInfo<CL_PROFILING_COMMAND_START>();
                    cl_ulong t1 = searchEvent.getProfilingInfo<CL_PROFILING_COMMAND_END>();
                    lastKernelMs = (double)(t1 - t0) / 1.0e6;
                    havePending = false;
                }
                if (results[0])
                    m_queue[0].enqueueWriteBuffer(
                        m_searchBuffer[0], CL_FALSE, 0, sizeof(uint32_t), &zero);

                if (launched && usage < 100)
                {
                    const auto done = std::chrono::steady_clock::now();
                    const double workMs =
                        std::chrono::duration<double, std::milli>(done - launchedAt).count();
                    const double restMs =
                        std::min(workMs * (100 - usage) / usage, REST_MAX_MS);

                    // Solutions do not wait for the end of the rest
                    reportResults();

                    // In short steps: a stop or another usage ends the rest early
                    while (!shouldStop() && currentUsage() == usage)
                    {
                        const double leftMs =
                            restMs - std::chrono::duration<double, std::milli>(
                                         std::chrono::steady_clock::now() - done)
                                         .count();
                        if (leftMs <= 0.0)
                            break;
                        sleeper.sleepMs(std::min(leftMs, 100.0));
                    }
                }
                launched = false;
            }

            // Wait for work or 3 seconds (whichever the first)
            const WorkPackage w = work();
            if (!w)
            {
                boost::system_time const timeout =
                    boost::get_system_time() + boost::posix_time::seconds(3);
                boost::mutex::scoped_lock l(x_work);
                m_new_work_signal.timed_wait(l, timeout);
                continue;
            }

            // w.header (h256) is the per-job id used for change detection; w.header80 is
            // the actual 80-byte block header the GPU hashes.
            if (current.header != w.header)
            {
                if (current.epoch != w.epoch)
                {
                    m_abortqueue.clear();

                    if (!initEpoch())
                        break;  // This will simply exit the thread

                    havePending = false;  // queue rebuilt: no launch in flight
                    m_abortqueue.push_back(cl::CommandQueue(m_context[0], m_device));
                }

                // Upper 64 bits of the boundary (matches the kernel's big-endian top-64 filter).
                const uint64_t target = (uint64_t)(u64)((u256)w.boundary >> 192);

                startNonce = w.startNonce;

                // The kernel takes 32-bit nonces, the farm splits them among its miners
                rangeLeft = (uint64_t)1 << std::min(Farm::f().get_segment_width(), 32u);
                rangeAsked = false;

                // Upload the 80-byte header and zero the results count.
                m_queue[0].enqueueWriteBuffer(m_header[0], CL_FALSE, 0, 80, w.header80.data());
                m_queue[0].enqueueWriteBuffer(
                    m_searchBuffer[0], CL_FALSE, 0, sizeof(uint32_t), &zero);

                m_searchKernel.setArg(8, target);

#ifdef DEV_BUILD
                if (g_logOptions & LOG_SWITCH)
                    cllog << "Switch time: "
                          << std::chrono::duration_cast<std::chrono::microseconds>(
                                 std::chrono::steady_clock::now() - m_workSwitchStart)
                                 .count()
                          << " us.";
#endif
            }

            // COOP work-items per hash, so a launch covers globalWorkSize/COOP nonces.
            const uint64_t launchNonces = m_settings.globalWorkSize / COOP;

            // A launch past the end of the range would search nonces of the next miner, or its
            // own again after the 32-bit wrap: ask once for the job with the next extranonce and
            // wait for it. Short waits, a new job may come between the check and the wait.
            if (rangeLeft < launchNonces)
            {
                reportResults();
                if (!rangeAsked)
                {
                    rangeAsked = true;
                    Farm::f().nonceRangeDone(w.header);
                }
                boost::system_time const timeout =
                    boost::get_system_time() + boost::posix_time::milliseconds(100);
                boost::mutex::scoped_lock l(x_work);
                m_new_work_signal.timed_wait(l, timeout);
                continue;
            }

            // Run the kernel (arg 0 = start nonce; header/dag/results are persistent args).
            m_searchKernel.setArg(0, (uint32_t)startNonce);
            launchedAt = std::chrono::steady_clock::now();
            launched = true;
            if (lowCpu)
            {
                m_queue[0].enqueueNDRangeKernel(m_searchKernel, cl::NullRange,
                    m_settings.globalWorkSize, m_settings.localWorkSize, nullptr, &searchEvent);
                havePending = true;
                // The GPU begins now; without this a driver may hold the launch until the read after the sleep
                m_queue[0].flush();
            }
            else
                m_queue[0].enqueueNDRangeKernel(m_searchKernel, cl::NullRange,
                    m_settings.globalWorkSize, m_settings.localWorkSize);

            // Solutions of the previous run, while the GPU works on the next one
            reportResults();

            current = w;  // kernel now processing newest work
            current.startNonce = startNonce;
            startNonce += launchNonces;
            rangeLeft -= launchNonces;
            updateHashRate((uint32_t)launchNonces, 1);
        }

        if (m_queue.size())
            m_queue[0].finish();

        clear_buffer();
    }
    catch (cl::Error const& _e)
    {
        string _what = ethCLErrorHelper("OpenCL Error", _e);
        clear_buffer();
        throw std::runtime_error(_what);
    }
}

void CLMiner::kick_miner()
{
    // The FDCXHash search kernel has no abort flag; it runs a fixed NDRange per launch.
    m_new_work_signal.notify_one();
}

void CLMiner::enumDevices(std::map<string, DeviceDescriptor>& _DevicesCollection)
{
    // Load available platforms
    vector<cl::Platform> platforms = getPlatforms();
    if (platforms.empty())
        return;

    unsigned int dIdx = 0;
    for (unsigned int pIdx = 0; pIdx < platforms.size(); pIdx++)
    {
        std::string platformName = platforms.at(pIdx).getInfo<CL_PLATFORM_NAME>();
        ClPlatformTypeEnum platformType = ClPlatformTypeEnum::Unknown;
        if (platformName == "AMD Accelerated Parallel Processing")
            platformType = ClPlatformTypeEnum::Amd;
        else if (platformName == "Clover" || platformName == "Intel Gen OCL Driver")
            platformType = ClPlatformTypeEnum::Clover;
        else if (platformName == "NVIDIA CUDA")
            platformType = ClPlatformTypeEnum::Nvidia;
        else if (platformName.find("Intel") != string::npos)
            platformType = ClPlatformTypeEnum::Intel;
        else if (platformName == "Apple")
            platformType = ClPlatformTypeEnum::Apple;
        else
        {
            cwarn << "Unrecognized platform " << platformName;
            continue;
        }


        std::string platformVersion = platforms.at(pIdx).getInfo<CL_PLATFORM_VERSION>();
        unsigned int platformVersionMajor = std::stoi(platformVersion.substr(7, 1));
        unsigned int platformVersionMinor = std::stoi(platformVersion.substr(9, 1));

        dIdx = 0;
        vector<cl::Device> devices = getDevices(platforms, pIdx);
        for (auto const& device : devices)
        {
            DeviceTypeEnum clDeviceType = DeviceTypeEnum::Unknown;
            cl_device_type detectedType = device.getInfo<CL_DEVICE_TYPE>();
            if (detectedType == CL_DEVICE_TYPE_GPU)
                clDeviceType = DeviceTypeEnum::Gpu;
            else if (detectedType == CL_DEVICE_TYPE_CPU)
                clDeviceType = DeviceTypeEnum::Cpu;
            else if (detectedType == CL_DEVICE_TYPE_ACCELERATOR)
                clDeviceType = DeviceTypeEnum::Accelerator;

            string uniqueId;
            DeviceDescriptor deviceDescriptor;

            if (clDeviceType == DeviceTypeEnum::Gpu && platformType == ClPlatformTypeEnum::Nvidia)
            {
                cl_int bus_id, slot_id;
                if (clGetDeviceInfo(device.get(), 0x4008, sizeof(bus_id), &bus_id, NULL) ==
                        CL_SUCCESS &&
                    clGetDeviceInfo(device.get(), 0x4009, sizeof(slot_id), &slot_id, NULL) ==
                        CL_SUCCESS)
                {
                    std::ostringstream s;
                    s << setfill('0') << setw(2) << hex << bus_id << ":" << setw(2)
                      << (unsigned int)(slot_id >> 3) << "." << (unsigned int)(slot_id & 0x7);
                    uniqueId = s.str();
                }
            }
            else if (clDeviceType == DeviceTypeEnum::Gpu &&
                     (platformType == ClPlatformTypeEnum::Amd ||
                         platformType == ClPlatformTypeEnum::Clover))
            {
                cl_char t[24];
                if (clGetDeviceInfo(device.get(), 0x4037, sizeof(t), &t, NULL) == CL_SUCCESS)
                {
                    std::ostringstream s;
                    s << setfill('0') << setw(2) << hex << (unsigned int)(t[21]) << ":" << setw(2)
                      << (unsigned int)(t[22]) << "." << (unsigned int)(t[23]);
                    uniqueId = s.str();
                }
            }
            else if (clDeviceType == DeviceTypeEnum::Gpu && platformType == ClPlatformTypeEnum::Intel)
            {
                std::ostringstream s;
                s << "Intel GPU " << pIdx << "." << dIdx;
                uniqueId = s.str();

            }
            else if (clDeviceType == DeviceTypeEnum::Gpu && platformType == ClPlatformTypeEnum::Apple)
            {
                std::ostringstream s;
                s << "Apple GPU " << pIdx << "." << dIdx;
                uniqueId = s.str();
            }
            else if (clDeviceType == DeviceTypeEnum::Cpu)
            {
                std::ostringstream s;
                s << "CPU:" << setfill('0') << setw(2) << hex << (pIdx + dIdx);
                uniqueId = s.str();
            }
            else
            {
                // We're not prepared (yet) to handle other platforms or types
                ++dIdx;
                continue;
            }

           if (_DevicesCollection.find(uniqueId) != _DevicesCollection.end())
                deviceDescriptor = _DevicesCollection[uniqueId];
            else
                deviceDescriptor = DeviceDescriptor();

            // Fill the blanks by OpenCL means
            deviceDescriptor.name = device.getInfo<CL_DEVICE_NAME>();
            deviceDescriptor.type = clDeviceType;
            deviceDescriptor.uniqueId = uniqueId;
            deviceDescriptor.clDetected = true;
            deviceDescriptor.clPlatformId = pIdx;
            deviceDescriptor.clPlatformName = platformName;
            deviceDescriptor.clPlatformType = platformType;
            deviceDescriptor.clPlatformVersion = platformVersion;
            deviceDescriptor.clPlatformVersionMajor = platformVersionMajor;
            deviceDescriptor.clPlatformVersionMinor = platformVersionMinor;
            deviceDescriptor.clDeviceOrdinal = dIdx;

            deviceDescriptor.clName = deviceDescriptor.name;

            // AMD names the chip (gfx1036) in CL_DEVICE_NAME; its board name is the one users know
            if (platformType == ClPlatformTypeEnum::Amd)
            {
                char board[256] = {0};
                if (clGetDeviceInfo(device.get(), 0x4038 /* CL_DEVICE_BOARD_NAME_AMD */,
                        sizeof(board) - 1, board, NULL) == CL_SUCCESS &&
                    board[0])
                    deviceDescriptor.name = board;
            }
            deviceDescriptor.clDeviceVersion = device.getInfo<CL_DEVICE_VERSION>();
            deviceDescriptor.clDeviceVersionMajor =
                std::stoi(deviceDescriptor.clDeviceVersion.substr(7, 1));
            deviceDescriptor.clDeviceVersionMinor =
                std::stoi(deviceDescriptor.clDeviceVersion.substr(9, 1));
            deviceDescriptor.totalMemory = device.getInfo<CL_DEVICE_GLOBAL_MEM_SIZE>();
            // Integrated GPUs share system RAM (no real VRAM) -> ~0 h/s on the 4.83 GB DAG.
            // Apple Silicon GPUs share their fast unified memory and are the only GPU of the Mac.
            deviceDescriptor.clDeviceIntegrated =
                platformType != ClPlatformTypeEnum::Apple &&
                device.getInfo<CL_DEVICE_HOST_UNIFIED_MEMORY>() != CL_FALSE;
            deviceDescriptor.clMaxMemAlloc = device.getInfo<CL_DEVICE_MAX_MEM_ALLOC_SIZE>();
            deviceDescriptor.clMaxWorkGroup = device.getInfo<CL_DEVICE_MAX_WORK_GROUP_SIZE>();
            deviceDescriptor.clMaxComputeUnits = device.getInfo<CL_DEVICE_MAX_COMPUTE_UNITS>();

            // Apparently some 36 CU devices return a bogus 14!!!
            deviceDescriptor.clMaxComputeUnits =
                deviceDescriptor.clMaxComputeUnits == 14 ? 36 : deviceDescriptor.clMaxComputeUnits;

            // Is it an NVIDIA card ?
            if (platformType == ClPlatformTypeEnum::Nvidia)
            {
                size_t siz;
                clGetDeviceInfo(device.get(), CL_DEVICE_COMPUTE_CAPABILITY_MAJOR_NV,
                    sizeof(deviceDescriptor.clNvComputeMajor), &deviceDescriptor.clNvComputeMajor,
                    &siz);
                clGetDeviceInfo(device.get(), CL_DEVICE_COMPUTE_CAPABILITY_MINOR_NV,
                    sizeof(deviceDescriptor.clNvComputeMinor), &deviceDescriptor.clNvComputeMinor,
                    &siz);
                deviceDescriptor.clNvCompute = to_string(deviceDescriptor.clNvComputeMajor) + "." +
                                               to_string(deviceDescriptor.clNvComputeMinor);
            }

            // Upsert Devices Collection
            _DevicesCollection[uniqueId] = deviceDescriptor;
            ++dIdx;

        }
    }

}

bool CLMiner::initDevice()
{

    // LookUp device
    // Load available platforms
    vector<cl::Platform> platforms = getPlatforms();
    if (platforms.empty())
        return false;

    vector<cl::Device> devices = getDevices(platforms, m_deviceDescriptor.clPlatformId);
    if (devices.empty())
        return false;

    m_device = devices.at(m_deviceDescriptor.clDeviceOrdinal);

    // Set Hardware Monitor Info
    if (m_deviceDescriptor.clPlatformType == ClPlatformTypeEnum::Nvidia)
    {
        m_hwmoninfo.deviceType = HwMonitorInfoType::NVIDIA;
        m_hwmoninfo.devicePciId = m_deviceDescriptor.uniqueId;
        m_hwmoninfo.deviceIndex = -1;  // Will be later on mapped by nvml (see Farm() constructor)
    }
    else if (m_deviceDescriptor.clPlatformType == ClPlatformTypeEnum::Amd)
    {
        m_hwmoninfo.deviceType = HwMonitorInfoType::AMD;
        m_hwmoninfo.devicePciId = m_deviceDescriptor.uniqueId;
        m_hwmoninfo.deviceIndex = -1;  // Will be later on mapped by nvml (see Farm() constructor)
    }
    else if (m_deviceDescriptor.clPlatformType == ClPlatformTypeEnum::Clover)
    {
        m_hwmoninfo.deviceType = HwMonitorInfoType::UNKNOWN;
        m_hwmoninfo.devicePciId = m_deviceDescriptor.uniqueId;
        m_hwmoninfo.deviceIndex = -1;  // Will be later on mapped by nvml (see Farm() constructor)
    }
    else if (m_deviceDescriptor.clPlatformType == ClPlatformTypeEnum::Intel ||
             m_deviceDescriptor.clPlatformType == ClPlatformTypeEnum::Apple)
    {
        m_hwmoninfo.deviceType = HwMonitorInfoType::UNKNOWN;
        m_hwmoninfo.devicePciId = m_deviceDescriptor.uniqueId;
        m_hwmoninfo.deviceIndex = -1;  // Will be later on mapped by nvml (see Farm() constructor)
    }
    else
    {
        // Don't know what to do with this
        cllog << "Unrecognized Platform";
        return false;
    }
    if (m_deviceDescriptor.clPlatformVersionMajor == 1 &&
        (m_deviceDescriptor.clPlatformVersionMinor == 0 ||
            m_deviceDescriptor.clPlatformVersionMinor == 1))
    {
        if (m_deviceDescriptor.clPlatformType == ClPlatformTypeEnum::Clover)
        {
            cllog
                << "OpenCL " << m_deviceDescriptor.clPlatformVersion
                << " not supported, but platform Clover might work nevertheless. USE AT OWN RISK!";
        }
        else
        {
            cllog << "OpenCL " << m_deviceDescriptor.clPlatformVersion
                  << " not supported. Minimum required version is 1.2";
            throw new std::runtime_error("OpenCL 1.2 required");
        }
    }

    ostringstream s;
    s << "Using Device : " << m_deviceDescriptor.uniqueId << " " << m_deviceDescriptor.clName;

    if (!m_deviceDescriptor.clNvCompute.empty())
        s << " (Compute " + m_deviceDescriptor.clNvCompute + ")";
    else
        s << " " << m_deviceDescriptor.clDeviceVersion;

    s << " Memory : " << dev::getFormattedMemory((double)m_deviceDescriptor.totalMemory);
    s << " (" << m_deviceDescriptor.totalMemory << " B)";
    cllog << s.str();

    if ((m_deviceDescriptor.clPlatformType == ClPlatformTypeEnum::Amd) &&
        (m_deviceDescriptor.clMaxComputeUnits != 36))
    {
        m_settings.globalWorkSize =
            (m_settings.globalWorkSize * m_deviceDescriptor.clMaxComputeUnits) / 36;
        // make sure that global work size is evenly divisible by the local workgroup size
        if (m_settings.globalWorkSize % m_settings.localWorkSize != 0)
            m_settings.globalWorkSize =
                ((m_settings.globalWorkSize / m_settings.localWorkSize) + 1) *
                m_settings.localWorkSize;
        cnote << "Adjusting CL work multiplier for " << m_deviceDescriptor.clMaxComputeUnits
              << " CUs. Adjusted work multiplier: "
              << m_settings.globalWorkSize / m_settings.localWorkSize;
    }


    return true;

}

bool CLMiner::initEpoch_internal()
{
    auto startInit = std::chrono::steady_clock::now();
    size_t RequiredMemory = (m_epochContext.dagSize);

    // Release the pause flag if any
    resume(MinerPauseEnum::PauseDueToInsufficientMemory);
    resume(MinerPauseEnum::PauseDueToInitEpochError);

    // Check whether the current device has sufficient memory every time we recreate the dag
    if (m_deviceDescriptor.totalMemory < RequiredMemory)
    {
        cllog << "Epoch " << m_epochContext.epochNumber << " requires "
              << dev::getFormattedMemory((double)RequiredMemory) << " memory. Only "
              << dev::getFormattedMemory((double)m_deviceDescriptor.totalMemory)
              << " available on device.";
        pause(MinerPauseEnum::PauseDueToInsufficientMemory);
        return true;  // This will prevent to exit the thread and
                      // Eventually resume mining when changing coin or epoch (NiceHash)
    }

    cllog << "Generating split DAG + Light (total): "
          << dev::getFormattedMemory((double)RequiredMemory);

    try
    {

        char options[256] = {0};
#ifndef __clang__

        // Nvidia
        if (!m_deviceDescriptor.clNvCompute.empty())
        {
            int computeCapability =
                m_deviceDescriptor.clNvComputeMajor * 10 + m_deviceDescriptor.clNvComputeMinor;
            int maxregs = computeCapability >= 35 ? 72 : 63;
            snprintf(options, sizeof(options), "-cl-nv-maxrregcount=%d", maxregs);
        }

#endif
        // create context
        m_context.clear();
        m_context.push_back(cl::Context(vector<cl::Device>(&m_device, &m_device + 1)));
        m_queue.clear();
        // Profiling lets us read each kernel's true GPU time to pace the pre-read sleep;
        // pacing that can be switched while mining needs it from the start.
        if (m_settings.lowCpu || m_settings.lowCpuLive)
            m_queue.push_back(cl::CommandQueue(m_context[0], m_device, CL_QUEUE_PROFILING_ENABLE));
        else
            m_queue.push_back(cl::CommandQueue(m_context[0], m_device));


        m_dagItems = m_epochContext.dagNumItems;
        m_itemsPerBuf = (m_dagItems + 3) / 4;

        // patch source code
        // note: The kernels here are simply compiled version of the respective .cl kernels
        // into a byte array by bin2h.cmake. There is no need to load the file by hand in runtime
        // See libfdcxhash-cl/CMakeLists.txt: add_custom_command()
        // TODO: Just use C++ raw string literal.
        string code;

        cllog << "OpenCL kernel";
        code = string(fdcxhash_cl, fdcxhash_cl + sizeof(fdcxhash_cl));


        // create miner OpenCL program
        cl::Program::Sources sources{{code.data(), code.size()}};
        cl::Program program(m_context[0], sources);
        try
        {
            program.build({m_device}, options);
        }
        catch (cl::BuildError const& buildErr)
        {
            cwarn << "OpenCL kernel build log:\n"
                  << program.getBuildInfo<CL_PROGRAM_BUILD_LOG>(m_device);
            cwarn << "OpenCL kernel build error (" << buildErr.err() << "):\n" << buildErr.what();
            pause(MinerPauseEnum::PauseDueToInitEpochError);
            return true;
        }

        // create buffer for dag
        try
        {
            cllog << "Creating DAG buffer, size: "
                  << dev::getFormattedMemory((double)m_epochContext.dagSize)
                  << ", free: "
                  << dev::getFormattedMemory(
                         (double)(m_deviceDescriptor.totalMemory - RequiredMemory));
            // FDCXHash DAG: 4.83 GB of 128-byte items, split across 4 buffers so each
            // stays under NVIDIA's ~1/4-VRAM single-allocation cap. build_dag writes them.
            m_dag.clear();
            for (unsigned b = 0; b < 4; b++)
            {
                size_t cnt = m_itemsPerBuf;
                if ((size_t)b * m_itemsPerBuf + cnt > m_dagItems)
                    cnt = m_dagItems - (size_t)b * m_itemsPerBuf;
                m_dag.push_back(cl::Buffer(m_context[0], CL_MEM_READ_WRITE, cnt * 128));
            }
            cllog << "Creating light cache buffer, size: "
                  << dev::getFormattedMemory((double)m_epochContext.lightSize);
            m_light.clear();
            bool light_on_host = false;
            try
            {
                m_light.emplace_back(m_context[0], CL_MEM_READ_ONLY, m_epochContext.lightSize);
            }
            catch (cl::Error const& err)
            {
                if ((err.err() == CL_OUT_OF_RESOURCES) || (err.err() == CL_OUT_OF_HOST_MEMORY))
                {
                    // Ok, no room for light cache on GPU. Try allocating on host
                    clog(WarnChannel) << "No room on GPU, allocating light cache on host";
                    clog(WarnChannel) << "Generating DAG will take minutes instead of seconds";
                    light_on_host = true;
                }
                else
                    throw;
            }
            if (light_on_host)
            {
                m_light.emplace_back(m_context[0], CL_MEM_READ_ONLY | CL_MEM_ALLOC_HOST_PTR,
                    m_epochContext.lightSize);
                cllog << "WARNING: Generating DAG will take minutes, not seconds";
            }
            cllog << "Loading kernels";

            m_searchKernel = cl::Kernel(program, "search_coop");

            m_dagKernel = cl::Kernel(program, "build_dag");

            m_queue[0].enqueueWriteBuffer(
                m_light[0], CL_TRUE, 0, m_epochContext.lightSize, m_epochContext.lightCache);
        }
        catch (cl::Error const& err)
        {
            cwarn << ethCLErrorHelper("Creating DAG buffer failed", err);
            pause(MinerPauseEnum::PauseDueToInitEpochError);
            return true;
        }
        // create buffer for the 80-byte FDCX block header
        cllog << "Creating buffer for header.";
        m_header.clear();
        m_header.push_back(cl::Buffer(m_context[0], CL_MEM_READ_ONLY, 80));

        // create mining buffer (results = [count, up to 15 nonces] = 16 x uint32)
        cllog << "Creating mining buffer";
        m_searchBuffer.clear();
        m_searchBuffer.emplace_back(m_context[0], CL_MEM_READ_WRITE, 64);

        // search kernel persistent args: header, 4 DAG buffers, items_per_buf, dag_items, results
        m_searchKernel.setArg(1, m_header[0]);
        m_searchKernel.setArg(2, m_dag[0]);
        m_searchKernel.setArg(3, m_dag[1]);
        m_searchKernel.setArg(4, m_dag[2]);
        m_searchKernel.setArg(5, m_dag[3]);
        m_searchKernel.setArg(6, m_itemsPerBuf);
        m_searchKernel.setArg(7, m_dagItems);
        m_searchKernel.setArg(9, m_searchBuffer[0]);

        // build_dag args: 4 DAG buffers, items_per_buf, light cache, dag_items, cache_items
        m_dagKernel.setArg(1, m_dag[0]);
        m_dagKernel.setArg(2, m_dag[1]);
        m_dagKernel.setArg(3, m_dag[2]);
        m_dagKernel.setArg(4, m_dag[3]);
        m_dagKernel.setArg(5, m_itemsPerBuf);
        m_dagKernel.setArg(6, m_light[0]);
        m_dagKernel.setArg(7, m_dagItems);
        m_dagKernel.setArg(8, (uint32_t)(m_epochContext.lightSize / 64));

        // one work-item per full 1024-bit DAG item, staged to avoid TDR timeouts
        const uint32_t workItems = m_dagItems;
        const uint32_t chunk = 10000 * m_settings.localWorkSize;
        for (uint32_t start = 0; start < workItems; start += chunk)
        {
            uint32_t gw = (start + chunk > workItems) ? (workItems - start) : chunk;
            uint32_t gg = ((gw + m_settings.localWorkSize - 1) / m_settings.localWorkSize) *
                          m_settings.localWorkSize;
            m_dagKernel.setArg(0, start);
            m_queue[0].enqueueNDRangeKernel(
                m_dagKernel, cl::NullRange, gg, m_settings.localWorkSize);
            m_queue[0].finish();
        }

        auto dagTime = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startInit);
        cllog << dev::getFormattedMemory((double)m_epochContext.dagSize)
              << " of DAG data generated in "
              << dagTime.count() << " ms.";
    }
    catch (cl::Error const& err)
    {
        cllog << ethCLErrorHelper("OpenCL init failed", err);
        pause(MinerPauseEnum::PauseDueToInitEpochError);
        return false;
    }
    return true;
}
