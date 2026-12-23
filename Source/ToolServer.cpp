#include "ToolServer.h"

ToolServer::Run::Run (jam::Model& newModel, const jam::String& newRequestId)
{
    row.setProperty (Id::id, jam::PropertyValue { newRequestId });
    row.setProperty (Id::numMessages, jam::PropertyValue { 0 });
    row.setProperty (Id::exitCode, jam::PropertyValue { 0 });
    row.setProperty (Id::isOpen, jam::PropertyValue { 1 });
    newModel.getProperties().appendChild (row);

    client.onBytesReady = [this] (int numBytes)
    {
        if (numBytes > 0)
            parameters.store (numMessagesSlot, parameters.load<int> (numMessagesSlot) + 1);
    };

    client.onExit = [this] (int code)
    {
        parameters.store (exitCodeSlot, code);
        parameters.store (isOpenSlot, 0);
    };
}

ToolServer::Run::~Run()
{
    auto parent { row.getParent() };

    if (parent.isValid())
        parent.removeChild (row);
}

ToolServer::ToolServer()
{
    server.addTool (Id::run,
                    [this] (const jam::Identifier&, const jam::String& requestId, const jam::JsonDocument& document, const jam::Document::Element& arguments)
                    {
                        runTool (requestId, document, arguments);
                    });

    server.onCancelled = [this] (const jam::String& requestId)
    {
        if (runs.contains (requestId))
            runs.erase (requestId);
    };

    server.onInputClosed = [this]
    {
        runs.clear();
        quit();
    };

    model.getProperties().addListener (this);
}

ToolServer::~ToolServer()
{
    model.getProperties().removeListener (this);
}

const jam::String ToolServer::getApplicationName()
{
    return jam::String { ProjectInfo::projectName };
}

const jam::String ToolServer::getApplicationVersion()
{
    return jam::String { ProjectInfo::versionString };
}

void ToolServer::initialise (const jam::String&)
{
    server.start();
}

void ToolServer::shutdown()
{
}

void ToolServer::handleAsyncUpdate()
{
    closedRuns.clear();
}

void ToolServer::runTool (const jam::String& requestId, const jam::JsonDocument& document, const jam::Document::Element& arguments)
{
    static constexpr std::string_view elevationCommand { "sudo" };
    static constexpr std::string_view elevationOption { "-n" };
    const auto manifestPath { document.getString (document.get (arguments, Id::manifest)) };

    if (jam::File::isAbsolutePath (manifestPath))
    {
        const jam::File manifestFile { manifestPath };

        if (manifestFile.existsAsFile())
        {
            const auto config { jam::ConfigDocument::parse (manifestFile.loadFileAsString(), manifestFile.getFullPathName()) };
            const bool hasSample { config != nullptr and config->getProperties (Id::manifest).getChildWithName (jam::Identifier::toType (Id::sample)).isValid() };
            const auto childArguments (hasSample
                                           ? jam::Strings { elevationCommand, elevationOption, ProjectInfo::projectName, manifestFile.getFullPathName() }
                                           : jam::Strings { ProjectInfo::projectName, manifestFile.getFullPathName() });
            auto run { std::make_unique<Run> (model, requestId) };

            if (run->client.open (childArguments, manifestFile.getParentDirectory(), jam::StdioClient::wantStdOut | jam::StdioClient::wantStdErr, nullptr, bufferSize, maximumPeriodMilliseconds))
            {
                runs.emplace (requestId, std::move (run));
            }
            else
            {
                server.sendToolError (requestId, text::Diagnostics::failLaunch);
            }
        }
        else
        {
            server.sendToolError (requestId, text::Diagnostics::failNotFound + Id::diagnosticSeparator + manifestFile.getFileName());
        }
    }
    else
    {
        server.sendToolError (requestId, text::Diagnostics::failManifestPath);
    }
}

static std::string_view getLatestLine (std::string_view chunk)
{
    static constexpr std::string_view lineWhitespace { " \t\r\n" };
    std::string_view latest;
    size_t end { chunk.size() };

    while (end > 0 and latest.empty())
    {
        const size_t lineEnd { chunk.find_last_not_of (lineWhitespace, end - 1) };

        if (lineEnd == std::string_view::npos)
        {
            end = 0;
        }
        else
        {
            const size_t newlinePos { chunk.find_last_of ('\n', lineEnd) };
            const size_t lineStart { newlinePos == std::string_view::npos ? 0 : newlinePos + 1 };
            const size_t trimmedStart { chunk.find_first_not_of (lineWhitespace, lineStart) };

            if (trimmedStart != std::string_view::npos and trimmedStart <= lineEnd)
                latest = chunk.substr (trimmedStart, lineEnd - trimmedStart + 1);

            end = newlinePos == std::string_view::npos ? 0 : newlinePos;
        }
    }

    return latest;
}

void ToolServer::appendOutput (Run& run)
{
    static constexpr double indeterminateTotal { 0.0 };

    run.client.applyPendingData ([this, &run] (const char* data, int size)
    {
        if (size > 0)
        {
            const auto cap { static_cast<size_t> (jam::Subprocess::byteCap) };

            if (run.capture.getSize() <= cap)
            {
                const auto remaining { cap - run.capture.getSize() };
                const auto incoming { static_cast<size_t> (size) };

                if (incoming <= remaining)
                {
                    run.capture.append (data, incoming);
                }
                else
                {
                    const std::string_view notice { jam::Subprocess::truncationNotice };

                    run.capture.append (data, remaining);
                    run.capture.append (notice.data(), notice.size());
                }
            }

            if (const auto latestLine { getLatestLine ({ data, static_cast<size_t> (size) }) }; not latestLine.empty())
                server.sendProgress (jam::PropertyConvert::toString (run.row.getProperty (Id::id)),
                                     static_cast<double> (jam::PropertyConvert::toInt (run.row.getProperty (Id::numMessages))),
                                     indeterminateTotal,
                                     latestLine);
        }

        return size;
    });
}

void ToolServer::propertyChanged (jam::Properties& tree, const jam::Identifier& property)
{
    if (tree.hasType (jam::Identifier::toType (Id::run)))
    {
        const jam::String requestId { jam::PropertyConvert::toString (tree.getProperty (Id::id)) };

        if (runs.contains (requestId))
        {
            auto& run { *runs.at (requestId) };

            if (property == Id::numMessages)
            {
                appendOutput (run);
            }
            else if (property == Id::isOpen and jam::PropertyConvert::toInt (tree.getProperty (property)) == 0)
            {
                appendOutput (run);

                const int code { jam::PropertyConvert::toInt (tree.getProperty (Id::exitCode)) };
                const std::string_view outputView { run.capture.getView() };

                if (code == 0)
                {
                    server.sendResponse (requestId, [code, outputView] (jam::ModelContextServer::Content& content)
                    {
                        content.setMember (Id::exitCode, code);
                        content.setText (Id::output, [outputView] (const auto& appendText) { appendText (outputView); });
                    });
                }
                else
                {
                    server.sendToolError (requestId, outputView);
                }

                closedRuns.add (std::move (runs.at (requestId)));
                runs.erase (requestId);
                triggerAsyncUpdate();
            }
        }
    }
}
