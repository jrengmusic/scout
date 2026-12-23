#include "Sampler.h"

static constexpr int stopTimeoutMilliseconds { 60000 };
static constexpr int unitWeight { 1 };
static constexpr std::string_view countUnit { "count" };
static constexpr std::string_view threadName { "scout::Sampler" };

#if JAM_MAC || JAM_LINUX
#include <unistd.h>
static double getIntervalNanoseconds (int intervalMs)
{
    return jam::RelativeTime::milliseconds (intervalMs).inSeconds() * jam::Profiler::nanosecondsPerSecond;
}
#endif

#if JAM_MAC
#include <sys/sysctl.h>
#include <sys/kdebug.h>
#include <libproc.h>
#include <sys/proc_info.h>
#include <mach/mach_time.h>

static constexpr uint64_t timerAction { 1 };
static constexpr uint64_t switchAction { 2 };
static constexpr int recordCapacity { 1 << 20 };
static constexpr int readIntervalMs { 100 };
static constexpr int framesPerRecord { 4 };
static constexpr int kernelStackFlag { 1 << 3 };
static constexpr uint64_t userPendFlag { 1U << 1 };
static constexpr int timerCount { 1 };
static constexpr int on { 1 };
static constexpr int off { 0 };
static constexpr std::string_view kdebugName { "kdebug" };
static constexpr const char* kperfResetName { "kperf.reset" };
static constexpr const char* kperfSamplingName { "kperf.sampling" };

static constexpr uint32_t sampleStartEvent { 0x25000001 };
static constexpr uint32_t sampleEndEvent { 0x25000002 };
static constexpr uint32_t threadInfoEvent { 0x25010004 };
static constexpr uint32_t kernelHeaderEvent { 0x25020014 };
static constexpr uint32_t kernelFramesEvent { 0x2502000c };
static constexpr uint32_t userHeaderEvent { 0x25020018 };
static constexpr uint32_t userFramesEvent { 0x25020010 };
static constexpr uint32_t schedulerEvent { 0x01400000 };
static constexpr uint32_t lostEventsEvent { TRACE_LOST_EVENTS };

static constexpr int actionSlot { 0 };
static constexpr int processSlot { 1 };
static constexpr int frameCountSlot { 2 };
static constexpr int kernelSlot { 3 };
static constexpr int threadSlot { 4 };
static constexpr int firstFrameSlot { 5 };

static constexpr uint64_t threadInfoSampler { 1U << 0 };
static constexpr uint64_t kernelStackSampler { 1U << 2 };
static constexpr uint64_t userStackSampler { 1U << 3 };
static constexpr int traceEnableFlag { 0x001 };
static constexpr int64_t debugidFilterType { 4 };

static jam::Result setKernelValue (const char* name, const void* value, size_t size)
{
    if (sysctlbyname (name, nullptr, nullptr, const_cast<void*> (value), size) == 0)
        return jam::Result::ok();

    return jam::Result::fail (jam::String { name } + Id::diagnosticSeparator + std::strerror (errno));
}

static jam::Result setKernelValue (const char* name, int value)
{
    return setKernelValue (name, &value, sizeof (value));
}

static jam::Result setKernelValue (const char* name, std::initializer_list<uint64_t> values)
{
    return setKernelValue (name, values.begin(), values.size() * sizeof (uint64_t));
}

static int getKernelValue (const char* name)
{
    int value { 0 };
    size_t size { sizeof (value) };
    [[maybe_unused]] const auto isRead { sysctlbyname (name, &value, &size, nullptr, 0) == 0 };
    EXPECT (isRead);

    return value;
}

static jam::Result setKdebugValue (int operation, int value)
{
    int mib[] { CTL_KERN, KERN_KDEBUG, operation, value };

    if (sysctl (mib, std::size (mib), nullptr, nullptr, nullptr, 0) == 0)
        return jam::Result::ok();

    return jam::Result::fail (jam::String { kdebugName } + jam::String { operation } + Id::diagnosticSeparator + std::strerror (errno));
}

static jam::Result setTypeFilter()
{
    jam::BigInteger bitmap;
    bitmap.setRange (KDBG_EXTRACT_CSC (KDBG_CLASS_ENCODE (DBG_PERF, 0)), KDBG_SUBCLASS_MAX + 1, true);
    bitmap.setBit (KDBG_EXTRACT_CSC (KDBG_CLASS_ENCODE (DBG_MACH, DBG_MACH_SCHED)));

    auto filter (bitmap.toMemoryBlock());
    filter.setSize ((KDBG_CSC_MAX + 1) / CHAR_BIT, true);

    int mib[] { CTL_KERN, KERN_KDEBUG, KERN_KDSET_TYPEFILTER };
    size_t size { filter.getSize() };

    if (sysctl (mib, std::size (mib), filter.getData(), &size, nullptr, 0) == 0)
        return jam::Result::ok();

    return jam::Result::fail (jam::String { kdebugName } + jam::String { KERN_KDSET_TYPEFILTER } + Id::diagnosticSeparator + std::strerror (errno));
}

static jam::Result setSchedulerFilter()
{
    jam::MemoryOutputStream filter;
    filter.writeInt64 (debugidFilterType);
    filter.writeInt64 (0);
    filter.writeInt (schedulerEvent);

    return setKernelValue ("kperf.kdebug.filter", filter.getData(), filter.getDataSize());
}

