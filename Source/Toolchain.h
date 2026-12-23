#pragma once
#include <jam.h>
#include "generated/Generated.h"

/**
 * @struct Toolchain
 * @brief Holds the two process rules that the toolchain rows and the epochs share.
 *
 * scout starts no shell. A shell would add its own quoting rules, its own
 * start time and its own exit code to each run. Thus this type splits the
 * arguments and starts the process itself.
 */
struct Toolchain
{
    /**
     * @brief Makes the argument list of a toolchain row, because no shell splits the text.
     *
     * Only the flag text is split. The command text stays one argument, so a
     * path that holds a space needs no quotes. In the flag text, a span in
     * double quotes stays one argument. The quote marks are removed, because the
     * process receives each argument as it is.
     *
     * @param command  The `command` cell. It becomes the first argument, which names the executable.
     * @param flag     The `flag` cell. An empty cell gives no more arguments.
     * @returns The command, then each argument of the flag text.
     */
    static jam::Strings getToolchainArguments (std::string_view command, std::string_view flag);

    /**
     * @brief Runs a child process and waits for its end, because each step of a run needs the result of the step before it.
     *
     * jam::Subprocess reads the output on its own thread. The call waits here
     * without a time limit, because only the author of the manifest knows how
     * long a build or an epoch takes.
     *
     * The working folder applies to the child only. The folder of scout does not
     * change, so the paths of the next step stay valid.
     *
     * @param arguments         The executable, then its arguments.
     * @param workingDirectory  The folder in which the child runs.
     * @param onChunk           Receives each part of the output while the child
     *                          runs. It runs on the thread that reads the output.
     *                          Give null when nobody reads the output. An epoch
     *                          does so, and its output does not reach the
     *                          terminal.
     * @returns The exit code of the child, or a value other than zero when the child does not start.
     */
    static int runProcess (const jam::Strings& arguments, const jam::File& workingDirectory, jam::Subprocess::Callbacks::Chunk onChunk = nullptr);

    JAM_DECLARE_NON_COPYABLE (Toolchain)
};
