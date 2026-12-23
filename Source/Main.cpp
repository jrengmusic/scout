/**
 * @file Main.cpp
 * @brief The command line of scout: it selects one request, runs it, and turns its result into an exit code.
 *
 * Nothing below this file prints a failure or ends the process. Each layer
 * returns its result, so the text and the exit code have one source.
 */

#include <jam.h>
#include "generated/Generated.h"
#include "Processor.h"
#include "ToolServer.h"
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

/** @brief Prints the banner above the guide. Only a request for help prints it, so the output of a run stays free of it. */
static void printBanner()
{
    for (const auto& [name, text] : map::banner)
        printf ("%s\n", text.c_str());
}

/**
 * @brief Prints a failure in the one form that a script can search for.
 *
 * The text goes to stderr, because stdout can hold the output of a build. It
 * starts with the project name, because the reader can see it between the lines
 * of other tools.
 *
 * @param message  The failure text.
 */
static void printError (std::string_view message)
{
    fprintf (stderr, "%s\n", (ProjectInfo::projectName + Id::diagnosticSeparator + message).c_str());
}

static constexpr int flagArgIndex { 1 };///< The position of the first argument. It is an option or the manifest.
static constexpr int postFlagArgIndex { 2 };///< The position of an option that follows the manifest.
static constexpr int flagOnlyArgumentCount { 2 };///< The size of the list for the program and one argument.
static constexpr int postFlagArgumentCount { 3 };///< The size of the list for the program, a manifest and one option.

/**
 * @brief Returns the arguments as UTF-8 text on each platform.
 *
 * Windows gives `main` the arguments in the code page of the user, where a path
 * can lose characters. Thus the Windows form reads the wide command line again
 * and ignores its parameters.
 *
 * @return The program, then each argument.
 */

#if JAM_WINDOWS
static jam::Strings getCommandLineArguments (int, char*[])
{
    return jam::ChildProcess::getArguments (jam::Codec::Utf16::fromWideString (GetCommandLineW()));
}
#else
static jam::Strings getCommandLineArguments (int argc, char* argv[])
{
    return jam::Strings (argv, argc);
}
#endif

/**
 * @brief Answers if the user asks for an option, alone or after a manifest.
 *
 * The second form lets a user add an option to a command that is already on the
 * line.
 *
 * @param arguments  The program, then each argument.
 * @param option     The option text.
 * @return @c true when the option is there and no other argument follows.
 */
static bool hasOption (const jam::Strings& arguments, const jam::Identifier& option)
{
    const auto optionText { jam::Strings::getView (option) };

    return (arguments.size() == flagOnlyArgumentCount and arguments.getView (flagArgIndex).compare (optionText) == 0)
           or (arguments.size() == postFlagArgumentCount and arguments.getView (postFlagArgIndex).compare (optionText) == 0);
}

/**
 * @brief Answers if a client starts scout as a server.
 *
 * The option is valid only alone. A server takes its manifests from the calls,
 * so a manifest before the option is a mistake.
 *
 * @param arguments  The program, then each argument.
 * @return @c true when the one argument is the server option.
 */
static bool isMcp (const jam::Strings& arguments)
{
    return arguments.size() == flagOnlyArgumentCount and arguments.getView (flagArgIndex).compare (jam::Strings::getView (Id::mcpOption)) == 0;
}

/**
 * @brief Makes the application object when the message loop asks for it, and not before.
 *
 * @return The server.
 */
static std::unique_ptr<jam::ApplicationBase> createToolServer()
{
    return std::make_unique<ToolServer>();
}

/**
 * @brief Runs the message loop that the server needs.
 *
 * Only the server needs a loop. A manifest runs without one, so each plain run
 * starts faster. The loop gets the program path and no option, because the option
 * already did its work.
 *
 * @param programPath  The path that started scout.
 * @return The exit code of the loop. It returns when the client closes the input.
 */
static int runToolServer (const char* programPath)
{
    const char* toolArguments[] { programPath };

    jam::ApplicationBase::createInstance = &createToolServer;
    return jam::ApplicationBase::main (static_cast<int> (std::size (toolArguments)), toolArguments);
}

/**
 * @brief Prints the version with the commit, because two builds of one version can differ.
 */
static void writeVersion()
{
    const auto versionLine { jam::String { ProjectInfo::projectName }
                             + static_cast<char> (Chars::space)
                             + ProjectInfo::versionString
                             + static_cast<char> (Chars::space)
                             + static_cast<char> (Chars::openParen) + CAST_COMMIT
                             + static_cast<char> (Chars::closeParen) };
    printf ("%s\n", versionLine.c_str());
}

/**
 * @brief Answers if a person looks at the output, so that a script or a pipe gets no text for persons.
 * @returns @c true when stdout is a terminal.
 */
static bool isTerminalOutput() noexcept
{
#ifdef _WIN32
    return _isatty (_fileno (stdout)) != 0;
#else
    return isatty (fileno (stdout)) != 0;
#endif
}

/**
 * @brief Tells a person that the run is complete, because a good run can end without any other text.
 *
 * A script reads the exit code and does not need the line.
 */