static jam::Result setActionValues (int stackDepth)
{
    static constexpr uint64_t anyProcess { static_cast<uint64_t> (-1) };
    static constexpr uint64_t allSamplers { threadInfoSampler | kernelStackSampler | userStackSampler };

    const auto depth { static_cast<uint64_t> (stackDepth) };
    const std::array<std::pair<const char*, uint64_t>, 4> actionValues
    {{
        { "kperf.action.samplers", allSamplers },
        { "kperf.action.filter_by_pid", anyProcess },
        { "kperf.action.kcallstack_depth", depth },
        { "kperf.action.ucallstack_depth", depth }
    }};

    for (const auto action : { timerAction, switchAction })
        for (const auto& [name, value] : actionValues)
            if (const auto result { setKernelValue (name, { action, value }) }; not result.wasOk())
                return result;

    return jam::Result::ok();
}

static uint64_t getTimerTicks (int intervalMs)
{
    mach_timebase_info_data_t timebase {};
    mach_timebase_info (&timebase);

    return static_cast<uint64_t> (getIntervalNanoseconds (intervalMs) * timebase.denom / timebase.numer);
}

static jam::Result startSession (int intervalMs, int stackDepth)
{
    EXPECT (intervalMs >= Sampler::minimumIntervalMs);
    EXPECT (stackDepth >= Sampler::minimumStackDepth);
    EXPECT (stackDepth <= Sampler::maximumStackDepth);

    static constexpr uint64_t timerId { 0 };

    const std::array<jam::FixedSizeFunction<jam::Function::pointerCapacity, jam::Result()>, 13> sessionSteps
    {{
        [] { return setKernelValue (kperfResetName, on); },
        [] { return setKernelValue ("kperf.action.count", getKernelValue ("kperf.limits.max_action_count")); },
        [stackDepth] { return setActionValues (stackDepth); },
        [] { return setKernelValue ("kperf.timer.count", timerCount); },
        [intervalMs] { return setKernelValue ("kperf.timer.period", { timerId, getTimerTicks (intervalMs) }); },
        [] { return setKernelValue ("kperf.timer.action", { timerId, timerAction }); },
        [] { return setKernelValue ("kperf.kdebug.action", static_cast<int> (switchAction)); },
        [] { return setSchedulerFilter(); },
        [] { return setKdebugValue (KERN_KDSETBUF, recordCapacity); },
        [] { return setKdebugValue (KERN_KDSETUP, 0); },
        [] { return setTypeFilter(); },
        [] { return setKdebugValue (KERN_KDENABLE, traceEnableFlag); },
        [] { return setKernelValue (kperfSamplingName, on); }
    }};

    for (const auto& step : sessionSteps)
        if (const auto result { step() }; not result.wasOk())
            return result;

    return jam::Result::ok();
}

static jam::Result stopSession()
{
    const jam::Result results[]
    {
        setKernelValue (kperfSamplingName, off),
        setKdebugValue (KERN_KDENABLE, off),
        setKdebugValue (KERN_KDREMOVE, off),
        setKernelValue (kperfResetName, on)
    };

    for (const auto& result : results)
        if (not result.wasOk())
            return result;

    return jam::Result::ok();
}

static bool isDescendant (int processId, int ancestorId)
{
    static constexpr int launchdProcessId { 1 };

    proc_bsdinfo info {};

    if (proc_pidinfo (processId, PROC_PIDTBSDINFO, 0, &info, sizeof (info)) == static_cast<int> (sizeof (info)))
    {
        const auto parentId { static_cast<int> (info.pbi_ppid) };

        if (parentId == ancestorId) return true;
        if (parentId > launchdProcessId) return isDescendant (parentId, ancestorId);
    }

    return false;
}

static const jam::Identifier& getActionTable (uint64_t action)
{
    static const jam::HashMap<uint64_t, jam::Identifier> actionTables
    {
        { timerAction, jam::Identifier::toType (Id::sample) },
        { switchAction, jam::Identifier::toType (Id::cswitch) }
    };

    return actionTables.at (action);
}

Sampler::~Sampler()
{
    [[maybe_unused]] const auto stopped { stopSession() };

    stopThread (stopTimeoutMilliseconds);

    EXPECT (stopped.wasOk() or not session.wasOk());
}

jam::Result Sampler::drain()
{
    if (session.wasOk())
    {
        const auto sampling { setKernelValue (kperfSamplingName, off) };
        const auto tracing { setKdebugValue (KERN_KDENABLE, off) };

        stopThread (-1);

        if (not sampling.wasOk()) return sampling;
        if (not tracing.wasOk()) return tracing;

        return reading;
    }

    return session;
}

int Sampler::readRecords (kd_buf* records, int capacity)
{
    int mib[] { CTL_KERN, KERN_KDEBUG, KERN_KDREADTR };
    size_t size { static_cast<size_t> (capacity) * sizeof (kd_buf) };
    const auto status { sysctl (mib, std::size (mib), records, &size, nullptr, 0) };

    if (status != 0)
        reading = jam::Result::fail (jam::String { kdebugName } + jam::String { KERN_KDREADTR } + Id::diagnosticSeparator + std::strerror (errno));

    return status == 0 ? static_cast<int> (size) : 0;
}

