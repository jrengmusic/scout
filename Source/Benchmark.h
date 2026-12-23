#pragma once
#include <jam.h>

#if JAM_MAC || JAM_LINUX
#include <sys/resource.h>
#endif

/**
 * @brief Collects the samples of all epochs of one command, so that each statistic sees the complete run.
 *
 * One epoch says nothing about noise. Thus the object runs the command again
 * for each epoch and keeps every sample until the last one. getProfiles() then
 * builds the complete tables one time.
 *
 * Three sources give samples: the file that the command writes, the clock of
 * this process, and the Sampler. The first source gives the table type, and
 * the time rows of the clock go to the same table. The Sampler gives its own
 * table types, because its values are counts and not times.
 *
 * Each row holds exactly one sample for each epoch. A row can be absent in an
 * epoch, when the command did not enter that zone. That epoch counts as zero,
 * because the zone used no time.
 */
class Benchmark
{
public:
    /**
     * @brief Prepares the run, and binds the life of each child process to the life of scout.
     *
     * A run that the user stops must leave no measured process behind. On macOS
     * and Linux, the constructor makes scout the leader of its own process group,
     * and a stop signal then ends the complete group. On Windows, it puts scout
     * into a job object, which also accounts the time of the children.
     *
     * Both changes apply to the complete scout process and stay after the
     * object. Thus construct the object only after the toolchain rows are
     * complete, and only in the process that runs the manifest.
     *
     * @param newCommandFile   The executable that each epoch runs.
     * @param newSamplesFile   The file that the command writes. Each epoch reads it.
     * @param newManifestFile  The manifest. The command receives it as its one argument, because the target reads its own tables from it.
     * @param newSampleTable   The `sample` table of the manifest. When it is not valid, no epoch samples a stack.
     */
    Benchmark (const jam::File& newCommandFile, const jam::File& newSamplesFile, const jam::File& newManifestFile, const jam::Properties& newSampleTable);

    /**
     * @brief Runs the command one time and adds one sample to each row.
     *
     * The function first deletes the samples file. Without that step, a command
     * that writes nothing would give the samples of the epoch before it. A file
     * that cannot be deleted stops the run for the same reason.
     *
     * Only the start and the end of the command are between the two clock reads.
     * The start of the Sampler and the read of the file are outside, so they do
     * not add to the time.
     *
     * The order of the last steps is important. addEpoch() adds the wall time
     * last, so the number of `epoch` samples is the number of complete epochs.
     * addRows() and addMissingSamples() use that number to find the rows that
     * have no sample.
     *
     * @return  Ok when the epoch is complete, or the first failure:
     *          - `\<samples path\>: cannot write output`, when the old samples file stays.
     *          - `\<command path\>: command failed`, when the command does not exit with 0.
     *          - The failure of the Sampler, when the kernel refuses the session or a read.
     *          - The failure of addEpoch().
     */
    jam::Result runEpoch();

    /**
     * @brief Returns the complete tables of the report. Call it after the last epoch.
     *
     * A zone that holds bins gives two tables, because it answers two questions.
     * The table of the zones shows the time of the zone in one epoch. The
     * `_CALLS` table shows the time of one call, from the merged bins of all
     * epochs. The Sampler tables hold no bins, so they give one table each.
     *
     * The `run` table of the samples file comes last and does not change. It
     * shows the build type, because the times of a Debug build and a Release build do not
     * compare.
     *
     * @param baseline  The tables of an earlier report. A table or a zone that it does not hold gets no comparison.
     * @return  The tree of the tables.
     */
    jam::Properties getProfiles (const jam::Properties& baseline) const;

private:
    /**
     * @brief Runs the measured command, which receives the manifest and nothing else.
     *
     * The command runs in the folder of the manifest, so it finds the files that
     * the manifest names. Nobody receives its output, so the output does not
     * mix with the text of scout.
     *
     * @return  The exit code of the command.
     */
    int runCommand() const;

    /**
     * @brief Adds one epoch of rows from the samples file or from the Sampler.
     *
     * A row can appear for the first time in a late epoch. The function then
     * first adds one zero for each earlier epoch, so that all rows have the same
     * length and position N of each row is epoch N.
     *
     * The last epoch gives the calls and the unit of a row. Only the bins add up
     * across the epochs.
     *
     * @param benchmarkType  The table type that receives the rows.
     * @param table          The rows of one epoch.
     */
    void addRows (const jam::Identifier& benchmarkType, const jam::Properties& table);

    /**
     * @brief Reads the samples file and joins its rows with the values that scout measured.
     *
     * The function looks at all tables before it adds a row, because the table
     * type of the file can come after the first table, and each time row of scout
     * goes to that type.
     *
     * It adds the wall time last. The number of `epoch` samples is the number of
     * complete epochs, so an earlier add would count this epoch too soon.
     *
     * @param epochNanoseconds  The wall time of the command, in ns.
     * @param samplerSamples    The tables of the Sampler. The tree is not valid when no Sampler ran.
     * @return  Ok when the rows are in place. An absent file gives `not found: \<samples path\>`.
     *          A file that does not parse gives the path, the line and the rule.
     */
    jam::Result addEpoch (double epochNanoseconds, const jam::Properties& samplerSamples);

