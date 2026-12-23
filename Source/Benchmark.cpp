#include "Benchmark.h"
#include "Sampler.h"
#include "Toolchain.h"
#include "generated/Generated.h"
#include "ProfileReport.h"

#if JAM_MAC || JAM_LINUX
#include <csignal>
#include <unistd.h>
static void killProcessGroup (int)
{
    ::kill (0, SIGKILL);
}
#endif

Benchmark::Benchmark (const jam::File& newCommandFile, const jam::File& newSamplesFile, const jam::File& newManifestFile, const jam::Properties& newSampleTable)
    : commandFile { newCommandFile },
      samplesFile { newSamplesFile },
      manifestFile { newManifestFile },
#if JAM_WINDOWS
      job { CreateJobObjectW (nullptr, nullptr), CloseHandle },
#endif
      sampleTable { newSampleTable },
      tableType { jam::Identifier::toType (Id::epoch) }
{
#if JAM_WINDOWS
    EXPECT (job != nullptr);

    [[maybe_unused]] const auto isAssigned { AssignProcessToJobObject (job.get(), GetCurrentProcess()) };

    EXPECT (isAssigned);
#endif

#if JAM_MAC || JAM_LINUX
    [[maybe_unused]] const auto isGroupLeader { setpgid (0, 0) == 0 };

    EXPECT (isGroupLeader);

    std::signal (SIGTERM, killProcessGroup);
    std::signal (SIGINT, killProcessGroup);
    std::signal (SIGHUP, killProcessGroup);
#endif
}

void Benchmark::addRow (const jam::Identifier& rowKey, double nanoseconds)
{
    epochSamples[tableType][rowKey].add (jam::PropertyValue { nanoseconds });
    calls[tableType][rowKey] = jam::Profiler::callsPerEpoch;
    units[tableType][rowKey] = jam::String { jam::Profiler::nanosecondUnit };
}

#if JAM_MAC || JAM_LINUX
rusage Benchmark::getChildUsage() const
{
    rusage usage {};
    getrusage (RUSAGE_CHILDREN, &usage);

    return usage;
}

void Benchmark::addChildTime (const rusage& before, const rusage& after)
{
    static constexpr double nanosecondsPerMicrosecond { 1.0e3 };

    const auto getNanoseconds { [] (const timeval& time)
    {
        return static_cast<double> (time.tv_sec) * jam::Profiler::nanosecondsPerSecond
             + static_cast<double> (time.tv_usec) * nanosecondsPerMicrosecond;
    } };

    addRow (Id::user, getNanoseconds (after.ru_utime) - getNanoseconds (before.ru_utime));
    addRow (Id::system, getNanoseconds (after.ru_stime) - getNanoseconds (before.ru_stime));
}
#elif JAM_WINDOWS
JOBOBJECT_BASIC_ACCOUNTING_INFORMATION Benchmark::getChildUsage() const
{
    const auto getTicks { [] (const FILETIME& time)
    {
        return static_cast<LONGLONG> (ULARGE_INTEGER { { time.dwLowDateTime, time.dwHighDateTime } }.QuadPart);
    } };

    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION usage {};
    FILETIME creationTime {};
    FILETIME exitTime {};
    FILETIME kernelTime {};
    FILETIME userTime {};

    [[maybe_unused]] const auto isQueried { QueryInformationJobObject (job.get(), JobObjectBasicAccountingInformation, &usage, sizeof (usage), nullptr) };
    [[maybe_unused]] const auto hasTimes { GetProcessTimes (GetCurrentProcess(), &creationTime, &exitTime, &kernelTime, &userTime) };

    EXPECT (isQueried and hasTimes);

    usage.TotalUserTime.QuadPart -= getTicks (userTime);
    usage.TotalKernelTime.QuadPart -= getTicks (kernelTime);

    return usage;
}

void Benchmark::addChildTime (const JOBOBJECT_BASIC_ACCOUNTING_INFORMATION& before, const JOBOBJECT_BASIC_ACCOUNTING_INFORMATION& after)
{
    static constexpr double nanosecondsPerTick { 100.0 };

    addRow (Id::user, static_cast<double> (after.TotalUserTime.QuadPart - before.TotalUserTime.QuadPart) * nanosecondsPerTick);
    addRow (Id::system, static_cast<double> (after.TotalKernelTime.QuadPart - before.TotalKernelTime.QuadPart) * nanosecondsPerTick);
}
#endif

int Benchmark::runCommand() const
{
    return Toolchain::runProcess (jam::Strings { commandFile.getFullPathName(), manifestFile.getFullPathName() }, manifestFile.getParentDirectory());
}