void Sampler::run()
{
    jam::Array<kd_buf> records;
    records.malloc (recordCapacity);

    while (not threadShouldExit() and reading.wasOk())
    {
        setDescendants();
        addRecords (records.getData(), readRecords (records.getData(), recordCapacity));
        wait (readIntervalMs);
    }

    auto recordCount { readRecords (records.getData(), recordCapacity) };

    while (recordCount > 0)
    {
        addRecords (records.getData(), recordCount);
        recordCount = readRecords (records.getData(), recordCapacity);
    }
}

void Sampler::addRecords (const kd_buf* records, int recordCount)
{
    static const jam::HashMap<uint32_t, void (Sampler::*) (const kd_buf&)> recordEvents
    {
        { kernelHeaderEvent, &Sampler::addStackHeader },
        { userHeaderEvent, &Sampler::addStackHeader },
        { kernelFramesEvent, &Sampler::addStackFrames },
        { userFramesEvent, &Sampler::addStackFrames },
        { sampleStartEvent, &Sampler::addSampleStart },
        { threadInfoEvent, &Sampler::addThreadInfo },
        { sampleEndEvent, &Sampler::addSampleEnd },
        { lostEventsEvent, &Sampler::addLostEvents }
    };

    for (const auto* record { records }; record != records + recordCount; ++record)
    {
        if (const auto event { recordEvents.find (record->debugid) }; event != recordEvents.end())
        {
            const auto& [eventId, recordMember] = *event;
            (this->*recordMember) (*record);
        }
    }
}

void Sampler::addSampleStart (const kd_buf& record)
{
    brackets[record.cpuid] = jam::Array<uint64_t> { record.arg2, 0, 0, 0, record.arg5 };
}

void Sampler::addThreadInfo (const kd_buf& record)
{
    if (auto bracketEntry { brackets.find (record.cpuid) }; bracketEntry != brackets.end())
    {
        auto& [cpuId, bracket] = *bracketEntry;
        bracket.set (processSlot, record.arg1);
    }
}

void Sampler::addStackHeader (const kd_buf& record)
{
    if (auto bracketEntry { brackets.find (record.cpuid) }; bracketEntry != brackets.end())
    {
        auto& [cpuId, bracket] = *bracketEntry;

        bracket.set (frameCountSlot, record.arg2);
        bracket.set (kernelSlot, record.arg1 & kernelStackFlag);
    }
}

void Sampler::addStackFrames (const kd_buf& record)
{
    if (auto bracketEntry { brackets.find (record.cpuid) }; bracketEntry != brackets.end())
    {
        auto& [cpuId, bracket] = *bracketEntry;
        const std::array<uint64_t, framesPerRecord> frames { record.arg1, record.arg2, record.arg3, record.arg4 };
        const auto frameCount { static_cast<int> (bracket.at (frameCountSlot)) };

        for (const auto address : frames)
            if (bracket.size() - firstFrameSlot < frameCount)
                bracket.add (address);
    }
}

void Sampler::addSampleEnd (const kd_buf& record)
{
    if (auto bracketEntry { brackets.find (record.cpuid) }; bracketEntry != brackets.end())
    {
        auto& [cpuId, bracket] = *bracketEntry;

        if (descendants.contains (static_cast<int> (bracket.at (processSlot))))
        {
            if (bracket.at (kernelSlot) != 0)
                addKernelSamples (bracket, record.arg2);
            else
                addUserSamples (bracket);
        }

        brackets.erase (record.cpuid);
    }
}

void Sampler::addKernelSamples (const jam::Array<uint64_t>& bracket, uint64_t metaFlags)
{
    const auto action { bracket.at (actionSlot) };
    jam::HashSet<jam::Identifier> sampleKeys;

    for (int slot { firstFrameSlot }; slot < bracket.size() - 1; ++slot)
        sampleKeys.insert (symbolizer.getOrCreateKernelFrameKey (bracket.at (slot)));

    addCounts (getActionTable (action), sampleKeys, unitWeight);

    if ((metaFlags & userPendFlag) != 0)
        ++pendingUserSamples[bracket.at (threadSlot)][action];
}

void Sampler::addUserSamples (const jam::Array<uint64_t>& bracket)
{
    const auto processId { static_cast<int> (bracket.at (processSlot)) };
    const auto threadId { bracket.at (threadSlot) };
    jam::HashSet<jam::Identifier> sampleKeys;

    for (int slot { firstFrameSlot }; slot < bracket.size() - 1; ++slot)
        sampleKeys.insert (symbolizer.getOrCreateUserFrameKey (processId, bracket.at (slot)));

    auto& pendingActions { pendingUserSamples[threadId] };

    if (pendingActions.empty())
        pendingActions.try_emplace (bracket.at (actionSlot), unitWeight);

    for (const auto& [action, pendingCount] : pendingActions)
        addCounts (getActionTable (action), sampleKeys, pendingCount);

    pendingUserSamples.erase (threadId);
}

void Sampler::addLostEvents (const kd_buf&)
{
    ++counts[jam::Identifier::toType (Id::sample)][Id::dropped];
}

void Sampler::setDescendants()
{
    const auto capacity { proc_listallpids (nullptr, 0) };
    jam::Array<int> processIds;
    processIds.malloc (capacity);
    const auto processCount { proc_listallpids (processIds.getData(), capacity * static_cast<int> (sizeof (int))) };

    descendants.clear();

    for (int index { 0 }; index < processCount; ++index)
        if (isDescendant (processIds.at (index), getpid()))
            descendants.insert (processIds.at (index));
}
#endif

