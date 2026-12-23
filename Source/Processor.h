#pragma once
#include <jam.h>
#include "generated/Generated.h"
#include "Validator.h"
#include "Toolchain.h"
#include "Benchmark.h"
#include "ProfileReport.h"

/**
 * @struct Processor
 * @brief Turns one manifest file into one complete run, so that the command line needs no knowledge of the steps.
 *
 * The order of the steps is the reason for this type. A measurement is worth
 * nothing when the target is stale or the manifest is wrong. Thus the manifest
 * is checked first, the target is built second, and the epochs come last. A
 * step starts only when all earlier steps succeed.
 *
 * One object serves one manifest. The caller constructs it, calls generate()
 * one time and discards it.
 */
struct Processor
{
    /**
     * @brief Parses the manifest one time, so that each step reads the same complete document.
     *
     * A file that does not parse is not a failure here, because a constructor
     * returns no result. generate() reports that failure.
     *
     * @param newDocumentFile  The manifest file. All paths of the manifest are
     *                         relative to its folder, so a manifest works from
     *                         any working folder of the caller.
     */
    explicit Processor (const jam::File& newDocumentFile);

    /**
     * @brief Runs the steps of the manifest in the one order that gives a valid measurement.
     *
     * A manifest that did not parse holds no reason. For that case the function
     * validates the text again, because the validation gives the line and the
     * rule that failed.
     *
     * A manifest with no `run` table is valid. It runs only the toolchain rows,
     * so scout can also build a target that nobody measures yet.
     *
     * @returns Ok when every step succeeds, or the first failure. The command
     *          line prints its text without a change.
     */
    jam::Result generate();

private:
    /**
     * @brief Builds the target before any epoch measures it.
     *
     * The rows run in the order of the manifest, because a later row uses what
     * an earlier row made. The first failure stops the run. Without that stop,
     * the epochs would measure the binary of an older build.
     *
     * @returns Ok when every row exits with zero, or the first failure.
     */
    jam::Result run();

    /**
     * @brief Runs one toolchain row and shows its output while it runs.
     *
     * A build can take minutes. Thus each chunk goes to stdout at once, and not
     * after the exit. The failure text holds the command line as the author of
     * the manifest wrote it, so the author can find the row and run it by hand.
     *
     * @param row  The `## toolchain` row that holds the `command` and the `flag`.
     * @returns Ok when the process exits with zero. Otherwise a failure that
     *          starts with the command line. A process that cannot start gives
     *          the same failure.
     */
    jam::Result runToolchainRow (const jam::ConfigDocument::Element& row);

    /**
     * @brief Measures the command of the `run` table and writes the report.
     *
     * The epochs are the slow part of a run. Thus the function reads and checks
     * the baseline before the first epoch, so that a wrong baseline costs no
     * time. That order also lets the `baseline` cell and the `output` cell name
     * one file: the function reads the old report before writeReport() replaces
     * it, and each run compares with the run before it.
     *
     * One Benchmark lives across all epochs, because the statistics need the
     * samples of every epoch at the same time.
     *
     * @param runTable     The `run` table of the manifest. An empty `baseline`
     *                     cell means that the report has no comparison.
     * @param sampleTable  The `sample` table of the manifest. It is not valid
     *                     when the manifest has no such table. Then no epoch
     *                     samples a stack.
     * @returns Ok when every epoch and the report succeed, or the first
     *          failure. An absent baseline gives `not found: \<baseline path\>`.
     */
    jam::Result runEpochs (const jam::Properties& runTable, const jam::Properties& sampleTable);

    /**
     * @brief Writes the report after the last epoch, with the time of the write.
     *
     * The front matter holds `date`, because a baseline is only useful when the
     * reader knows its age.
     *
     * @param runTable  The `run` table of the manifest. Its `output` cell names
     *                  the report file.
     * @param profiles  The complete profile tables of all epochs.
     * @returns Ok when the write succeeds, or the failure
     *          `\<output path\>: cannot write output`.
     */
    jam::Result writeReport (const jam::Properties& runTable, const jam::Properties& profiles);

    /** @brief The manifest file. It stays after the parse, because each path of the manifest starts from its folder. */
    const jam::File documentFile;

    /** @brief The parsed manifest, or null when the text does not parse. generate() reads the reason for the null. */
    const std::unique_ptr<jam::ConfigDocument> manifest;

    JAM_DECLARE_NON_COPYABLE (Processor)
};