jam::Result Benchmark::runEpoch()
{
    samplesFile.deleteFile();

    if (samplesFile.exists())
        return jam::Result::fail (samplesFile.getFullPathName() + Id::diagnosticSeparator + text::Diagnostics::failOutputWrite);

    const auto before { getChildUsage() };
    const auto sampler { sampleTable.isValid() ? std::make_unique<Sampler> (sampleTable) : nullptr };
    const auto begin { jam::Time::getHighResolutionTicks() };
    const auto exitCode { runCommand() };
    const auto end { jam::Time::getHighResolutionTicks() };
    const auto after { getChildUsage() };

    auto result { exitCode == EXIT_SUCCESS ? jam::Result::ok() : jam::Result::fail (commandFile.getFullPathName() + Id::diagnosticSeparator + text::Diagnostics::failCommand) };
    jam::Properties samplerSamples;

    if (result.wasOk() and sampler != nullptr)
    {
        result = sampler->drain();
        samplerSamples = sampler->getSamples();
    }

    if (result.wasOk())
        result = addEpoch (jam::Profiler::getNanoseconds (end - begin), samplerSamples);

    if (result.wasOk())
    {
        addChildTime (before, after);
        addMissingSamples();
    }

    return result;
}

void Benchmark::addBins (const jam::Identifier& benchmarkType, const jam::Identifier& rowKey, std::string_view binsText)
{
    const auto result { jam::ConfigDocument::getValueTypes().get (Id::numbers, binsText) };
    const auto* binCounts { std::get_if<jam::Strings> (&result) };

    EXPECT (binCounts != nullptr);
    EXPECT (binCounts->size() == jam::Profiler::numBins);

    auto [binEntry, isCreated] = bins[benchmarkType].try_emplace (rowKey);
    auto& [binKey, zoneBins] = *binEntry;

    if (isCreated)
        zoneBins.resize (jam::Profiler::numBins);

    for (int bin { 0 }; bin < jam::Profiler::numBins; ++bin)
        zoneBins.at (bin) += jam::Codec::Decimal::parseInteger<int64_t> (binCounts->getView (bin));
}

void Benchmark::addRows (const jam::Identifier& benchmarkType, const jam::Properties& table)
{
    const auto epochCount { epochSamples[tableType][Id::epoch].size() };
    auto& benchmarkSamples { epochSamples[benchmarkType] };
    auto& benchmarkCalls { calls[benchmarkType] };
    auto& benchmarkUnits { units[benchmarkType] };

    for (const auto row : table)
    {
        const jam::Identifier rowKey { row.getType() };
        const auto binsText { jam::PropertyConvert::toString (row.getProperty (Id::bins)) };

        auto [sampleEntry, isCreated] = benchmarkSamples.try_emplace (rowKey);
        auto& [sampleKey, rowSamples] = *sampleEntry;

        if (isCreated)
            rowSamples.insertMultiple (0, jam::PropertyValue { 0 }, epochCount);

        rowSamples.add (row.getProperty (Id::value));
        benchmarkCalls[rowKey] = jam::PropertyConvert::toInt (row.getProperty (Id::calls));
        benchmarkUnits[rowKey] = jam::PropertyConvert::toString (row.getProperty (Id::unit));

        if (binsText.isNotEmpty())
            addBins (benchmarkType, rowKey, binsText);
    }
}

void Benchmark::addMissingSamples()
{
    const auto epochCount { epochSamples[tableType][Id::epoch].size() };

    for (auto& [benchmarkType, benchmarkSamples] : epochSamples)
        for (auto& [rowKey, rowSamples] : benchmarkSamples)
            if (rowSamples.size() < epochCount)
                rowSamples.add (jam::PropertyValue { 0 });
}

jam::Result Benchmark::addEpoch (double epochNanoseconds, const jam::Properties& samplerSamples)
{
    if (samplesFile.existsAsFile())
    {
        const auto samplesText { samplesFile.loadFileAsString() };
        const auto samplesPath { samplesFile.getFullPathName() };
        const auto document { jam::ConfigDocument::parse (samplesText, samplesPath) };

        if (document != nullptr)
        {
            const auto samplesTree { document->getProperties (Id::samples) };

            for (const auto table : samplesTree)
            {
                if (table.getType() == jam::Identifier::toType (Id::run))
                    runTable = table;
                else
                    tableType = table.getType();
            }

            for (const auto table : samplesTree)
                if (table.getType() != jam::Identifier::toType (Id::run))
                    addRows (tableType, table);

            for (const auto table : samplerSamples)
                addRows (table.getType(), table);
            addRow (Id::epoch, epochNanoseconds);

            return jam::Result::ok();
        }

        return jam::ConfigDocument::isValid (samplesText, samplesPath);
    }

    return jam::Result::fail (text::Diagnostics::failNotFound + Id::diagnosticSeparator + samplesFile.getFullPathName());
}

jam::Properties Benchmark::getProfiles (const jam::Properties& baseline) const
{
    jam::Properties profiles { Id::profile };

    for (const auto& [benchmarkType, benchmarkSamples] : epochSamples)
        profiles.appendChild (ProfileReport::getProfile (benchmarkType, benchmarkSamples, calls.at (benchmarkType), units.at (benchmarkType), baseline.getChildWithName (benchmarkType)));

    for (const auto& [benchmarkType, benchmarkBins] : bins)
    {
        const jam::Identifier callTableType { benchmarkType.toString()
                                              + static_cast<char> (Chars::underscore)
                                              + jam::Identifier::toType (Id::calls).toString() };

        profiles.appendChild (ProfileReport::getProfile (callTableType, benchmarkBins, units.at (benchmarkType), baseline.getChildWithName (callTableType)));
    }

    if (runTable.isValid())
        profiles.appendChild (runTable.createCopy());

    return profiles;
}