#if JAM_LINUX
#include <linux/perf_event.h>
#include <sys/syscall.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

static_assert (JAM_LITTLE_ENDIAN);

static constexpr int readIntervalMs { 10 };

static constexpr int processSlot { 1 };
static constexpr int frameCountSlot { 2 };
static constexpr int firstFrameSlot { 3 };
static constexpr int lostSlot { 2 };
static constexpr size_t wordBytes { sizeof (uint64_t) };

static constexpr std::array<std::string_view, 2> tracefsRoots { "/sys/kernel/tracing", "/sys/kernel/debug/tracing" };
static constexpr std::string_view switchIdPath { "events/sched/sched_switch/id" };
static constexpr int noGroup { -1 };
static constexpr size_t ringDataBytes { 1 << 20 };

static perf_event_attr getEventAttributes (uint32_t type, uint64_t config, uint64_t period, int stackDepth)
{
    perf_event_attr attributes {};

    attributes.type = type;
    attributes.size = sizeof (perf_event_attr);
    attributes.config = config;
    attributes.sample_period = period;
    attributes.sample_type = PERF_SAMPLE_TID | PERF_SAMPLE_CALLCHAIN;
    attributes.sample_max_stack = static_cast<uint16_t> (stackDepth);
    attributes.disabled = 1;
    attributes.inherit = 1;

    return attributes;
}

static perf_event_attr getClockAttributes (int intervalMs, int stackDepth)
{
    EXPECT (intervalMs >= Sampler::minimumIntervalMs);
    EXPECT (stackDepth >= Sampler::minimumStackDepth);
    EXPECT (stackDepth <= Sampler::maximumStackDepth);

    return getEventAttributes (PERF_TYPE_SOFTWARE, PERF_COUNT_SW_CPU_CLOCK, static_cast<uint64_t> (getIntervalNanoseconds (intervalMs)), stackDepth);
}

static jam::File getSwitchIdFile()
{
    for (const auto root : tracefsRoots)
        if (const auto idFile { jam::File { root }.getChildFile (switchIdPath) }; idFile.existsAsFile())
            return idFile;

    return jam::File { tracefsRoots.at (0) }.getChildFile (switchIdPath);
}

static perf_event_attr getSwitchAttributes (const jam::File& switchIdFile, int stackDepth)
{
    static constexpr uint64_t everyEvent { 1 };

    return getEventAttributes (PERF_TYPE_TRACEPOINT, static_cast<uint64_t> (switchIdFile.loadFileAsString().getIntValue()), everyEvent, stackDepth);
}

static int openEvent (const perf_event_attr& attributes, pid_t threadId, int cpu)
{
    return static_cast<int> (syscall (SYS_perf_event_open, &attributes, threadId, cpu, noGroup, PERF_FLAG_FD_CLOEXEC));
}

static void unmapRing (void* ring)
{
    munmap (ring, ringDataBytes + static_cast<size_t> (jam::SystemStats::getPageSize()));
}

static std::unique_ptr<void, void (*) (void*)> getRing (int event)
{
    void* mapping { MAP_FAILED };

    if (event >= 0)
        mapping = mmap (nullptr, ringDataBytes + static_cast<size_t> (jam::SystemStats::getPageSize()), PROT_READ | PROT_WRITE, MAP_SHARED, event, 0);

    return std::unique_ptr<void, void (*) (void*)> { mapping == MAP_FAILED ? nullptr : mapping, unmapRing };
}

static uint64_t getHead (const void* ring)
{
    return __atomic_load_n (&static_cast<const perf_event_mmap_page*> (ring)->data_head, __ATOMIC_ACQUIRE);
}

static uint64_t getTail (const void* ring)
{
    return static_cast<const perf_event_mmap_page*> (ring)->data_tail;
}

static void setTail (void* ring, uint64_t position)
{
    __atomic_store_n (&static_cast<perf_event_mmap_page*> (ring)->data_tail, position, __ATOMIC_RELEASE);
}

template <typename Value>
static Value getRecordValue (const void* ring, uint64_t position)
{
    const auto* data { static_cast<const char*> (ring) + jam::SystemStats::getPageSize() };
    Value value {};

    std::memcpy (&value, data + (position & (ringDataBytes - 1)), sizeof (value));

    return value;
}

Sampler::~Sampler()
{
    stopThread (stopTimeoutMilliseconds);

    for (const auto* events : { &clockEvents, &switchEvents })
        for (const auto event : *events)
            if (event >= 0)
                close (event);
}

jam::Result Sampler::drain()
{
    if (session.wasOk())
    {
        setEnabled (false);
        stopThread (-1);
    }

    return session;
}

