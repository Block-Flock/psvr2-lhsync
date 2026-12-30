# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
cmake_minimum_required(VERSION 3.16)
project(psvr2-lhsync CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Threads REQUIRED)

option(LHSYNC_LOG "Print the log. Turn off inside of Monado, which has its own u_log" ON)

add_library(questlhsync STATIC third_party/questlhsync/sync.cpp)
target_include_directories(questlhsync SYSTEM PUBLIC third_party/questlhsync)
target_compile_options(questlhsync PRIVATE -w)

add_library(psvr2-lhsync STATIC src/psvr2/psvr2_lighthouse_sync.cpp)
if(LHSYNC_LOG)
	target_sources(psvr2-lhsync PRIVATE src/log.cpp)
endif()
target_compile_definitions(psvr2-lhsync PUBLIC _GNU_SOURCE)
target_include_directories(psvr2-lhsync PUBLIC include src)
target_link_libraries(psvr2-lhsync PUBLIC questlhsync Threads::Threads rt)

include(CTest)
if(BUILD_TESTING)
	add_executable(
		lhsync-tests tests/tests_psvr2_lighthouse_sync.cpp third_party/Catch2/catch_amalgamated.cpp
		)
	target_include_directories(lhsync-tests SYSTEM PRIVATE third_party/Catch2)
	target_link_libraries(lhsync-tests PRIVATE psvr2-lhsync)
	add_test(NAME simulated-rooms COMMAND lhsync-tests)
endif()
