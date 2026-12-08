#pragma once

// How CHECK_EQ prints a problem, a problem code and the way a request ended.
//
//   CHECK_EQ(ending(result), Outcome::Success)
//
// compares the outcome only. When it differs, the failure also names the problem and, for a Git
// request, the exit code and standard error.

#include "TestHarness.h"
#include "git/GitAdapter.h"
#include "problems/Problem.h"

#include <QByteArray>

#include <compare>
#include <optional>
#include <string>

namespace test_support {

template <> struct Describe<branch_truce::ProblemCode> {
    static std::string of(branch_truce::ProblemCode code)
    {
        const auto name = branch_truce::problemName(code);
        return name.isEmpty() ? std::string("None") : name.toStdString();
    }
};

template <> struct Describe<branch_truce::Problem> {
    static std::string of(const branch_truce::Problem &problem)
    {
        return problem.isEmpty() ? std::string("no problem") : problem.encoded().toStdString();
    }
};

struct Ending {
    branch_truce::git::Outcome outcome;
    branch_truce::Problem problem;
    // Git requests only.
    std::optional<int> exitCode;
    QByteArray standardError;

    // CHECK_EQ compiles every relation, so the order is defined too.
    bool operator==(branch_truce::git::Outcome expected) const { return outcome == expected; }
    auto operator<=>(branch_truce::git::Outcome expected) const { return outcome <=> expected; }
};

inline Ending ending(const branch_truce::git::Result &result)
{
    return {result.outcome, result.problem, result.exitCode, result.standardError};
}

// A service result that has no process of its own, such as TextConversion's.
template <typename ServiceResult> Ending ending(const ServiceResult &result)
{
    return {result.outcome, result.problem, std::nullopt, {}};
}

template <> struct Describe<Ending> {
    static std::string of(const Ending &value)
    {
        auto text = describe(value.outcome) + ", problem " + describe(value.problem);
        if (value.exitCode) {
            text += ", exit code " + std::to_string(*value.exitCode) + ", standard error "
                + test_support::quoted(value.standardError.toStdString());
        }
        return text;
    }
};

} // namespace test_support