jam::Result Sampler::startSession (int intervalMs, int stackDepth)
{
    const auto switchIdFile { getSwitchIdFile() };

    if (switchIdFile.existsAsFile())
    {
        const auto clockAttributes { getClockAttributes (intervalMs, stackDepth) };
        const auto switchAttributes { getSwitchAttributes (switchIdFile, stackDepth) };

        for (int cpu { 0 }; cpu < jam::SystemStats::getNumCpus(); ++cpu)
        {
            clockEvents.add (openEvent (clockAttributes, gettid(), cpu));
            clockRings.add (getRing (clockEvents.last()));
            switchEvents.add (openEvent (switchAttributes, gettid(), cpu));
            switchRings.add (getRing (switchEvents.last()));

            if (clockEvents.last() < 0 or switchEvents.last() < 0)
                return jam::Result::fail (jam::String { "perf_event_open" } + Id::diagnosticSeparator + std::strerror (errno));

            if (clockRings.last() == nullptr or switchRings.last() == nullptr)
                return jam::Result::fail (jam::String { "mmap" } + Id::diagnosticSeparator + std::strerror (errno));
        }

        setEnabled (true);

        return jam::Result::ok();
    }

    return jam::Result::fail (text::Diagnostics::failNotFound + Id::diagnosticSeparator + jam::String { switchIdFile.getFullPathName() });
}

void Sampler::setEnabled (bool shouldEnable)
{
    for (const auto* events : { &clockEvents, &switchEvents })
    {
        for (const auto event : *events)
        {
            [[maybe_unused]] const auto status { ioctl (event, shouldEnable ? PERF_EVENT_IOC_ENABLE : PERF_EVENT_IOC_DISABLE, 0) };

            EXPECT (status == 0);
        }
    }
}

void Sampler::run()
{
    while (not threadShouldExit())
    {
        addAllRecords();
        wait (readIntervalMs);
    }

    addAllRecords();
}

void Sampler::addAllRecords()
{
    for (const auto& ring : clockRings)
        addRecords (ring.get(), jam::Identifier::toType (Id::sample));

    for (const auto& ring : switchRings)
        addRecords (ring.get(), jam::Identifier::toType (Id::cswitch));
}

void Sampler::addRecords (void* ring, const jam::Identifier& tableType)
{
    static const jam::HashMap<uint32_t, void (Sampler::*) (const void*, uint64_t, const jam::Identifier&)> recordTypes
    {
        { PERF_RECORD_SAMPLE, &Sampler::addSample },
        { PERF_RECORD_LOST, &Sampler::addLost }
    };

    const auto head { getHead (ring) };
    auto position { getTail (ring) };

    while (position < head)
    {
        const auto header { getRecordValue<perf_event_header> (ring, position) };

        if (const auto record { recordTypes.find (header.type) }; record != recordTypes.end())
        {
            const auto& [recordType, recordMember] = *record;
            (this->*recordMember) (ring, position, tableType);
        }

        position += header.size;
    }

    setTail (ring, position);
}

void Sampler::addSample (const void* ring, uint64_t position, const jam::Identifier& tableType)
{
    const auto processId { static_cast<int> (static_cast<uint32_t> (getRecordValue<uint64_t> (ring, position + processSlot * wordBytes))) };

    if (processId != getpid())
        addFrames (ring, position, processId, tableType);
}

void Sampler::addLost (const void* ring, uint64_t position, const jam::Identifier& tableType)
{
    counts[tableType][Id::dropped] += static_cast<int> (getRecordValue<uint64_t> (ring, position + lostSlot * wordBytes));
}

void Sampler::addFrames (const void* ring, uint64_t position, int processId, const jam::Identifier& tableType)
{
    const auto frameCount { getRecordValue<uint64_t> (ring, position + frameCountSlot * wordBytes) };
    const auto getFrame = [ring, position] (uint64_t frame) { return getRecordValue<uint64_t> (ring, position + (firstFrameSlot + frame) * wordBytes); };
    uint64_t userMarker { 0 };

    while (userMarker < frameCount and getFrame (userMarker) != PERF_CONTEXT_USER)
        ++userMarker;

    jam::HashSet<jam::Identifier> sampleKeys;

    for (uint64_t frame { 0 }; frame < userMarker; ++frame)
    {
        const auto address { getFrame (frame) };

        if (address < PERF_CONTEXT_MAX)
            sampleKeys.insert (symbolizer.getOrCreateKernelFrameKey (address));
    }

    for (auto frame { userMarker + 1 }; frame < frameCount; ++frame)
    {
        const auto address { getFrame (frame) };

        if (address < PERF_CONTEXT_MAX)
            sampleKeys.insert (symbolizer.getOrCreateUserFrameKey (processId, address));
    }

    addCounts (tableType, sampleKeys, unitWeight);
}
#endif
#if JAM_WINDOWS
#include <tdh.h>

#pragma comment (lib, "tdh.lib")

static_assert (JAM_LITTLE_ENDIAN);

static constexpr int timestampSlot { 0 };
static constexpr int eventSlot { 1 };
static constexpr int stackHeaderBytes { 16 };
static constexpr int kernelAddressBit { 63 };
static constexpr int bufferSizeKilobytes { 1024 };
static constexpr int minimumBuffersPerCpu { 4 };
static constexpr int maximumBuffersPerCpu { 6 };
static constexpr int flushTimerSeconds { 1 };
static constexpr int hundredNanosecondsPerMillisecond { 10000 };
static constexpr const wchar_t* processIdName { L"ProcessId" };
static constexpr const char* controlTraceName { "ControlTrace" };
static constexpr const char* traceSetInformationName { "TraceSetInformation" };

