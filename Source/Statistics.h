#pragma once
#include <jam.h>

/**
 * @brief Describes the spread of a set of measurements without the assumption that it is a normal distribution.
 *
 * The time of a program has a hard lower limit and a long upper tail. One slow
 * epoch moves a mean and a standard deviation, but not a median. Thus each
 * value of this type comes from ranks.
 *
 * Each value has a count. This lets one type serve two sources: the samples of
 * the epochs, where each count is 1, and the merged bins of all calls, where
 * one value stands for many calls. No source needs to repeat a value.
 *
 * The constructor sorts the values one time. After that the object does not change.
 */
class Statistics
{
public:
    /** @brief Converts between a fraction and a percentage. It is public, because the report computes a percentage too. */
    static constexpr double percentScale { 100.0 };

    /** @brief The rank of the slow calls, in percent. A median hides a call that is slow one time in a thousand. This rank shows it. */
    static constexpr double percentileRank { 99.9 };

    /**
     * @brief Takes the samples of the epochs, each with a count of 1.
     *
     * @param samples  One number for each epoch. An empty list is a fault of the caller, because it has no median.
     */
    explicit Statistics (const jam::Array<jam::PropertyValue>& samples);

    /**
     * @brief Takes the bins of a profiler, for a zone with too many calls to keep each one.
     *
     * The exact time of a call is lost in a bin. The centre of the bin is the
     * value with the smallest error, so each occupied bin gives its centre, in
     * ns. An empty bin gives no value, because it would add nothing but work.
     *
     * @param bins  One count for each of the `jam::Profiler::numBins` bins. One count or more must be above 0.
     */
    explicit Statistics (const jam::Array<int64_t>& bins);

    /**
     * @brief Returns the value that stands for the whole set in a report.
     *
     * @returns The median, in the unit of the samples.
     */
    double getMedian() const noexcept;

    /**
     * @brief Returns the time of the slow calls.
     *
     * Read it for the merged bins of a zone. For a few epochs it is almost the
     * largest sample, and says nothing more than getMaximum().
     *
     * @returns The value at `percentileRank`, in the unit of the samples.
     */
    double getPercentile() const noexcept;

    /**
     * @brief Returns how far the samples are from the median, so that a reader can judge a small change.
     *
     * The value is the median of the distances from the median, as a percentage of
     * the median. A change below this percentage can be noise. One slow epoch does
     * not move it.
     *
     * @returns The error in percent. It is 0 when the median is 0, because a percentage of 0 does not exist.
     */
    double getErrorPercent() const;

    /**
     * @brief Returns the number of measurements behind the values, which is not the number of values.
     *
     * @returns The sum of all counts.
     */
    int64_t getCount() const noexcept;

    /**
     * @brief Returns the best case, which is the time nearest to the real cost of the code.
     *
     * @returns The smallest value, in the unit of the samples.
     */
    double getMinimum() const noexcept;

    /**
     * @brief Returns the worst case that the run saw.
     *
     * @returns The largest value, in the unit of the samples.
     */
    double getMaximum() const noexcept;

    /**
     * @brief Returns the probability that a change against the baseline is only noise.
     *
     * The function runs the Mann-Whitney U test. That test compares ranks, so it
     * needs no normal distribution, and the two runs can have different numbers
     * of samples. Equal values get the mean of their ranks, because bins give many
     * equal values.
     *
     * The result uses the normal approximation. The cost thus depends on the
     * number of different values, and not on the number of calls. The
     * approximation is rough when a run has only a few epochs.
     *
     * @param current   The current run.
     * @param baseline  The earlier run.
     * @returns The two-sided p-value. A small value shows a real change. A value near 1 shows noise.
     */
    static double getProbability (const Statistics& current, const Statistics& baseline);

private:
    /** @brief The offset from the lower edge of a bin to its centre, and the factor of a mean rank. */
    static constexpr double half { 0.5 };

    /** @brief The rank of the median, in percent. It lets the median and the percentile use one function. */
    static constexpr double medianRank { 50.0 };

    /**
     * @brief Reads one rank of a weighted list as if each value stood there as often as its count.
     *
     * The list is not expanded, because the merged bins can stand for millions of
     * calls. The function takes the lists as parameters, because the error
     * percentage needs the same rule for a different list, the distances from the
     * median.
     *
     * A rank between two values gives a value between them, so the median of an
     * even number of samples is correct.
     *
     * @param sortedValues  Values in ascending order.
     * @param valueCounts   The count of each value, in the same order.
     * @param rank          The rank, in percent.
     * @returns The value at @p rank.
     */
    static double getPercentile (const jam::Array<double>& sortedValues, const jam::Array<int64_t>& valueCounts, double rank) noexcept;

    /** @brief The different values in ascending order. Each rank is a position in this list. */
    jam::Array<double> sorted;

    /** @brief How many measurements each value stands for, in the order of `sorted`. */
    jam::Array<int64_t> counts;
};
