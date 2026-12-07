#include "ToolServer.h"

ToolServer::Run::Run (jam::Model& newModel, const jam::String& newRequestId)
    : numMessagesAttachment { numMessages, [this] (const juce::var& value) { row.setProperty (Id::numMessages.toJuceIdentifier(), value, nullptr); } },
      isOpenAttachment { isOpen, [this] (const juce::var& value)
                         {
                             row.setProperty (Id::exitCode.toJuceIdentifier(), exitCode.getValue(), nullptr);
                             row.setProperty (Id::isOpen.toJuceIdentifier(), value, nullptr);
                         } }
{
    row.setProperty (Id::id.toJuceIdentifier(), newRequestId.toJuceString(), nullptr);
    row.setProperty (Id::numMessages.toJuceIdentifier(), 0, nullptr);
    row.setProperty (Id::exitCode.toJuceIdentifier(), 0, nullptr);
    row.setProperty (Id::isOpen.toJuceIdentifier(), 1, nullptr);
    newModel.state.appendChild (row, nullptr);

    client.onBytesReady = [this] (int numBytes)
    {
        if (numBytes > 0)
            numMessages.setValue (numMessages.getValue() + 1);
    };

    client.onExit = [this] (int code)
    {
        exitCode.store (code);
        isOpen.setValue (0);
    };
}

ToolServer::ToolServer()
{
    server.addTool (jam::Strings::getView (Id::run.toString()),
                    [this] (const jam::Identifier&, const jam::String& requestId, const jam::JsonDocument& document, const jam::Document::Element& arguments)
                    {
                        runTool (requestId, document, arguments);
                    });

    server.onCancelled = [this] (const jam::String& requestId)
    {
        if (runs.contains (requestId))
        {
            model.state.removeChild (runs.at (requestId)->row, nullptr);
            runs.erase (requestId);
        }
    };

    server.onInputClosed = [this]
    {
        model.state.removeAllChildren (nullptr);
        runs.clear();
        quit();
    };

    model.state.addListener (this);
}

ToolServer::~ToolServer()
{
    model.state.removeListener (this);
}

const juce::String ToolServer::getApplicationName()
{
    return ProjectInfo::projectName;
}

const juce::String ToolServer::getApplicationVersion()
{
    return ProjectInfo::versionString;
}

bool ToolServer::moreThanOneInstanceAllowed()
{
    return true;
}

void ToolServer::initialise (const juce::String&)
{
    server.start();
}

void ToolServer::shutdown()
{
}

void ToolServer::anotherInstanceStarted (const juce::String&)
{
}

void ToolServer::systemRequestedQuit()
{
    quit();
}

void ToolServer::suspended()
{
}

void ToolServer::resumed()
{
}

void ToolServer::unhandledException (const std::exception*, const juce::String&, int)
{
}

void ToolServer::runTool (const jam::String& requestId, const jam::JsonDocument& document, const jam::Document::Element& arguments)
{
    const auto manifestPath { document.getString (document.get (arguments, jam::Strings::getView (Id::manifest.toString()))) };
    const auto manifestPathJuce { jam::String { manifestPath }.toJuceString() };

    if (juce::File::isAbsolutePath (manifestPathJuce))
    {
        const juce::File manifestFile { manifestPathJuce };

        if (manifestFile.existsAsFile())
        {
            const auto config { jam::ConfigDocument::parse (jam::String { manifestFile.loadFileAsString() }, jam::String { manifestFile.getFullPathName() }) };
            const bool hasSample { config != nullptr and config->getValueTree (Id::manifest).getChildWithName (jam::Identifier::toType (Id::sample).toJuceIdentifier()).isValid() };
            const auto childArguments { hasSample
                                            ? jam::Strings { "sudo", "-n", ProjectInfo::projectName, jam::String { manifestFile.getFullPathName() } }
                                            : jam::Strings { ProjectInfo::projectName, jam::String { manifestFile.getFullPathName() } } };
            auto run { std::make_unique<Run> (model, requestId) };

            if (run->client.open (childArguments, manifestFile.getParentDirectory(), jam::StdioClient::wantStdOut | jam::StdioClient::wantStdErr, nullptr, bufferSize, maximumPeriodMilliseconds))
            {
                runs.emplace (requestId, std::move (run));
            }
            else
            {
                model.state.removeChild (run->row, nullptr);
                server.sendToolError (requestId, "failed to launch scout");
            }
        }
        else
        {
            server.sendToolError (requestId, text::Diagnostics::failNotFound + Id::diagnosticSeparator + jam::String { manifestFile.getFileName() });
        }
    }
    else
    {
        server.sendToolError (requestId, "manifest is not an absolute path");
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
            const auto& current { run.row[Id::output.toJuceIdentifier()] };
            juce::MemoryBlock capture;

            if (const auto* existing { current.getBinaryData() }; existing != nullptr)
                capture = *existing;

            const auto cap { static_cast<size_t> (jam::Subprocess::byteCap) };

            if (capture.getSize() <= cap)
            {
                const auto remaining { cap - capture.getSize() };
                const auto incoming { static_cast<size_t> (size) };

                if (incoming <= remaining)
                {
                    capture.append (data, incoming);
                }
                else
                {
                    const std::string_view notice { jam::Subprocess::truncationNotice };

                    capture.append (data, remaining);
                    capture.append (notice.data(), notice.size());
                }

                run.row.setProperty (Id::output.toJuceIdentifier(), capture, nullptr);
            }

            if (const auto latestLine { getLatestLine ({ data, static_cast<size_t> (size) }) }; not latestLine.empty())
                server.sendProgress (jam::String { run.row[Id::id.toJuceIdentifier()].toString() }, static_cast<double> (static_cast<int> (run.row[Id::numMessages.toJuceIdentifier()])), indeterminateTotal, latestLine);
        }

        return size;
    });
}

void ToolServer::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    if (tree.hasType (jam::Identifier::toType (Id::run).toJuceIdentifier()))
    {
        const jam::String requestId { tree[Id::id.toJuceIdentifier()].toString() };
        if (runs.contains (requestId))
        {
            const jam::Identifier propertyId { property };
            if (propertyId == Id::numMessages)
            {
                appendOutput (*runs.at (requestId));
            }
            else if (propertyId == Id::isOpen and static_cast<int> (tree[property]) == 0)
            {
                appendOutput (*runs.at (requestId));

                const int code { static_cast<int> (tree[Id::exitCode.toJuceIdentifier()]) };
                const auto& outputProperty { tree[Id::output.toJuceIdentifier()] };
                const auto* capture { outputProperty.getBinaryData() };
                const std::string_view outputView { capture != nullptr ? std::string_view { static_cast<const char*> (capture->getData()), capture->getSize() } : std::string_view {} };

                if (code == 0)
                {
                    server.sendResponse (requestId, [code, outputView] (jam::ModelContextServer::Content& content)
                    {
                        content.setMember (jam::Strings::getView (Id::exitCode.toString()), code);
                        content.setText (jam::Strings::getView (Id::output.toString()), [outputView] (const auto& appendText) { appendText (outputView); });
                    });
                }
                else
                {
                    server.sendToolError (requestId, outputView);
                }

                model.state.removeChild (tree, nullptr);
                runs.erase (requestId);
            }
        }
    }
}
