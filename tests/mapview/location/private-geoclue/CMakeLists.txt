cmake_minimum_required(VERSION 3.20)
project(osmlin_private_geoclue LANGUAGES CXX)
set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_STANDARD 17)
find_package(Qt6 REQUIRED COMPONENTS Core Gui DBus Positioning Qml Test)
add_executable(private-geoclue-test
    PrivateGeoClueTest.cpp
    ../../../../src/location/LinuxPositionSource.cpp
    ../../../../src/location/LocationSession.h
    ../../../../src/location/NativeLocationSession.cpp
    ../../../../src/location/PortalLocationSession.cpp
    ../../../../src/location/MapLocation.cpp
    ../../../../src/location/MapLocation.h
    ../../../../src/map/AndroidGeomagneticField.cpp)
target_include_directories(private-geoclue-test PRIVATE ../../../../src)
target_link_libraries(private-geoclue-test PRIVATE Qt6::Core Qt6::Gui Qt6::DBus
    Qt6::Positioning Qt6::Qml Qt6::Test)
enable_testing()
add_test(NAME private-geoclue COMMAND bash
    "${CMAKE_CURRENT_SOURCE_DIR}/run.sh" "$<TARGET_FILE:private-geoclue-test>")
set_tests_properties(private-geoclue PROPERTIES TIMEOUT 90)
