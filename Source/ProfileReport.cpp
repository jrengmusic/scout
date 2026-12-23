#include "ProfileReport.h"
#include "generated/Generated.h"

bool ProfileReport::toFile (const jam::Properties& profiles, const jam::HashMap<jam::Identifier, jam::PropertyValue>& properties, const jam::File& outputFile)
{
    auto document { jam::ConfigDocument::toDocument (profiles) };

    for (const auto benchmark : profiles)
        addChart (document, benchmark);

    document.addProperties (properties);

    return jam::MarkdownWriter { jam::MarkdownWriter::defaultLineWrap, { { Id::samples, jam::Profiler::samplesColumnWidth }, { Id::bins, jam::Profiler::samplesColumnWidth } } }.toFile (document, outputFile);
}

jam::Properties ProfileReport::getProfile (const jam::Identifier& benchmarkType,
                                           const jam::HashMap<jam::Identifier, jam::Array<jam::PropertyValue>>& samples,
                                           const jam::HashMap<jam::Identifier, int>& calls,
                                           const jam::HashMap<jam::Identifier, jam::String>& units,
                                           const jam::Properties& baselineProfile)
{
    jam::Properties profile { benchmarkType };

    for (const auto& [zoneKey, zoneSamples] : samples)
    {
        const Statistics statistics { zoneSamples };
        auto zone { getZone (zoneKey, statistics, calls.at (zoneKey), units.at (zoneKey)) };

        jam::Strings sampleTexts;

        for (const auto& sample : zoneSamples)
            sampleTexts.add (jam::PropertyConvert::toString (sample));

        zone.setProperty (Id::samples, jam::PropertyValue { std::move (sampleTexts) });

        addComparison (zone, statistics, baselineProfile);

        profile.appendChild (zone);
    }

    return profile;
}

jam::Properties ProfileReport::getProfile (const jam::Identifier& benchmarkType,
                                           const jam::HashMap<jam::Identifier, jam::Array<int64_t>>& bins,
                                           const jam::HashMap<jam::Identifier, jam::String>& units,
                                           const jam::Properties& baselineProfile)
{
    jam::Properties profile { benchmarkType };

    for (const auto& [zoneKey, zoneBins] : bins)
    {
        jam::Strings binTexts;

        for (const auto binCount : zoneBins)
            binTexts.add (jam::String { binCount });

        const Statistics statistics { zoneBins };
        auto zone { getZone (zoneKey, statistics, static_cast<int> (statistics.getCount()), units.at (zoneKey)) };
        zone.setProperty (Id::percentile, jam::PropertyValue { statistics.getPercentile() });
        zone.setProperty (Id::bins, jam::PropertyValue { std::move (binTexts) });

        addComparison (zone, statistics, baselineProfile);

        profile.appendChild (zone);
    }

    return profile;
}

jam::Properties ProfileReport::getZone (const jam::Identifier& zoneKey, const Statistics& statistics, int calls, std::string_view unit)
{
    jam::Properties zone { zoneKey };
    zone.setProperty (Id::value, jam::PropertyValue { statistics.getMedian() });
    zone.setProperty (Id::errorPercent, jam::PropertyValue { statistics.getErrorPercent() });
    zone.setProperty (Id::min, jam::PropertyValue { statistics.getMinimum() });
    zone.setProperty (Id::max, jam::PropertyValue { statistics.getMaximum() });
    zone.setProperty (Id::calls, jam::PropertyValue { calls });
    zone.setProperty (Id::unit, jam::PropertyValue { jam::String { unit } });
    return zone;
}

Statistics ProfileReport::getStatistics (const jam::Properties& baselineZone)
{
    const auto distributionKey { baselineZone.hasProperty (Id::bins) ? Id::bins : Id::samples };
    const auto distributionText { jam::PropertyConvert::toString (baselineZone.getProperty (distributionKey)) };
    const auto result { jam::ConfigDocument::getValueTypes().get (Id::numbers, jam::Strings::getView (distributionText)) };
    const auto* numbers { std::get_if<jam::Strings> (&result) };

    EXPECT (numbers != nullptr);

    if (baselineZone.hasProperty (Id::bins))
    {
        jam::Array<int64_t> zoneBins;

        for (int index { 0 }; index < numbers->size(); ++index)
            zoneBins.add (jam::Codec::Decimal::parseInteger<int64_t> (numbers->getView (index)));

        return Statistics { zoneBins };
    }

    jam::Array<jam::PropertyValue> zoneSamples;

    for (int index { 0 }; index < numbers->size(); ++index)
        zoneSamples.add (jam::PropertyValue { jam::String::getDoubleValue (numbers->getView (index)) });

    return Statistics { zoneSamples };
}