static constexpr GUID threadGuid { 0x3d6fa8d1, 0xfe05, 0x11d0, { 0x9d, 0xda, 0x00, 0xc0, 0x4f, 0xd7, 0xba, 0x7c } };
static constexpr GUID perfInfoGuid { 0xce1dbfb4, 0x137e, 0x4da6, { 0x87, 0xb0, 0x3f, 0x59, 0xaa, 0x10, 0x2c, 0xbc } };

static constexpr uint32_t threadProvider { threadGuid.Data1 };
static constexpr uint32_t perfInfoProvider { perfInfoGuid.Data1 };
static constexpr uint32_t stackWalkProvider { 0xdef2fe46 };
static constexpr uint32_t processProvider { 0x3d6fa8d0 };
static constexpr uint32_t imageProvider { 0x2cb15d1d };

static constexpr uint8_t cswitchOpcode { 36 };
static constexpr uint8_t sampledProfileOpcode { 46 };
static constexpr uint8_t stackWalkOpcode { 32 };
static constexpr uint8_t processStartOpcode { 1 };
static constexpr uint8_t imageLoadOpcode { 10 };

static constexpr uint64_t getEventKey (uint32_t providerData, uint8_t opcode) noexcept
{
    return (static_cast<uint64_t> (providerData) << CHAR_BIT) | opcode;
}

static constexpr uint64_t cswitchEvent { getEventKey (threadProvider, cswitchOpcode) };
static constexpr uint64_t sampledProfileEvent { getEventKey (perfInfoProvider, sampledProfileOpcode) };
static constexpr uint64_t stackWalkEvent { getEventKey (stackWalkProvider, stackWalkOpcode) };
static constexpr uint64_t processStartEvent { getEventKey (processProvider, processStartOpcode) };
static constexpr uint64_t imageLoadEvent { getEventKey (imageProvider, imageLoadOpcode) };

static jam::MemoryBlock getPropertyData (const EVENT_RECORD& record, const wchar_t* propertyName)
{
    PROPERTY_DATA_DESCRIPTOR descriptor {};
    descriptor.PropertyName = reinterpret_cast<ULONGLONG> (propertyName);
    descriptor.ArrayIndex = ULONG_MAX;

    auto* event { const_cast<PEVENT_RECORD> (&record) };
    ULONG size {};

    [[maybe_unused]] const auto sizeStatus { TdhGetPropertySize (event, 0, nullptr, 1, &descriptor, &size) };

    EXPECT (sizeStatus == ERROR_SUCCESS);

    jam::MemoryBlock data { size + sizeof (wchar_t), true };
    [[maybe_unused]] const auto propertyStatus { TdhGetProperty (event, 0, nullptr, 1, &descriptor, size, static_cast<PBYTE> (data.getData())) };

    EXPECT (propertyStatus == ERROR_SUCCESS);

    return data;
}

static uint64_t getPropertyValue (const EVENT_RECORD& record, const wchar_t* propertyName)
{
    uint64_t value {};
    const auto data (getPropertyData (record, propertyName));

    std::memcpy (&value, data.getData(), std::min (data.getSize(), sizeof (value)));

    return value;
}

static jam::String getPropertyText (const EVENT_RECORD& record, const wchar_t* propertyName)
{
    const auto data (getPropertyData (record, propertyName));

    return jam::Codec::Utf16::fromWideString (static_cast<const wchar_t*> (data.getData()));
}

static jam::Result setPrivilege (LPCTSTR privilegeName)
{
    TOKEN_PRIVILEGES privileges {};
    HANDLE token {};

    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    if (LookupPrivilegeValue (nullptr, privilegeName, &privileges.Privileges[0].Luid))
    {
        if (OpenProcessToken (GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token))
        {
            const jam::ScopeGuard closeToken { [token] { CloseHandle (token); } };

            SetLastError (ERROR_SUCCESS);
            AdjustTokenPrivileges (token, FALSE, &privileges, 0, nullptr, nullptr);

            return getResult ("AdjustTokenPrivileges", GetLastError());
        }

        return getResult ("OpenProcessToken", GetLastError());
    }

    return getResult ("LookupPrivilegeValue", GetLastError());
}

static jam::MemoryBlock getSessionProperties()
{
    static constexpr ULONG enableFlags { EVENT_TRACE_FLAG_PROFILE | EVENT_TRACE_FLAG_CSWITCH | EVENT_TRACE_FLAG_PROCESS | EVENT_TRACE_FLAG_IMAGE_LOAD };

    jam::MemoryBlock block { sizeof (EVENT_TRACE_PROPERTIES) + sizeof (KERNEL_LOGGER_NAMEW), true };
    auto* properties { static_cast<EVENT_TRACE_PROPERTIES*> (block.getData()) };
    const auto cpuCount { static_cast<ULONG> (jam::SystemStats::getNumCpus()) };

    properties->Wnode.BufferSize = static_cast<ULONG> (block.getSize());
    properties->Wnode.Guid = SystemTraceControlGuid;
    properties->Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    properties->LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
    properties->LoggerNameOffset = sizeof (EVENT_TRACE_PROPERTIES);
    properties->EnableFlags = enableFlags;
    properties->BufferSize = bufferSizeKilobytes;
    properties->MinimumBuffers = cpuCount * minimumBuffersPerCpu;
    properties->MaximumBuffers = cpuCount * maximumBuffersPerCpu;
    properties->FlushTimer = flushTimerSeconds;

    return block;
}

