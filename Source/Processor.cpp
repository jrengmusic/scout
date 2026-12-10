#include "Processor.h"

static juce::ValueTree getBaseline (const juce::File& baselineFile)
{
    if (baselineFile.existsAsFile())
        return jam::ConfigDocument::parse (jam::String { baselineFile.loadFileAsString() }, jam::String { baselineFile.getFullPathName() })->getValueTree (Id::profile);

    return juce::ValueTree {};
}

Processor::Processor (const juce::File& newDocumentFile)
    : documentFile { newDocumentFile },
      manifest { jam::ConfigDocument::parse (jam::String { newDocumentFile.loadFileAsString() }, jam::String { newDocumentFile.getFullPathName() }) }
{
}

juce::Result Processor::generate()
{
    auto result { manifest != nullptr ? Validator {}.isValid (*manifest) : jam::ConfigDocument::isValid (jam::String { documentFile.loadFileAsString() }, jam::String { documentFile.getFullPathName() }) };

    if (result.wasOk())
        result = run();

    if (result.wasOk())
    {
        const auto manifestTree { manifest->getValueTree (Id::manifest) };
        const auto runTable { manifestTree.getChildWithName (jam::Identifier::toType (Id::run).toJuceIdentifier()) };

        if (runTable.isValid())
            result = runEpochs (runTable, manifestTree.getChildWithName (jam::Identifier::toType (Id::sample).toJuceIdentifier()));
    }

    return result;
}

juce::Result Processor::run()
{
    for (auto* table : manifest->getTables (Id::toolchain))
        for (auto* row : manifest->getTableRows (*table))
            if (const auto result { runToolchainRow (*row) }; not result.wasOk())
                return result;

    return juce::Result::ok();
}

juce::Result Processor::runToolchainRow (const jam::ConfigDocument::Element& row)
{
    const auto command { manifest->getTableValue (row, Id::command) };
    const auto flag { manifest->getTableValue (row, Id::flag) };
    const auto arguments { Toolchain::getToolchainArguments (command, flag) };
    const auto diagnosticLine { flag.isNotEmpty()
                                    ? command + static_cast<char> (Chars::space) + flag
                                    : command };

    return Toolchain::runProcess (arguments, documentFile.getParentDirectory(), diagnosticLine);
}

juce::Result Processor::runEpochs (const juce::ValueTree& runTable, const juce::ValueTree& sampleTable)
{
    const auto directory { documentFile.getParentDirectory() };
    const auto baselineName { jam::String { runTable[jam::Identifier::toType (Id::baseline).toJuceIdentifier()].toString() } };
    const auto baselineFile { directory.getChildFile (baselineName.toJuceString()) };

    if (baselineName.isEmpty() or baselineFile.existsAsFile())
    {
        const auto baselineResult { baselineName.isEmpty() ? juce::Result::ok() : jam::ConfigDocument::isValid (jam::String { baselineFile.loadFileAsString() }, jam::String { baselineFile.getFullPathName() }) };

        if (baselineResult.wasOk())
        {
            const auto commandFile { directory.getChildFile (runTable[jam::Identifier::toType (Id::command).toJuceIdentifier()].toString()) };
            const auto samplesFile { directory.getChildFile (runTable[jam::Identifier::toType (Id::samples).toJuceIdentifier()].toString()) };
            const auto epochs { static_cast<int> (runTable[jam::Identifier::toType (Id::epochs).toJuceIdentifier()]) };
            jassert (epochs > 0);

            Benchmark benchmark { commandFile, samplesFile, documentFile, sampleTable };

            for (int epoch { 0 }; epoch < epochs; ++epoch)
            {
                if (const auto result { benchmark.runEpoch() }; not result.wasOk())
                    return result;
            }

            return writeReport (runTable, benchmark.getProfiles (getBaseline (baselineFile)));
        }

        return baselineResult;
    }

    return juce::Result::fail ((text::Diagnostics::failNotFound + Id::diagnosticSeparator + jam::String { baselineFile.getFullPathName() }).toJuceString());
}

juce::Result Processor::writeReport (const juce::ValueTree& runTable, const juce::ValueTree& profiles)
{
    static constexpr const char* const dateTimeFormat { "%d-%m-%Y %H:%M" };
    const auto outputFile { documentFile.getParentDirectory().getChildFile (runTable[jam::Identifier::toType (Id::output).toJuceIdentifier()].toString()) };

    jam::Properties<jam::PropertyValue> properties;
    properties.set (Id::date, jam::String { juce::Time::getCurrentTime().formatted (dateTimeFormat) });

    if (ProfileReport::toFile (profiles, properties, outputFile))
        return juce::Result::ok();

    return juce::Result::fail ((jam::String { outputFile.getFullPathName() } + Id::diagnosticSeparator + text::Diagnostics::failOutputWrite).toJuceString());
}
