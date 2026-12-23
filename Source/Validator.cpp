#include "Validator.h"
#include "Sampler.h"

void Validator::addRules (Rules& rules)
{
    rules.add (jam::String { Id::toolchain.toString() },
        [] (const jam::String&, const jam::Document& document) -> jam::Result
        {
            const auto& config { static_cast<const jam::ConfigDocument&> (document) };

            for (const auto* table : config.getTables (Id::toolchain))
            {
                const auto* headerRow { config.getTableRow (*table, Id::headerRow) };

                if (config.getTableCell (*headerRow, Id::command) == nullptr
                    or config.getTableCell (*headerRow, Id::flag) == nullptr)
                    return jam::Result::fail (getLocation (*table, *headerRow, jam::Strings::getView (Id::toolchain))
                                              + Id::diagnosticSeparator
                                              + text::Diagnostics::failToolchainColumn);
            }

            return jam::Result::ok();
        });

    rules.add (jam::String { Id::sample.toString() },
        [] (const jam::String&, const jam::Document& document) -> jam::Result
        {
            const auto& config { static_cast<const jam::ConfigDocument&> (document) };

            for (const auto* table : config.getTables (Id::sample))
            {
                const auto intervalMs { config.getTableValue (*table, Id::value, Id::intervalMs).getIntValue() };
                const auto stackDepth { config.getTableValue (*table, Id::value, Id::stackDepth).getIntValue() };

                if (intervalMs < Sampler::minimumIntervalMs
                    or stackDepth < Sampler::minimumStackDepth
                    or stackDepth > Sampler::maximumStackDepth)
                    return jam::Result::fail (getLocation (*table, *config.getTableRow (*table, Id::headerRow), jam::Strings::getView (Id::sample))
                                              + Id::diagnosticSeparator
                                              + text::Diagnostics::failSampleRange);
            }

            return jam::Result::ok();
        });

    rules.add (jam::String { Id::run.toString() },
        [] (const jam::String&, const jam::Document& document) -> jam::Result
        {
            static constexpr int minimumEpochs { 1 };
            const auto& config { static_cast<const jam::ConfigDocument&> (document) };

            for (const auto* table : config.getTables (Id::run))
            {
                const auto epochs { config.getTableValue (*table, Id::value, Id::epochs).getIntValue() };

                if (epochs < minimumEpochs)
                    return jam::Result::fail (getLocation (*table, *config.getTableRow (*table, Id::headerRow), jam::Strings::getView (Id::run))
                                              + Id::diagnosticSeparator
                                              + text::Diagnostics::failRunRange);
            }

            return jam::Result::ok();
        });
}

const Validator::Rules& Validator::getRules() const
{
    static const auto rules (
        []
        {
            Rules rules;
            addRules (rules);
            return rules;
        }()
    );

    return rules;
}