static jam::Result stopSession()
{
    auto properties (getSessionProperties());

    return getResult (controlTraceName, ControlTraceW (0, KERNEL_LOGGER_NAMEW, static_cast<EVENT_TRACE_PROPERTIES*> (properties.getData()), EVENT_TRACE_CONTROL_STOP));
}

static jam::Result setProfileInterval (int intervalMs)
{
    TRACE_PROFILE_INTERVAL profile {};
    profile.Interval = static_cast<ULONG> (intervalMs * hundredNanosecondsPerMillisecond);

    return getResult (traceSetInformationName, TraceSetInformation (0, TraceSampledProfileIntervalInfo, &profile, sizeof (profile)));
}

static jam::Result setStackWalk (TRACEHANDLE sessionHandle)
{
    CLASSIC_EVENT_ID events[] { { perfInfoGuid, sampledProfileOpcode }, { threadGuid, cswitchOpcode } };

    return getResult (traceSetInformationName, TraceSetInformation (sessionHandle, TraceStackTracingInfo, events, sizeof (events)));
}

Sampler::~Sampler()
{
    if (session.wasOk() and isThreadRunning())
    {
        [[maybe_unused]] const auto stopped { stopSession() };

        EXPECT (stopped.wasOk());
    }

    stopThread (stopTimeoutMilliseconds);
}

jam::Result Sampler::drain()
{
    if (session.wasOk())
    {
        auto block (getSessionProperties());
        auto* properties { static_cast<EVENT_TRACE_PROPERTIES*> (block.getData()) };
        const auto queried { getResult (controlTraceName, ControlTraceW (0, KERNEL_LOGGER_NAMEW, properties, EVENT_TRACE_CONTROL_QUERY)) };
        const auto eventsLost { static_cast<int> (properties->EventsLost) };
        const auto stopped { stopSession() };

        stopThread (-1);

        if (eventsLost > 0)
            counts[jam::Identifier::toType (Id::sample)][Id::dropped] += eventsLost;

        return queried.wasOk() ? stopped : queried;
    }

    return session;
}

void Sampler::run()
{
    static constexpr ULONG consumerCount { 1 };

    const jam::ScopeGuard closeConsumer { [this] { CloseTrace (consumer); } };
    [[maybe_unused]] const auto status { ProcessTrace (&consumer, consumerCount, nullptr, nullptr) };

    EXPECT (status == ERROR_SUCCESS or status == ERROR_CANCELLED);
}

jam::Result Sampler::startSession (int intervalMs)
{
    EXPECT (intervalMs >= minimumIntervalMs);
    EXPECT (stackDepth >= minimumStackDepth);
    EXPECT (stackDepth <= maximumStackDepth);

    TRACEHANDLE sessionHandle {};

    const std::array<jam::FixedSizeFunction<jam::Function::pointerCapacity, jam::Result()>, 4> startSteps
    {{
        [] { return setPrivilege (SE_SYSTEM_PROFILE_NAME); },
        [] { return setPrivilege (SE_DEBUG_NAME); },
        [this] { return symbolizer.addDrivers(); },
        [&sessionHandle] { auto properties (getSessionProperties()); return getResult ("StartTrace", StartTraceW (&sessionHandle, KERNEL_LOGGER_NAMEW, static_cast<EVENT_TRACE_PROPERTIES*> (properties.getData()))); }
    }};

    const std::array<jam::FixedSizeFunction<jam::Function::pointerCapacity, jam::Result()>, 3> sessionSteps
    {{
        [intervalMs] { return setProfileInterval (intervalMs); },
        [&sessionHandle] { return setStackWalk (sessionHandle); },
        [this] { return openConsumer(); }
    }};

    for (const auto& step : startSteps)
        if (const auto result { step() }; not result.wasOk())
            return result;

    for (const auto& step : sessionSteps)
    {
        if (const auto result { step() }; not result.wasOk())
        {
            [[maybe_unused]] const auto stopped { stopSession() };

            EXPECT (stopped.wasOk());

            return result;
        }
    }

    return jam::Result::ok();
}

jam::Result Sampler::openConsumer()
{
    EVENT_TRACE_LOGFILEW logfile {};

    logfile.LoggerName = const_cast<LPWSTR> (KERNEL_LOGGER_NAMEW);
    logfile.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD | PROCESS_TRACE_MODE_RAW_TIMESTAMP;
    logfile.EventRecordCallback = &Sampler::addRecord;
    logfile.Context = this;

    consumer = OpenTraceW (&logfile);

    return getResult ("OpenTrace", consumer == INVALID_PROCESSTRACE_HANDLE ? GetLastError() : ERROR_SUCCESS);
}

void WINAPI Sampler::addRecord (PEVENT_RECORD record)
{
    static const jam::HashMap<uint64_t, void (Sampler::*) (const EVENT_RECORD&)> recordEvents
    {
        { cswitchEvent, &Sampler::addOrigin },
        { sampledProfileEvent, &Sampler::addOrigin },
        { stackWalkEvent, &Sampler::addStack },
        { processStartEvent, &Sampler::addDescendant },
        { imageLoadEvent, &Sampler::addImage }
    };

    const auto& header { record->EventHeader };

    if (const auto event { recordEvents.find (getEventKey (header.ProviderId.Data1, header.EventDescriptor.Opcode)) }; event != recordEvents.end())
    {
        const auto& [eventKey, recordMember] = *event;
        (static_cast<Sampler*> (record->UserContext)->*recordMember) (*record);
    }
}

