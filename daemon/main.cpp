// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "installerservice.h"

#include "base/command_line.h"
#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/logging.h"

int main(int argc, char *argv[])
{
    dot::base::CommandLineParser parser;
    parser.setApplicationDescription("Installs Dot on a disk with dot-install, for dot-installer.");
    parser.addHelpOption();
    parser.addOption({"program", "The installer backend, dot-install.", "file"});
    parser.addOption({"medium", "The live medium; the disk it is on is not offered.", "directory"});
    parser.addOption({"test-disk", "Offer only this disk, such as a loop device; for tests.", "device"});
    parser.process(argc, argv);

    dot::base::EventLoop loop;
    static const dot::base::LogCategory log("dot.installer");

    InstallerService::Settings settings;
    if (parser.isSet("program"))
        settings.paths.program = parser.value("program");
    if (parser.isSet("medium"))
        settings.paths.medium = parser.value("medium");
    settings.testDisks = parser.values("test-disk");

    InstallerService service(std::move(settings));

    dot::base::dbus::Connection *bus = dot::base::dbus::Connection::system(&loop);
    if (!bus || !service.exportTo(bus) || !bus->requestName(installer::kService)) {
        CF_WARNING(log) << "dot-installer-service: cannot register on the system bus";
        return 1;
    }

    service.onIdle = [&loop] {
        loop.quit();
    };

    return loop.run();
}
