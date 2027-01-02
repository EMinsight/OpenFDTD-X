cmake_minimum_required(VERSION 3.21)
project(OpenFDTD_BuildGui LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets)
if(MSVC)
    add_compile_options(/utf-8 /W3)
endif()

# 本体の clean / 再リンク時にも起動したまま使える独立したビルドツリー。
add_library(launcher STATIC BuildWindow.cpp BuildWindow.h BuildProcess.cpp BuildProcess.h
    BuildLog.cpp BuildLog.h ../../src/I18n.cpp)
target_include_directories(launcher PUBLIC ../../src)
target_link_libraries(launcher PUBLIC Qt6::Widgets)
add_executable(ofdx_build_gui WIN32 main.cpp)
target_link_libraries(ofdx_build_gui PRIVATE launcher)

include(CTest)
if(BUILD_TESTING)
    add_executable(test_buildlog test_buildlog.cpp)
    target_link_libraries(test_buildlog PRIVATE launcher)
    add_test(NAME launcher.log COMMAND test_buildlog)
    add_executable(test_window test_window.cpp)
    target_link_libraries(test_window PRIVATE launcher)
    add_test(NAME launcher.window COMMAND test_window)
    # 初回の PowerShell 起動待ち (最大60秒) と全5ケースを含む全体の上限。
    set_tests_properties(launcher.window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 150)
endif()
