#include "Processor.h"

static jam::Properties getBaseline (const jam::File& baselineFile)
{
    if (baselineFile.existsAsFile())
        return jam::ConfigDocument::parse (baselineFile.loadFileAsString(), baselineFile.getFullPathName())->getProperties (Id::profile);

    return jam::Properties {};
}

Processor::Processor (const jam::File& newDocumentFile)
    : documentFile { newDocumentFile },
      manifest { jam::ConfigDocument::parse (newDocumentFile.loadFileAsString(), newDocumentFile.getFullPathName()) }
{
}

jam::Result Processor::generate()
{
    auto result { manifest != nullptr ? Validator {}.isValid (*manifest) : jam::ConfigDocument::isValid (documentFile.loadFileAsString(), documentFile.getFullPathName()) };

    if (result.wasOk())
        result = run();

    if (result.wasOk())
    {
        const auto manifestTree { manifest->getProperties (Id::manifest) };
        const auto runTable { manifestTree.getChildWithName (jam::Identifier::toType (Id::run)) };

        if (runTable.isValid())
            result = runEpochs (runTable, manifestTree.getChildWithName (jam::Identifier::toType (Id::sample)));
    }

    return result;
}

jam::Result Processor::run()
{
    for (auto* table : manifest->getTables (Id::toolchain))
        for (auto* row : manifest->getTableRows (*table))
            if (const auto result { runToolchainRow (*row) }; not result.wasOk())
                return result;

    return jam::Result::ok();
}

jam::Result Processor::runToolchainRow (const jam::ConfigDocument::Element& row)
{
    const auto command { manifest->getTableValue (row, Id::command) };
    const auto flag { manifest->getTableValue (row, Id::flag) };
    const auto arguments { Toolchain::getToolchainArguments (command, flag) };
    const auto diagnosticLine { flag.isNotEmpty()
                                    ? command + static_cast<char> (Chars::space) + flag
                                    : command };
    const auto exitCode { Toolchain::runProcess (arguments, documentFile.getParentDirectory(), [] (std::string_view chunk, bool)
    {
        fwrite (chunk.data(), 1, chunk.size(), stdout);
        fflush (stdout);
    }) };

    return exitCode == EXIT_SUCCESS
               ? jam::Result::ok()
               : jam::Result::fail (diagnosticLine + Id::diagnosticSeparator + text::Diagnostics::failToolchain);
}

jam::Result Processor::runEpochs (const jam::Properties& runTable, const jam::Properties& sampleTable)
{
    const auto directory { documentFile.getParentDirectory() };
    const auto baselineName { jam::PropertyConvert::toString (runTable.getProperty (jam::Identifier::toType (Id::baseline))) };
    const auto baselineFile { directory.getChildFile (baselineName) };

    if (baselineName.isEmpty() or baselineFile.existsAsFile())
    {
        const auto baselineResult { baselineName.isEmpty() ? jam::Result::ok() : jam::ConfigDocument::isValid (baselineFile.loadFileAsString(), baselineFile.getFullPathName()) };

        if (baselineResult.wasOk())
        {
            const auto baseline { getBaseline (baselineFile) };
            const auto commandFile { directory.getChildFile (jam::PropertyConvert::toString (runTable.getProperty (jam::Identifier::toType (Id::command)))) };
            const auto samplesFile { directory.getChildFile (jam::PropertyConvert::toString (runTable.getProperty (jam::Identifier::toType (Id::samples)))) };
            const auto epochs { jam::PropertyConvert::toInt (runTable.getProperty (jam::Identifier::toType (Id::epochs))) };

            Benchmark benchmark { commandFile, samplesFile, documentFile, sampleTable };

            for (int epoch { 0 }; epoch < epochs; ++epoch)
            {
                if (const auto result { benchmark.runEpoch() }; not result.wasOk())
                    return result;
            }

            return writeReport (runTable, benchmark.getProfiles (baseline));
        }

        return baselineResult;
    }

    return jam::Result::fail (text::Diagnostics::failNotFound + Id::diagnosticSeparator + baselineFile.getFullPathName());
}

jam::Result Processor::writeReport (const jam::Properties& runTable, const jam::Properties& profiles)
{
    static constexpr const char* const dateTimeFormat { "%d-%m-%Y %H:%M" };
    const auto outputFile { documentFile.getParentDirectory().getChildFile (jam::PropertyConvert::toString (runTable.getProperty (jam::Identifier::toType (Id::output)))) };

    jam::HashMap<jam::Identifier, jam::PropertyValue> properties;
    properties.set (Id::date, jam::PropertyValue { jam::Time::getCurrentTime().formatted (jam::String { dateTimeFormat }, true) });

    if (ProfileReport::toFile (profiles, properties, outputFile))
        return jam::Result::ok();

    return jam::Result::fail (outputFile.getFullPathName() + Id::diagnosticSeparator + text::Diagnostics::failOutputWrite);
}