static void printDone()
{
    if (isTerminalOutput())
    {
        const auto doneLine { ProjectInfo::projectName + Id::diagnosticSeparator + text::Diagnostics::done };
        printf ("%s\n", doneLine.c_str());
    }
}

/**
 * @brief Prints the banner and the guide.
 *
 * The build already made the guide into terminal text and put it into the
 * binary. Thus the function only copies bytes, and scout needs no markdown
 * renderer at run time. A missing guide is a fault of the build and not of the
 * user.
 */
static void printBannerAndHelp()
{
    static const auto newlineText { jam::String::charToString (Chars::newline) };

    printBanner();
    printf ("%s", newlineText.c_str());
    const auto [data, size] { BinaryData::fetcher (files::scoutHelp.toString().c_str()) };
    EXPECT (data != nullptr);
    fwrite (data, sizeof (char), static_cast<size_t> (size), stdout);
}

/**
 * @brief Runs one manifest and turns its result into text and an exit code.
 *
 * @param documentFile  A manifest that exists.
 * @returns @c EXIT_SUCCESS when the run is complete, or @c EXIT_FAILURE after the failure text.
 */
static int runDocument (const jam::File& documentFile)
{
    const auto result { Processor { documentFile }.generate() };

    if (result.wasOk())
    {
        printDone();
        return EXIT_SUCCESS;
    }

    printError (result.getErrorMessage());
    return EXIT_FAILURE;
}

/**
 * @brief Shows the guide to a user whose argument names no file, because that argument is often a wrong guess.
 *
 * The failure text comes last, so it stays visible below the long guide.
 *
 * @param documentFile  The file that does not exist.
 * @returns @c EXIT_FAILURE, because a script must see that no run happened.
 */
static int runDocumentNotFound (const jam::File& documentFile)
{
    printBannerAndHelp();
    printError (text::Diagnostics::failNotFound + Id::diagnosticSeparator + documentFile.getFileName());
    return EXIT_FAILURE;
}

/**
 * @brief Returns the real manifest file, because all paths of the manifest start from its folder.
 *
 * A link can be in a different folder than its target. Without the link step,
 * scout would look for the files of the manifest beside the link.
 *
 * @pre @p arguments holds the manifest at `flagArgIndex`.
 *
 * @param arguments  The program, then each argument.
 * @returns The manifest file. It can be absent. The caller checks it.
 */
static jam::File getDocumentFile (const jam::Strings& arguments)
{
    return jam::File::getCurrentWorkingDirectory().getChildFile (arguments.at (flagArgIndex)).getLinkedTarget();
}

/**
 * @brief Selects the one request that the arguments make.
 *
 * The order is important. The options come first, so `scout \<manifest\> --help`
 * prints the guide and does not start a run. A second argument that is no known
 * option stops the call. scout does not ignore it, because the user expects an
 * effect from it.
 *
 * No argument is a request for the guide and not a mistake.
 *
 * @param arguments    The program, then each argument.
 * @param programPath  The path that started scout. Only the server needs it.
 * @returns @c EXIT_SUCCESS when the request succeeds, or @c EXIT_FAILURE after its failure text.
 */
static int runCommandLine (const jam::Strings& arguments, const char* programPath)
{
    if (hasOption (arguments, Id::versionOption))
    {
        writeVersion();
        return EXIT_SUCCESS;
    }

    if (hasOption (arguments, Id::helpOption))
    {
        printBannerAndHelp();
        return EXIT_SUCCESS;
    }

    if (isMcp (arguments))
        return runToolServer (programPath);

    if (arguments.size() == flagOnlyArgumentCount)
    {
        const auto documentFile { getDocumentFile (arguments) };

        if (documentFile.existsAsFile())
            return runDocument (documentFile);

        return runDocumentNotFound (documentFile);
    }

    if (arguments.size() > flagOnlyArgumentCount)
    {
        printError (arguments.at (postFlagArgIndex) + Id::diagnosticSeparator + text::Diagnostics::failFlagUnknown);
        return EXIT_FAILURE;
    }

    printBannerAndHelp();
    return EXIT_SUCCESS;
}

/**
 * @brief Prepares the terminal, then runs the request.
 *
 * The Windows console needs the UTF-8 code page for the banner and the guide.
 * The screen is cleared only for a person. In a pipe, and for the client of the
 * server, those bytes would damage the output.
 *
 * @param argc  The number of arguments.
 * @param argv  The arguments.
 * @returns The exit code of the request.
 */
int main (int argc, char* argv[])
{
#ifdef _WIN32
    SetConsoleOutputCP (CP_UTF8);
#endif

    if (isTerminalOutput())
    {
        const auto [data, size] { BinaryData::fetcher (files::screenErase.toString().c_str()) };
        EXPECT (data != nullptr);
        fwrite (data, sizeof (char), static_cast<size_t> (size), stdout);
        fflush (stdout);
    }

    const jam::Strings arguments (getCommandLineArguments (argc, argv));
    return runCommandLine (arguments, argv[0]);
}
