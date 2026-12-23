/*******************************************************************************
                        Codegen Annotated Source of Truth
————————————————————————————————————————————————————————————————————————————————

            ░░████████████░░████████████░░████████████░░████████████
            ░░████  ░░████░░████  ░░████░░████  ░░████    ░░████
            ░░████        ░░████  ░░████░░████            ░░████
            ░░████        ░░████████████░░████████████    ░░████
            ░░████        ░░████  ░░████        ░░████    ░░████
            ░░████  ░░████░░████  ░░████░░████  ░░████    ░░████
            ░░████████████░░████  ░░████░░████████████    ░░████

————————————————————————————————————————————————————————————————————————————————
                         FOR YOUR EYES ONLY, DO NOT EDIT
********************************************************************************/

/**
 * @file Identifiers.h
 * @brief SCOUT manifest vocabulary.
 */

#pragma once

namespace Id
{
/*_____________________________________________________________________________*/

/** @brief SCOUT manifest vocabulary — the tables and keys of a scout manifest. */

extern const jam::Identifier epochs;
extern const jam::Identifier output;
extern const jam::Identifier profile;
extern const jam::Identifier epoch;
extern const jam::Identifier errorPercent;
extern const jam::Identifier probability;
extern const jam::Identifier percentile;
extern const jam::Identifier system;
extern const jam::Identifier toolchain;    ///< Reserved toolchain manifest table.
extern const jam::Identifier flag;         ///< Toolchain table flag column.
extern const jam::Identifier date;
extern const jam::Identifier sample;
extern const jam::Identifier cswitch;
extern const jam::Identifier intervalMs;
extern const jam::Identifier stackDepth;
extern const jam::Identifier exitCode;
extern const jam::Identifier helpOption;
extern const jam::Identifier versionOption;
extern const jam::Identifier mcpOption;

/**______________________________END OF NAMESPACE______________________________*/
}// namespace Id
