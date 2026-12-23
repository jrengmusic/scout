#pragma once
#include <jam.h>
#include "Statistics.h"

/**
 * @brief Turns the samples of a run into a report that a person reads and that a later run reads as its baseline.
 *
 * The two readers set the format. A person needs the charts and the statistics.
 * A later run needs the samples or the bins, because it must test the two sets
 * against each other. Thus each row holds its source values and not only the
 * result. A markdown document serves both readers.
 *
 * The type holds no state. Each function builds a complete table or adds a
 * complete part of the document.
 */
class ProfileReport
{
public:
    /**
     * @brief Writes the complete report. Call it one time, after the last epoch.
     *
     * The tables come first and the charts after them, because a chart shows the
     * values of its table and adds none.
     *
     * The `samples` and `bins` columns wrap at a part of the line width. A zone
     * can hold thousands of bins, and one such cell would make each row of the table
     * as wide as itself.
     *
     * @param profiles    The tables of the run, with their comparisons.
     * @param properties  The front matter of the report.
     * @param outputFile  The report file. The writer creates its folder when it does not exist.
     * @returns @c true when the write succeeds, or @c false when it fails.
     */
    static bool toFile (const jam::Properties& profiles, const jam::HashMap<jam::Identifier, jam::PropertyValue>& properties, const jam::File& outputFile);

    /**
     * @brief Returns the table that shows the time of each zone in one epoch.
     *
     * Use it for the rows that hold one value for each epoch. Each row also holds
     * all its samples, so that a later run can use this report as its baseline.
     *
     * @param benchmarkType    The type of the table.
     * @param samples          One sample for each epoch, for each zone.
     * @param calls            The number of calls of each zone in one epoch.
     * @param units            The unit of each zone.
     * @param baselineProfile  The same table of an earlier report. It is not valid when no such table exists.
     * @returns The complete table.
     */
    static jam::Properties getProfile (const jam::Identifier& benchmarkType,
                                       const jam::HashMap<jam::Identifier, jam::Array<jam::PropertyValue>>& samples,
                                       const jam::HashMap<jam::Identifier, int>& calls,
                                       const jam::HashMap<jam::Identifier, jam::String>& units,
                                       const jam::Properties& baselineProfile);

    /**
     * @brief Returns the table that shows the time of one call of each zone.
     *
     * Use it for the merged bins of all epochs. The `percentile` column exists only
     * here, because the slow calls show only in many calls. Each row also holds
     * its bins, so that a later run can use this report as its baseline.
     *
     * @param benchmarkType    The type of the table.
     * @param bins             The merged bins of each zone.
     * @param units            The unit of each zone.
     * @param baselineProfile  The same table of an earlier report. It is not valid when no such table exists.
     * @returns The complete table.
     */
    static jam::Properties getProfile (const jam::Identifier& benchmarkType,
                                       const jam::HashMap<jam::Identifier, jam::Array<int64_t>>& bins,
                                       const jam::HashMap<jam::Identifier, jam::String>& units,
                                       const jam::Properties& baselineProfile);

private:
    /**
     * @brief Returns the columns that both tables share, so that the two tables cannot differ in them.
     *
     * @param zoneKey     The name of the zone.
     * @param statistics  The statistics of the zone.
     * @param calls       The number of calls behind the row.
     * @param unit        The unit of the values.
     * @returns A row that still needs its source values and its comparison.
     */
    static jam::Properties getZone (const jam::Identifier& zoneKey, const Statistics& statistics, int calls, std::string_view unit);

    /**
     * @brief Reads the source values of a baseline row again, because its median alone cannot show if a change is noise.
     *
     * A row holds bins or samples, and never both. The function takes the bins when they exist.
     *
     * @param baselineZone  The row of the earlier report.
     * @returns The statistics of that row.
     */
    static Statistics getStatistics (const jam::Properties& baselineZone);

    /**
     * @brief Adds the change from the baseline and the probability that the change is noise.
     *
     * The two values belong together. A large change with a high probability
     * proves nothing.
     *
     * A zone that the baseline does not hold gets no comparison. This is normal
     * for a new zone, and it is not a failure. When the median of the baseline is
     * 0, the change stays empty, because a percentage of 0 does not exist. The
     * probability is still valid then.
     *
     * @param zone             The row of this run. It receives the columns.
     * @param statistics       The statistics of the row.
     * @param baselineProfile  The same table of an earlier report. It is not valid when no such table exists.
     */
    static void addComparison (jam::Properties& zone, const Statistics& statistics, const jam::Properties& baselineProfile);

    /**
     * @brief Adds all charts of one table.
     *
     * The rows of one table can have different units. A time and a count share no
     * axis, so each unit gets its own chart. A zone that holds bins also gets a
     * chart of its calls, because two groups of calls do not show in a median.
     *
     * @param document   The report.
     * @param benchmark  The table.
     */
    static void addChart (jam::ConfigDocument& document, const jam::Properties& benchmark);

    /**
     * @brief Adds the chart that compares the medians of the zones of one unit.
     *
     * @param document   The report.
     * @param benchmark  The table. Its type is the title of the chart.
     * @param unit       The unit of the zones to compare. It is the label of the y axis.
     */
    static void addChart (jam::ConfigDocument& document, const jam::Properties& benchmark, const jam::Identifier& unit);

    /**
     * @brief Adds one bar chart. It is the one place that knows how a chart becomes text.
     *
     * The function builds a mermaid document and lets the writer of `jam` make the
     * text. The report thus holds only text that the parser of `jam` can read, and
     * no text that scout joined by hand.
     *
     * @param document    The report.
     * @param title       The title of the chart.
     * @param categories  The label of each bar.
     * @param yAxisLabel  The label of the y axis.
     * @param values      The height of each bar, in the order of @p categories.
     */
    static void addChart (jam::ConfigDocument& document,
                          std::string_view title,
                          const jam::Strings& categories,
                          std::string_view yAxisLabel,
                          const jam::Array<double>& values);

    /**
     * @brief Adds the chart that shows where the calls of a zone are on the time axis.
     *
     * The chart has one bar for each octave, because one bar for each bin would be
     * too many bars to read. It starts at the first octave with a call and ends
     * at the last one, because the empty octaves on both sides show nothing. An
     * empty octave between them stays, because the gap is a result.
     *
     * @param document  The report.
     * @param zone      A row that holds bins with one call or more.
     */
    static void addDistribution (jam::ConfigDocument& document, const jam::Properties& zone);
};
