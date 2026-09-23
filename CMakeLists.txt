cmake_minimum_required(VERSION 3.10)
project(DDEServerProject)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(BUILD_DLL "Build DDEServer as DLL" OFF)

set(SERVER_SRC DDEServer/DDEServer.cpp)
set(SERVER_HDR DDEServer/DDEServer.h)

if(BUILD_DLL)
    add_library(DDEServer SHARED ${SERVER_SRC} ${SERVER_HDR})
    target_compile_definitions(DDEServer PRIVATE DDE_SERVER_EXPORTS)
    set_target_properties(DDEServer PROPERTIES OUTPUT_NAME "DDEServer")
else()
    add_library(DDEServer STATIC ${SERVER_SRC} ${SERVER_HDR})
endif()

add_executable(test_ddeserver main_test.cpp)

target_link_libraries(test_ddeserver PRIVATE DDEServer)

if(WIN32 AND BUILD_DLL)
    add_custom_command(TARGET test_ddeserver POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:DDEServer> $<TARGET_FILE_DIR:test_ddeserver>)
endif()
