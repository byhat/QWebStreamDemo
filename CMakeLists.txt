cmake_minimum_required(VERSION 3.21)

project(QWebStream VERSION 1.0 LANGUAGES CXX)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Quick QuickControls2 Network)

qt_standard_project_setup()

set(CMAKE_AUTORCC ON)

if(QT_KNOWN_POLICY_QTP0001)
    qt_policy(SET QTP0001 NEW)
endif()

option(WEBSTREAM_BUILD_EXAMPLE "Build the example application" ON)

add_subdirectory(src)
if(WEBSTREAM_BUILD_EXAMPLE)
    add_subdirectory(example)
endif()
