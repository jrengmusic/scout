#include "ProfileReport.h"
#include "generated/Generated.h"

bool ProfileReport::toFile (const juce::ValueTree& profiles, const jam::Properties<jam::PropertyValue>& properties, const juce::File& outputFile)
{
    auto document { jam::ConfigDocument::toDocument (profiles) };

    for (const auto& benchmark : profiles)
        addChart (document, benchmark);

    document.addProperties (properties);

    return jam::MarkdownWriter { jam::MarkdownWriter::defaultLineWrap, { { Id::samples, jam::Profiler::samplesColumnWidth }, { Id::bins, jam::Profiler::samplesColumnWidth } } }.toFile (document, outputFile);
}

juce::ValueTree ProfileReport::getProfile (const jam::Identifier& benchmarkType,
                                           const jam::HashMap<jam::Identifier, juce::Array<juce::var>>& samples,
                                           const jam::HashMap<jam::Identifier, int>& calls,
                                           const jam::HashMap<jam::Identifier, jam::String>& units,
                                           const juce::ValueTree& baselineProfile)
{
    juce::ValueTree profile { benchmarkType.toJuceIdentifier() };

    for (const auto& [zoneKey, zoneSamples] : samples)
    {
        const Statistics statistics { zoneSamples };
        auto zone { getZone (zoneKey, statistics, calls.at (zoneKey), units.at (zoneKey)) };
        zone.setProperty (Id::samples.toJuceIdentifier(), juce::var (zoneSamples), nullptr);

        const auto baselineZone { baselineProfile.getChildWithName (jam::Identifier::toType (zoneKey).toJuceIdentifier()) };
        if (baselineZone.isValid())
            addComparison (zone, statistics, baselineZone);

        profile.appendChild (zone, nullptr);
    }

    return profile;
}

juce::ValueTree ProfileReport::getProfile (const jam::Identifier& benchmarkType,
                                           const jam::HashMap<jam::Identifier, jam::Array<juce::int64>>& bins,
                                           const jam::HashMap<jam::Identifier, jam::String>& units,
                                           const juce::ValueTree& baselineProfile)
{
    juce::ValueTree profile { benchmarkType.toJuceIdentifier() };

    for (const auto& [zoneKey, zoneBins] : bins)
    {
        juce::Array<juce::var> binCounts;

        for (const auto binCount : zoneBins)
            binCounts.add (juce::var (binCount));

        const Statistics statistics { zoneBins };
        auto zone { getZone (zoneKey, statistics, static_cast<int> (statistics.getCount()), units.at (zoneKey)) };
        zone.setProperty (Id::percentile.toJuceIdentifier(), statistics.getPercentile(), nullptr);
        zone.setProperty (Id::bins.toJuceIdentifier(), juce::var (binCounts), nullptr);

        const auto baselineZone { baselineProfile.getChildWithName (jam::Identifier::toType (zoneKey).toJuceIdentifier()) };
        if (baselineZone.isValid())
            addComparison (zone, statistics, baselineZone);

        profile.appendChild (zone, nullptr);
    }

    return profile;
}

juce::ValueTree ProfileReport::getZone (const jam::Identifier& zoneKey, const Statistics& statistics, int calls, std::string_view unit)
{
    juce::ValueTree zone { zoneKey.toJuceIdentifier() };
    zone.setProperty (Id::value.toJuceIdentifier(), statistics.getMedian(), nullptr);
    zone.setProperty (Id::errorPercent.toJuceIdentifier(), statistics.getErrorPercent(), nullptr);
    zone.setProperty (Id::min.toJuceIdentifier(), statistics.getMinimum(), nullptr);
    zone.setProperty (Id::max.toJuceIdentifier(), statistics.getMaximum(), nullptr);
    zone.setProperty (Id::calls.toJuceIdentifier(), calls, nullptr);
    zone.setProperty (Id::unit.toJuceIdentifier(), jam::String { unit }.toJuceString(), nullptr);
    return zone;
}

Statistics ProfileReport::getStatistics (const juce::ValueTree& baselineZone)
{
    const auto distributionKey { baselineZone.hasProperty (Id::bins.toJuceIdentifier()) ? Id::bins : Id::samples };
    const auto distributionText { baselineZone[distributionKey.toJuceIdentifier()].toString() };
    auto distributionView { jam::Strings::getView (distributionText) };
    const auto result { jam::ConfigDocument::getValueTypes().get (Id::numbers, distributionView) };
    const auto& numbers { *result.getArray() };

    if (baselineZone.hasProperty (Id::bins.toJuceIdentifier()))
    {
        jam::Array<juce::int64> zoneBins;

        for (const auto& number : numbers)
            zoneBins.add (static_cast<juce::int64> (number));

        return Statistics { zoneBins };
    }

    return Statistics { numbers };
}

