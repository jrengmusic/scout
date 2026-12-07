#include "Toolchain.h"

jam::Strings Toolchain::getToolchainArguments (std::string_view command, std::string_view flag)
{
    jam::Strings arguments { command };
    arguments.addTokens (flag, true);
    arguments.removeEmptyStrings();

    for (int index { 0 }; index < arguments.size(); ++index)
    {
        const auto cleaned { jam::String { arguments.getView (index) }.replace (jam::String::charToString (Chars::doubleQuote), "") };
        arguments.set (index, cleaned);
    }

    return arguments;
}

juce::Result Toolchain::runProcess (const jam::Strings& arguments, const juce::File& workingDirectory, std::string_view diagnosticLine)
{
    juce::WaitableEvent finished;
    int exitCode { -1 };

    jam::Subprocess subprocess;
    subprocess.launch (arguments,
                       workingDirectory,
                       [&finished, &exitCode] (int processExitCode, const jam::String&)
                       {
                           exitCode = processExitCode;
                           finished.signal();
                       },
                       [] (std::string_view chunk, bool)
                       {
                           fwrite (chunk.data(), 1, chunk.size(), stdout);
                           fflush (stdout);
                       });

    finished.wait();

    if (exitCode != 0)
        return juce::Result::fail ((jam::String { diagnosticLine } + Id::diagnosticSeparator + text::Diagnostics::failToolchain).toJuceString());

    return juce::Result::ok();
}
