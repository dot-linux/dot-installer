// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "installjob.h"

#include "base/file.h"
#include "base/strings.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace file = dot::base::file;
namespace strings = dot::base::strings;

// What the program runs with, its own and not the service's.
static const char* const kEnvironment[] = {
        "PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin",
        "LC_ALL=C.UTF-8",
        "HOME=/root",
        nullptr,
};

// The lines kept for the error message of a program that failed without a word.
static constexpr size_t kErrorLines = 4;

static std::string quoted(const std::vector<std::string>& command)
{
    std::string text;
    for (const std::string& argument : command) {
        if (!text.empty())
            text += ' ';
        const bool plain = !argument.empty()
                && argument.find_first_of(" \t\n'\"\\$`*?&;|<>()") == std::string::npos;
        text += plain ? argument : '\'' + strings::replaceAll(argument, "'", "'\\''") + '\'';
    }
    return text;
}

InstallJob::InstallJob(Paths paths, installer::Options options)
    : m_paths(std::move(paths))
    , m_options(std::move(options))
{
}

InstallJob::~InstallJob()
{
    if (m_log)
        std::fclose(m_log);
}

std::vector<std::string> InstallJob::arguments(const Paths& paths, const installer::Options& options)
{
    std::vector<std::string> command {paths.program, "--target", options.disk, "--yes", "--user", options.userName,
                                      "--password-stdin", "--hostname", options.hostName, "--timezone",
                                      options.timeZone};
    if (!options.fullName.empty()) {
        command.push_back("--full-name");
        command.push_back(options.fullName);
    }
    if (!options.language.empty()) {
        command.push_back("--locale");
        command.push_back(options.language);
    }
    if (!options.picture.empty()) {
        command.push_back("--picture");
        command.push_back(options.picture);
    }
    return command;
}

std::optional<InstallJob::Record> InstallJob::parseRecord(std::string_view line)
{
    const size_t tab = line.find('\t');
    if (tab == std::string_view::npos)
        return std::nullopt;
    const std::string_view kind = line.substr(0, tab);
    const std::string text(line.substr(tab + 1));
    if (kind == "phase")
        return Record {Record::Kind::Phase, text};
    if (kind == "error")
        return Record {Record::Kind::Error, text};
    if (kind == "progress") {
        const std::optional<int> percent = strings::toNumber<int>(text);
        if (!percent || *percent < 0 || *percent > 100)
            return std::nullopt;
        return Record {Record::Kind::Progress, text, *percent / 100.0};
    }
    return std::nullopt;
}

std::string InstallJob::stageOfPhase(std::string_view phase)
{
    if (phase == "partitioning" || phase == "formatting")
        return installer::kStagePrepare;
    if (phase == "installing the system")
        return installer::kStageCopy;
    if (phase == "configuring")
        return installer::kStageConfigure;
    if (phase == "installing the boot loader")
        return installer::kStageBootloader;
    if (phase == "finishing" || phase == "done")
        return installer::kStageFinish;
    return {};
}

std::string InstallJob::run()
{
    m_log = std::fopen(m_paths.log.c_str(), "ae");
    if (m_log)
        ::fchmod(fileno(m_log), 0600);
    const std::time_t now = std::time(nullptr);
    log("Installing on " + m_options.disk + " at " + std::string(std::ctime(&now)));

    progress(installer::kStagePrepare, 0);
    if (::access(m_paths.program.c_str(), X_OK) != 0) {
        log("Failed: " + m_paths.program + " is missing.\n");
        return m_paths.program + " is missing.";
    }
    // The password is the first line of its standard input; it is not logged.
    const bool installed = exec(arguments(m_paths, m_options), m_options.password + '\n',
                                [this](std::string_view line) { handle(line); });
    if (!installed && !m_reported.empty())
        m_error = m_reported;
    if (installed) {
        log("Installed.\n");
        progress(installer::kStageFinish, 1);
        return {};
    }
    log("Failed: " + m_error + '\n');
    return m_error;
}

void InstallJob::handle(std::string_view line)
{
    const std::optional<Record> record = parseRecord(line);
    if (!record)
        return;
    switch (record->kind) {
    case Record::Kind::Phase:
        if (const std::string stage = stageOfPhase(record->text); !stage.empty())
            m_stage = stage;
        break;
    case Record::Kind::Progress:
        // The bar never goes back.
        m_fraction = std::max(m_fraction, record->fraction);
        break;
    case Record::Kind::Error:
        m_reported = record->text;
        return;
    }
    progress(m_stage, m_fraction);
}

bool InstallJob::exec(const std::vector<std::string>& command, const std::string& input,
                      const std::function<void(std::string_view line)>& line)
{
    log("$ " + quoted(command) + '\n');

    int in[2] = {-1, -1};
    int out[2] = {-1, -1};
    if (::pipe2(in, O_CLOEXEC) != 0 || ::pipe2(out, O_CLOEXEC) != 0)
        return fail(std::string("Cannot start ") + command.front() + ": " + std::strerror(errno));

    std::vector<char*> argv;
    for (const std::string& argument : command)
        argv.push_back(const_cast<char*>(argument.c_str()));
    argv.push_back(nullptr);

    const pid_t pid = ::fork();
    if (pid == 0) {
        ::dup2(in[0], STDIN_FILENO);
        ::dup2(out[1], STDOUT_FILENO);
        ::dup2(out[1], STDERR_FILENO);
        ::close_range(3, ~0U, 0);
        ::execvpe(argv[0], argv.data(), const_cast<char* const*>(kEnvironment));
        ::_exit(127);
    }
    ::close(in[0]);
    ::close(out[1]);
    if (pid < 0) {
        ::close(in[1]);
        ::close(out[0]);
        return fail(std::string("Cannot start ") + command.front() + ": " + std::strerror(errno));
    }

    // Small enough for the pipe: a password.
    if (!input.empty())
        (void)file::writeWithoutSigpipe(in[1], input.data(), input.size());
    ::close(in[1]);

    std::string pending;
    std::vector<std::string> tail;
    const auto takeLine = [&](std::string text) {
        if (text.empty())
            return;
        log(text + '\n');
        if (line)
            line(text);
        tail.push_back(std::move(text));
        if (tail.size() > kErrorLines)
            tail.erase(tail.begin());
    };
    char buffer[4096];
    for (;;) {
        const ssize_t read = ::read(out[0], buffer, sizeof buffer);
        if (read < 0 && errno == EINTR)
            continue;
        if (read <= 0)
            break;
        for (ssize_t i = 0; i < read; ++i) {
            // pacman redraws its progress with carriage returns.
            if (buffer[i] == '\n' || buffer[i] == '\r')
                takeLine(std::exchange(pending, {}));
            else
                pending += buffer[i];
        }
    }
    takeLine(std::move(pending));
    ::close(out[0]);

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
        return true;

    std::string message = command.front() + " failed";
    if (WIFEXITED(status))
        message += " with exit code " + std::to_string(WEXITSTATUS(status));
    if (!tail.empty())
        message += ":\n" + strings::join(tail, "\n");
    return fail(message);
}

void InstallJob::progress(const std::string& stage, double fraction)
{
    if (onProgress)
        onProgress(stage, fraction);
}

bool InstallJob::fail(std::string message)
{
    m_error = std::move(message);
    return false;
}

void InstallJob::log(std::string_view text)
{
    if (!m_log)
        return;
    std::fwrite(text.data(), 1, text.size(), m_log);
    std::fflush(m_log);
}
