// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "common/installer.h"

#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Puts Dot on a disk by running `dot-install` (package dot-install, the
// installer backend), which erases the disk, makes the btrfs layout, installs
// the packages from the Dot repository, sets up the account and the machine
// and installs the boot loader. This class passes the options, turns the
// records the program writes into the stages of installer.h and keeps a log.
// It blocks, so it belongs on a thread of its own.
class InstallJob
{
public:
    struct Paths
    {
        // The installer backend.
        std::string program = "/usr/bin/dot-install";
        // The live medium; the disk it is on is never offered.
        std::string medium = "/run/archiso/bootmnt";
        std::string log = "/var/log/dot-installer.log";
    };

    InstallJob(Paths paths, installer::Options options);
    ~InstallJob();

    InstallJob(const InstallJob&) = delete;
    InstallJob& operator=(const InstallJob&) = delete;

    // A stage of installer.h and the fraction done of the whole.
    std::function<void(const std::string& stage, double fraction)> onProgress;

    // Empty when the system was installed, what went wrong otherwise.
    std::string run();

    // The arguments dot-install is started with; the password is not among
    // them, it goes to standard input.
    static std::vector<std::string> arguments(const Paths& paths, const installer::Options& options);

    // A line dot-install writes to standard output: `phase NAME`, `progress N`
    // (0 to 100) or `error TEXT`, the fields separated by a tab.
    struct Record
    {
        enum class Kind { Phase, Progress, Error };
        Kind kind;
        std::string text;
        double fraction = 0;
    };
    static std::optional<Record> parseRecord(std::string_view line);

    // The stage of installer.h a phase of dot-install belongs to; empty for a
    // phase it does not know.
    static std::string stageOfPhase(std::string_view phase);

private:
    // The program with its arguments, its input on stdin; every line it
    // writes to stdout or stderr is logged and passed to `line`.
    bool exec(const std::vector<std::string>& command, const std::string& input,
              const std::function<void(std::string_view line)>& line);
    void handle(std::string_view line);

    void progress(const std::string& stage, double fraction);
    bool fail(std::string message);
    void log(std::string_view text);

    Paths m_paths;
    installer::Options m_options;
    std::string m_stage = installer::kStagePrepare;
    double m_fraction = 0;
    // What dot-install said went wrong, which is clearer than its exit code.
    std::string m_reported;
    std::string m_error;
    std::FILE* m_log = nullptr;
};
