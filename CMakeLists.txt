cmake_minimum_required(VERSION 3.16)

project(dot-installer VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
include(CTest)

find_package(DotToolkit REQUIRED)

add_subdirectory(common)
add_subdirectory(daemon)
add_subdirectory(src)

install(FILES data/logo.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/dot-installer)

dot_add_translations(dot-installer SOURCES src common
                          DESKTOP_FILES data/dot-installer.desktop data/dot-installer-autostart.desktop)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/dot-installer.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/dot-installer-autostart.desktop
        DESTINATION ${CMAKE_INSTALL_FULL_SYSCONFDIR}/xdg/autostart
        RENAME dot-installer.desktop)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