void ProfileReport::addComparison (jam::Properties& zone, const Statistics& statistics, const jam::Properties& baselineProfile)
{
    const auto baselineZone { baselineProfile.getChildWithName (jam::Identifier::toType (zone.getType())) };

    if (baselineZone.isValid())
    {
        const auto median { jam::PropertyConvert::toDouble (zone.getProperty (Id::value)) };
        const auto baselineMedian { jam::PropertyConvert::toDouble (baselineZone.getProperty (Id::value)) };

        zone.setProperty (Id::baseline, jam::PropertyValue { baselineMedian });

        zone.setProperty (Id::change,
                          jam::Utilities::exactlyEqual (baselineMedian, 0.0)
                              ? jam::PropertyValue { jam::String {} }
                              : jam::PropertyValue { (median - baselineMedian) / baselineMedian * Statistics::percentScale });

        zone.setProperty (Id::probability, jam::PropertyValue { Statistics::getProbability (statistics, getStatistics (baselineZone)) });
    }
}

void ProfileReport::addChart (jam::ConfigDocument& document, const jam::Properties& benchmark)
{
    jam::Array<jam::Identifier> units;

    for (const auto zone : benchmark)
        units.addIfNotAlreadyThere (jam::Identifier { jam::PropertyConvert::toString (zone.getProperty (Id::unit)) });

    for (const auto& unit : units)
        addChart (document, benchmark, unit);

    for (const auto zone : benchmark)
        if (zone.hasProperty (Id::bins))
            addDistribution (document, zone);
}

void ProfileReport::addChart (jam::ConfigDocument& document, const jam::Properties& benchmark, const jam::Identifier& unit)
{
    jam::Strings zones;
    jam::Array<double> medians;

    for (const auto zone : benchmark)
    {
        if (jam::Identifier { jam::PropertyConvert::toString (zone.getProperty (Id::unit)) } == unit)
        {
            zones.add (zone.getType().toString());
            medians.add (jam::PropertyConvert::toDouble (zone.getProperty (Id::value)));
        }
    }

    addChart (document, jam::Strings::getView (benchmark.getType().toString()), zones, jam::Strings::getView (unit.toString()), medians);
}

void ProfileReport::addChart (jam::ConfigDocument& document,
                              std::string_view title,
                              const jam::Strings& categories,
                              std::string_view yAxisLabel,
                              const jam::Array<double>& values)
{
    static const jam::SharedInstance<map::MermaidDiagramType> diagramTypes { std::in_place };

    jam::Properties series { Id::node };
    series.setProperty (Id::type, jam::PropertyValue { int { map::MermaidXy::Keyword::bar } });
    series.setProperty (Id::values, jam::PropertyValue { std::make_shared<const jam::MemoryBlock> (values.getData(), static_cast<size_t> (values.size()) * sizeof (double)) });

    jam::Properties chart { diagramTypes->get (map::MermaidDiagramType::xychartBeta) };
    chart.setProperty (Id::title, jam::PropertyValue { jam::String { title } });
    chart.setProperty (Id::xAxisCategories, jam::PropertyValue { categories });
    chart.setProperty (Id::yAxisLabel, jam::PropertyValue { jam::String { yAxisLabel } });
    chart.appendChild (series);

    auto* block { document.addChild (*document.getRoot(), Id::mermaid) };
    block->add<int> (Id::type, map::BlockType::mermaid);
    block->add<jam::String> (Id::info, jam::String { Id::mermaid.toString() });

    auto* chartText { document.addChild (*block, Id::text) };
    chartText->add<jam::String> (Id::text, jam::MermaidWriter {}.getText (jam::MermaidDiagram::toDocument (chart)));
}

void ProfileReport::addDistribution (jam::ConfigDocument& document, const jam::Properties& zone)
{
    const auto binsValue { zone.getProperty (Id::bins) };
    const auto* binCounts { std::get_if<jam::Strings> (&binsValue) };

    EXPECT (binCounts != nullptr);

    std::array<int64_t, jam::Profiler::numOctaves> octaveCounts {};

    for (int bin { 0 }; bin < binCounts->size(); ++bin)
        octaveCounts.at (static_cast<size_t> (bin / jam::Profiler::binsPerOctave)) += jam::Codec::Decimal::parseInteger<int64_t> (binCounts->getView (bin));

    const auto isOccupied { [] (int64_t count) { return count > 0; } };
    const auto firstOctave { static_cast<int> (std::distance (octaveCounts.begin(), std::find_if (octaveCounts.begin(), octaveCounts.end(), isOccupied))) };
    const auto lastOctave { static_cast<int> (std::distance (octaveCounts.begin(), std::find_if (octaveCounts.rbegin(), octaveCounts.rend(), isOccupied).base())) - 1 };

    EXPECT (firstOctave <= lastOctave);

    jam::Strings categories;
    jam::Array<double> counts;

    for (int octave { firstOctave }; octave <= lastOctave; ++octave)
    {
        categories.add (jam::String { static_cast<int64_t> (jam::Profiler::getBinNanoseconds (octave * jam::Profiler::binsPerOctave)) });
        counts.add (static_cast<double> (octaveCounts.at (static_cast<size_t> (octave))));
    }

    addChart (document, jam::Strings::getView (zone.getType().toString()), categories, jam::Strings::getView (Id::calls.toString()), counts);
}
