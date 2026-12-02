// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "installjob.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <utility>

namespace {

installer::Options options()
{
    installer::Options options;
    options.disk = "/dev/vdb";
    options.fullName = "Ada Lovelace";
    options.userName = "ada";
    options.password = "s3cret";
    options.hostName = "ada-pc";
    options.timeZone = "Europe/London";
    return options;
}

InstallJob::Paths paths()
{
    InstallJob::Paths paths;
    paths.program = FAKE_DOT_INSTALL;
    paths.log = (std::filesystem::temp_directory_path() / "installjob-test.log").string();
    return paths;
}

} // namespace

TEST(InstallJob, records)
{
    const auto phase = InstallJob::parseRecord("phase\tconfiguring");
    ASSERT_TRUE(phase);
    EXPECT_EQ(phase->kind, InstallJob::Record::Kind::Phase);
    EXPECT_EQ(phase->text, "configuring");

    const auto progress = InstallJob::parseRecord("progress\t42");
    ASSERT_TRUE(progress);
    EXPECT_EQ(progress->kind, InstallJob::Record::Kind::Progress);
    EXPECT_DOUBLE_EQ(progress->fraction, 0.42);

    const auto error = InstallJob::parseRecord("error\tdisk is busy\twith a tab");
    ASSERT_TRUE(error);
    EXPECT_EQ(error->kind, InstallJob::Record::Kind::Error);
    EXPECT_EQ(error->text, "disk is busy\twith a tab");

    EXPECT_FALSE(InstallJob::parseRecord("progress\t101"));
    EXPECT_FALSE(InstallJob::parseRecord("progress\tmany"));
    EXPECT_FALSE(InstallJob::parseRecord("progress\t-1"));
    EXPECT_FALSE(InstallJob::parseRecord("downloading foo..."));
    EXPECT_FALSE(InstallJob::parseRecord("wat\tever"));
}

TEST(InstallJob, stages)
{
    EXPECT_EQ(InstallJob::stageOfPhase("partitioning"), installer::kStagePrepare);
    EXPECT_EQ(InstallJob::stageOfPhase("formatting"), installer::kStagePrepare);
    EXPECT_EQ(InstallJob::stageOfPhase("installing the system"), installer::kStageCopy);
    EXPECT_EQ(InstallJob::stageOfPhase("configuring"), installer::kStageConfigure);
    EXPECT_EQ(InstallJob::stageOfPhase("installing the boot loader"), installer::kStageBootloader);
    EXPECT_EQ(InstallJob::stageOfPhase("finishing"), installer::kStageFinish);
    EXPECT_EQ(InstallJob::stageOfPhase("done"), installer::kStageFinish);
    EXPECT_EQ(InstallJob::stageOfPhase("something new"), "");
}

TEST(InstallJob, arguments)
{
    installer::Options chosen = options();
    std::vector<std::string> command = InstallJob::arguments(paths(), chosen);
    const auto has = [&command](const std::string& argument) {
        return std::find(command.begin(), command.end(), argument) != command.end();
    };
    EXPECT_EQ(command.front(), FAKE_DOT_INSTALL);
    EXPECT_TRUE(has("--yes"));
    EXPECT_TRUE(has("--password-stdin"));
    EXPECT_TRUE(has("/dev/vdb"));
    EXPECT_TRUE(has("Ada Lovelace"));
    // The password never goes on the command line.
    EXPECT_FALSE(has("s3cret"));
    EXPECT_FALSE(has("--locale"));
    EXPECT_FALSE(has("--picture"));

    chosen.language = "de_DE.UTF-8";
    chosen.picture = "autumn-lake.jpg";
    chosen.fullName.clear();
    command = InstallJob::arguments(paths(), chosen);
    EXPECT_TRUE(has("--locale") && has("de_DE.UTF-8"));
    EXPECT_TRUE(has("--picture") && has("autumn-lake.jpg"));
    EXPECT_FALSE(has("--full-name"));
}

TEST(InstallJob, installs)
{
    InstallJob job(paths(), options());
    std::vector<std::pair<std::string, double>> steps;
    job.onProgress = [&steps](const std::string& stage, double fraction) { steps.emplace_back(stage, fraction); };

    EXPECT_EQ(job.run(), "");
    ASSERT_FALSE(steps.empty());
    EXPECT_EQ(steps.front().first, installer::kStagePrepare);
    EXPECT_EQ(steps.back(), (std::pair<std::string, double> {installer::kStageFinish, 1.0}));
    // The bar never goes back, though the program said 30 after 40.
    for (size_t i = 1; i < steps.size(); ++i)
        EXPECT_GE(steps[i].second, steps[i - 1].second) << i;
    EXPECT_TRUE(std::any_of(steps.begin(), steps.end(), [](const auto& step) {
        return step.first == installer::kStageCopy && step.second == 0.40;
    }));
    EXPECT_TRUE(std::any_of(steps.begin(), steps.end(), [](const auto& step) {
        return step.first == installer::kStageBootloader && step.second == 0.85;
    }));
}

TEST(InstallJob, reportsWhyItFailed)
{
    installer::Options chosen = options();
    chosen.disk = "/dev/fail";
    InstallJob job(paths(), chosen);
    // What the program says went wrong, not its exit code.
    EXPECT_EQ(job.run(), "installing the packages failed");
}

TEST(InstallJob, wrongPasswordInput)
{
    // The fake only accepts the right password: the input reaches the program.
    installer::Options chosen = options();
    chosen.password = "other";
    InstallJob job(paths(), chosen);
    EXPECT_EQ(job.run(), "wrong password on standard input");
}

TEST(InstallJob, missingProgram)
{
    InstallJob::Paths missing = paths();
    missing.program = "/nonexistent/dot-install";
    InstallJob job(missing, options());
    EXPECT_NE(job.run().find("is missing"), std::string::npos);
}