void ProfileReport::addComparison (juce::ValueTree& zone, const Statistics& statistics, const juce::ValueTree& baselineZone)
{
    const auto median { static_cast<double> (zone[Id::value.toJuceIdentifier()]) };
    const auto baselineMedian { static_cast<double> (baselineZone[Id::value.toJuceIdentifier()]) };

    zone.setProperty (Id::baseline.toJuceIdentifier(), baselineMedian, nullptr);

    zone.setProperty (Id::change.toJuceIdentifier(),
                      jam::Math::exactlyEqual (baselineMedian, 0.0)
                          ? juce::var { juce::String() }
                          : juce::var { (median - baselineMedian) / baselineMedian * Statistics::percentScale },
                      nullptr);

    zone.setProperty (Id::probability.toJuceIdentifier(), Statistics::getProbability (statistics, getStatistics (baselineZone)), nullptr);
}

void ProfileReport::addChart (jam::ConfigDocument& document, const juce::ValueTree& benchmark)
{
    juce::Array<jam::Identifier> units;

    for (const auto& zone : benchmark)
        units.addIfNotAlreadyThere (jam::Identifier { jam::String { zone[Id::unit.toJuceIdentifier()].toString() } });

    for (const auto& unit : units)
        addChart (document, benchmark, unit);

    for (const auto& zone : benchmark)
        if (zone.hasProperty (Id::bins.toJuceIdentifier()))
            addDistribution (document, zone);
}

void ProfileReport::addChart (jam::ConfigDocument& document, const juce::ValueTree& benchmark, const jam::Identifier& unit)
{
    juce::Array<juce::var> zones;
    juce::Array<juce::var> medians;

    for (const auto& zone : benchmark)
    {
        if (jam::Identifier { jam::String { zone[Id::unit.toJuceIdentifier()].toString() } } == unit)
        {
            zones.add (zone.getType().toString());
            medians.add (zone[Id::value.toJuceIdentifier()]);
        }
    }

    addChart (document, jam::Strings::getView (benchmark.getType().toString()), zones, jam::Strings::getView (unit.toString()), medians);
}

void ProfileReport::addChart (jam::ConfigDocument& document,
                              std::string_view title,
                              const juce::Array<juce::var>& categories,
                              std::string_view yAxisLabel,
                              const juce::Array<juce::var>& values)
{
    static constexpr int fenceWidth { 3 };

    static const jam::SharedInstance<map::MermaidDiagramType> diagramTypes { std::in_place };

    const juce::ValueTree chart { diagramTypes->get (map::MermaidDiagramType::xychartBeta).toJuceIdentifier(),
                                  { { Id::title.toJuceIdentifier(), jam::String { title }.toJuceString() },
                                    { Id::xAxisCategories.toJuceIdentifier(), juce::var (categories) },
                                    { Id::yAxisLabel.toJuceIdentifier(), jam::String { yAxisLabel }.toJuceString() } },
                                  { { Id::node.toJuceIdentifier(),
                                      { { Id::type.toJuceIdentifier(), int { map::MermaidXy::Keyword::bar } },
                                        { Id::values.toJuceIdentifier(), juce::var (values) } } } } };
    jam::String marker;

    for (int count { 0 }; count < fenceWidth; ++count)
        marker.pushBack (static_cast<char> (Chars::backtick));

    auto* block { document.addChild (*document.getRoot(), Id::mermaid) };
    block->add<int> (Id::type, map::BlockType::mermaid);
    block->add<jam::String> (Id::marker, marker);
    block->add<jam::String> (Id::info, jam::String { Id::mermaid.toString() });

    auto* chartText { document.addChild (*block, Id::text) };
    chartText->add<jam::String> (Id::text, jam::MermaidWriter {}.getText (jam::MermaidDiagram::toDocument (chart)));
}

void ProfileReport::addDistribution (jam::ConfigDocument& document, const juce::ValueTree& zone)
{
    const auto& binCounts { *zone[Id::bins.toJuceIdentifier()].getArray() };
    std::array<juce::int64, jam::Profiler::numOctaves> octaveCounts {};

    for (int bin { 0 }; bin < binCounts.size(); ++bin)
        octaveCounts.at (static_cast<size_t> (bin / jam::Profiler::binsPerOctave)) += static_cast<juce::int64> (binCounts.getReference (bin));

    const auto isOccupied { [] (juce::int64 count) { return count > 0; } };
    const auto firstOctave { static_cast<int> (std::distance (octaveCounts.begin(), std::find_if (octaveCounts.begin(), octaveCounts.end(), isOccupied))) };
    const auto lastOctave { static_cast<int> (std::distance (octaveCounts.begin(), std::find_if (octaveCounts.rbegin(), octaveCounts.rend(), isOccupied).base())) - 1 };

    jassert (firstOctave <= lastOctave);

    juce::Array<juce::var> categories;
    juce::Array<juce::var> counts;

    for (int octave { firstOctave }; octave <= lastOctave; ++octave)
    {
        categories.add (jam::String { static_cast<juce::int64> (jam::Profiler::getBinNanoseconds (octave * jam::Profiler::binsPerOctave)) }.toJuceString());
        counts.add (static_cast<double> (octaveCounts.at (static_cast<size_t> (octave))));
    }

    addChart (document, jam::Strings::getView (zone.getType().toString()), categories, jam::Strings::getView (Id::calls.toString()), counts);
}