void Sampler::addOrigin (const EVENT_RECORD& record)
{
    const auto& header { record.EventHeader };

    origins[record.BufferContext.ProcessorIndex] = jam::Array<uint64_t> { static_cast<uint64_t> (header.TimeStamp.QuadPart), getEventKey (header.ProviderId.Data1, header.EventDescriptor.Opcode) };
}

void Sampler::addStack (const EVENT_RECORD& record)
{
    static const jam::HashMap<uint64_t, jam::Identifier> stackTables
    {
        { sampledProfileEvent, jam::Identifier::toType (Id::sample) },
        { cswitchEvent, jam::Identifier::toType (Id::cswitch) }
    };

    jam::MemoryInputStream payload { record.UserData, record.UserDataLength, false };
    const auto eventTimeStamp { static_cast<uint64_t> (payload.readInt64()) };
    const auto stackProcess { payload.readInt() };
    const auto origin { origins.find (record.BufferContext.ProcessorIndex) };

    payload.skipNextBytes (sizeof (uint32_t));

    if (descendants.contains (stackProcess) and origin != origins.end())
    {
        const auto& [processorIndex, originSlots] = *origin;
        const auto table { stackTables.find (originSlots.at (eventSlot)) };

        if (originSlots.at (timestampSlot) == eventTimeStamp and table != stackTables.end())
        {
            const auto& [eventKey, tableType] = *table;
            const auto frameCount { std::min ((record.UserDataLength - stackHeaderBytes) / static_cast<int> (sizeof (uint64_t)), stackDepth) };
            const auto* stack { static_cast<const char*> (payload.getData()) + payload.getPosition() };

            addFrames (tableType, stackProcess, stack, frameCount);
        }
    }
}

void Sampler::addFrames (const jam::Identifier& tableType, int processId, const void* stack, int frameCount)
{
    jam::HashSet<jam::Identifier> stackKeys;

    for (int frame { 0 }; frame < frameCount; ++frame)
    {
        uint64_t address {};
        std::memcpy (&address, static_cast<const char*> (stack) + frame * sizeof (uint64_t), sizeof (address));
        const auto isKernel { (address >> kernelAddressBit) != 0 };

        stackKeys.insert (symbolizer.getOrCreateFrameKey (isKernel ? Symbolizer::kernelProcessId : processId, address));
    }

    addCounts (tableType, stackKeys, unitWeight);
}

void Sampler::addDescendant (const EVENT_RECORD& record)
{
    const auto processId { static_cast<int> (getPropertyValue (record, processIdName)) };
    const auto parentId { static_cast<int> (getPropertyValue (record, L"ParentId")) };

    if (parentId == static_cast<int> (GetCurrentProcessId()) or descendants.contains (parentId))
        descendants.insert (processId);
}

void Sampler::addImage (const EVENT_RECORD& record)
{
    const auto processId { static_cast<int> (getPropertyValue (record, processIdName)) };

    if (descendants.contains (processId))
        symbolizer.addImage (processId, getPropertyValue (record, L"ImageBase"), getPropertyValue (record, L"ImageSize"), getPropertyText (record, L"FileName"));
}
#endif

Sampler::Sampler (const jam::Properties& sampleTable)
    : jam::Thread (jam::String { ::threadName }),
#if JAM_WINDOWS
      stackDepth { jam::PropertyConvert::toInt (sampleTable.getProperty (jam::Identifier::toType (Id::stackDepth))) },
      session { startSession (jam::PropertyConvert::toInt (sampleTable.getProperty (jam::Identifier::toType (Id::intervalMs)))) }
#else
      session { startSession (jam::PropertyConvert::toInt (sampleTable.getProperty (jam::Identifier::toType (Id::intervalMs))), jam::PropertyConvert::toInt (sampleTable.getProperty (jam::Identifier::toType (Id::stackDepth)))) }
#endif
{
    counts.emplace (jam::Identifier::toType (Id::sample), jam::HashMap<jam::Identifier, int> {});
    counts.emplace (jam::Identifier::toType (Id::cswitch), jam::HashMap<jam::Identifier, int> {});

    if (session.wasOk())
        startThread();
}

void Sampler::addCounts (const jam::Identifier& tableType, const jam::HashSet<jam::Identifier>& sampleKeys, int weight)
{
    auto& sampleCounts { counts[tableType] };

    for (const auto& sampleKey : sampleKeys)
        if (sampleKey.isValid())
            sampleCounts[sampleKey] += weight;
}

jam::Properties Sampler::getSamples() const
{
    jam::Properties samples (Id::samples);

    for (const auto& [tableType, sampleCounts] : counts)
    {
        jam::Properties table (tableType);

        for (const auto& [sampleKey, count] : sampleCounts)
        {
            jam::Properties row (sampleKey);
            row.setProperty (Id::value, jam::PropertyValue { count }, nullptr);
            row.setProperty (Id::calls, jam::PropertyValue { jam::Profiler::callsPerEpoch }, nullptr);
            row.setProperty (Id::unit, jam::PropertyValue { jam::String { countUnit } }, nullptr);
            table.appendChild (row, nullptr);
        }

        samples.appendChild (table, nullptr);
    }

    return samples;
}
