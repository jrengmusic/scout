#include "Toolchain.h"

jam::Strings Toolchain::getToolchainArguments (std::string_view command, std::string_view flag)
{
    jam::Strings arguments;
    arguments.addTokens (flag, true);
    arguments.removeEmptyStrings();
    arguments.insert (0, command);

    for (int index { 0 }; index < arguments.size(); ++index)
    {
        const auto cleaned { jam::String { arguments.getView (index) }.replace (jam::String::charToString (Chars::doubleQuote), "") };
        arguments.set (index, cleaned);
    }

    return arguments;
}

int Toolchain::runProcess (const jam::Strings& arguments, const jam::File& workingDirectory, jam::Subprocess::Callbacks::Chunk onChunk)
{
    jam::WaitableEvent finished;
    int exitCode { EXIT_FAILURE };

    jam::Subprocess subprocess;
    subprocess.launch (arguments,
                       workingDirectory,
                       [&finished, &exitCode] (int processExitCode, const jam::String&)
                       {
                           exitCode = processExitCode;
                           finished.signal();
                       },
                       std::move (onChunk));

    finished.wait();

    return exitCode;
}