    /**
     * @brief Adds a time that scout measured itself, in the shape of a zone row.
     *
     * The report then needs no special case for `epoch`, `user` and `system`.
     * One epoch gives one such value, so the row reports one call.
     *
     * @param rowKey       The name of the row.
     * @param nanoseconds  The time, in ns.
     */
    void addRow (const jam::Identifier& rowKey, double nanoseconds);

    /**
     * @brief Gives each row that this epoch did not touch a zero, so that all rows keep the same length.
     *
     * Call it after the wall time is in place. addRows() makes the same
     * correction for the epochs before a new row.
     */
    void addMissingSamples();

    /**
     * @brief Merges the bins of one epoch into the bins of all epochs.
     *
     * The bins of two epochs add without a loss, because each epoch uses the same
     * bin edges. The medians of two epochs do not. Thus the median of one call
     * comes from the merged bins.
     *
     * @param benchmarkType  The table type of the row.
     * @param rowKey         The name of the row.
     * @param binsText       The `bins` cell. It holds `jam::Profiler::numBins` counts, which jam::Profiler wrote.
     */
    void addBins (const jam::Identifier& benchmarkType, const jam::Identifier& rowKey, std::string_view binsText);
#if JAM_MAC || JAM_LINUX
    /**
     * @brief Reads the CPU time of all children that ended.
     *
     * The system gives only a sum over all children, and the toolchain rows are
     * children too. Thus runEpoch() reads it before and after the command, and
     * the difference belongs to the epoch.
     *
     * @return  The sum of the resource usage.
     */
    rusage getChildUsage() const;

    /**
     * @brief Adds the CPU time of the epoch, which shows if a change moved work or only the wait.
     *
     * @param before  The sum before the command.
     * @param after   The sum after the command.
     */
    void addChildTime (const rusage& before, const rusage& after);
#elif JAM_WINDOWS
    /**
     * @brief Reads the CPU time of the job object, without the time of scout.
     *
     * The job object holds scout too, because a child joins the job of its parent
     * only at its start. Thus the function subtracts the time of this process.
     * The job also accounts the processes that ended.
     *
     * @return  The sum for the children.
     */
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION getChildUsage() const;

    /**
     * @brief Adds the CPU time of the epoch, which shows if a change moved work or only the wait.
     *
     * Windows names the time in the kernel `kernel`. The row name is `system`, so
     * that a report compares with a report of another platform.
     *
     * @param before  The sum before the command.
     * @param after   The sum after the command.
     */
    void addChildTime (const JOBOBJECT_BASIC_ACCOUNTING_INFORMATION& before, const JOBOBJECT_BASIC_ACCOUNTING_INFORMATION& after);
#endif

    /** @brief The executable that each epoch runs. */
    const jam::File commandFile;

    /** @brief The only channel from the command to scout. Each epoch deletes it, and the command writes it again. */
    const jam::File samplesFile;

    /** @brief The manifest. The command reads its own tables from it, and runs in its folder. */
    const jam::File manifestFile;

#if JAM_WINDOWS
    /** @brief The job object that holds scout and its children. Without it, Windows gives no time for a child that ended. */
    std::unique_ptr<void, BOOL (WINAPI*) (HANDLE)> job;
#endif

    /** @brief The settings of the Sampler. Each epoch starts a new Sampler from them, because a session ends with its command. */
    const jam::Properties sampleTable;

    /** @brief One sample for each epoch, for each row of each table type. All rows of a complete epoch have the same length. */
    jam::HashMap<jam::Identifier, jam::HashMap<jam::Identifier, jam::Array<jam::PropertyValue>>> epochSamples;

    /** @brief The merged bins of all epochs, for each row that holds bins. The `_CALLS` tables come from them. */
    jam::HashMap<jam::Identifier, jam::HashMap<jam::Identifier, jam::Array<int64_t>>> bins;

    /** @brief The number of calls that the last epoch gave for each row. It says how much work is behind a sample. */
    jam::HashMap<jam::Identifier, jam::HashMap<jam::Identifier, int>> calls;

    /** @brief The unit of each row. A report draws one chart for each unit, because times and counts share no axis. */
    jam::HashMap<jam::Identifier, jam::HashMap<jam::Identifier, jam::String>> units;

    /** @brief The `run` table of the last samples file. scout does not know the build type of the target, so the target reports it. */
    jam::Properties runTable;

    /** @brief The table type of the samples file. The time rows of scout join it, so one table shows the complete epoch. */
    jam::Identifier tableType;

    JAM_DECLARE_NON_COPYABLE (Benchmark)
};
