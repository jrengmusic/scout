#pragma once
#include <jam.h>
#include "generated/Generated.h"

/**
 * @struct Validator
 * @brief Holds the rules that only a scout manifest has.
 *
 * jam::ConfigDocument::parse() already applies the rules of each config
 * document. A document that breaks one of them does not parse. Thus this type
 * adds only the rules that need knowledge of scout: the columns of a toolchain
 * table, and the ranges of the `sample` and `run` values.
 *
 * A rule here replaces a failure that would come later and say less. A wrong
 * range, for example, would otherwise fail in the kernel, with the text of a
 * system error and after the build.
 */
struct Validator : jam::ConfigValidator
{
    /**
     * @brief Adds the scout rules, one for each table that scout reads.
     *
     * The `toolchain` rule needs both columns in the header row. A missing column
     * would read as an empty cell in each row, and scout would run the wrong
     * command. The `sample` rule takes its limits from Sampler, because they
     * differ on each platform. The `run` rule needs one epoch or more, because the
     * statistics of zero samples do not exist.
     *
     * Each failure gives the path, the line and the table, so the author can go
     * to the place.
     *
     * @param rules  The set that receives the rules.
     */
    static void addRules (Rules& rules);

    /**
     * @brief Gives the scout rules to the validation of the base type.
     *
     * The set is built at the first call and kept, because a rule holds no data
     * of a manifest.
     *
     * @return The rules, keyed by rule name.
     */
    const Rules& getRules() const override;
};
