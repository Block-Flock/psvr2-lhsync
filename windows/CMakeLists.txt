# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
# The SteamVR add-on for Windows. Builds with MinGW-w64, on Windows or Linux.
enable_language(C)
set(LHSYNC_VERSION "dev" CACHE STRING "Shown in the log")

add_library(minhook STATIC
	../third_party/minhook/src/buffer.c ../third_party/minhook/src/hook.c ../third_party/minhook/src/trampoline.c
	../third_party/minhook/src/hde/hde64.c
	)
target_include_directories(minhook SYSTEM PUBLIC ../third_party/minhook/include)
target_compile_options(minhook PRIVATE -w)

add_library(driver_psvr2_lhsync MODULE driver/driver_main.cpp driver/headset.cpp driver/usb_tap.cpp)
set_target_properties(driver_psvr2_lhsync PROPERTIES PREFIX "")
target_include_directories(driver_psvr2_lhsync SYSTEM PRIVATE ../third_party/openvr)
target_compile_definitions(driver_psvr2_lhsync PRIVATE LHSYNC_VERSION="${LHSYNC_VERSION}" UNICODE _UNICODE)
target_compile_options(driver_psvr2_lhsync PRIVATE -Wall -Wextra)
target_link_libraries(driver_psvr2_lhsync PRIVATE psvr2-lhsync minhook ole32 uuid shell32)
target_link_options(driver_psvr2_lhsync PRIVATE -s)

# The add-on as a whole, with stand-ins for SteamVR, Sony's driver and the headset. See fake_steamvr.cpp.
if(BUILD_TESTING)
	foreach(kind winusb libusb)
		set(dir ${CMAKE_CURRENT_BINARY_DIR}/fake-${kind})
		add_library(fake-usb-${kind} SHARED tests/fake_usb.cpp)
		add_library(fake-sony-${kind} SHARED tests/fake_sony.cpp)
		if(kind STREQUAL libusb)
			target_compile_definitions(fake-usb-${kind} PRIVATE FAKE_LIBUSB)
			target_compile_definitions(fake-sony-${kind} PRIVATE FAKE_LIBUSB)
			set(name libusb-1.0)
		else()
			set(name winusb)
		endif()
		set_target_properties(fake-usb-${kind} PROPERTIES PREFIX "" OUTPUT_NAME ${name})
		set_target_properties(fake-sony-${kind} PROPERTIES PREFIX "" OUTPUT_NAME driver_playstation_vr2)
		set_target_properties(fake-usb-${kind} fake-sony-${kind} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${dir})
		target_link_libraries(fake-sony-${kind} PRIVATE fake-usb-${kind})
	endforeach()
	add_executable(fake-steamvr tests/fake_steamvr.cpp)
	target_include_directories(fake-steamvr SYSTEM PRIVATE ../third_party/openvr)
	target_link_libraries(fake-steamvr PRIVATE psvr2-lhsync)
	add_executable(fake-vrpathreg tests/fake_vrpathreg.cpp)
endif()

# The folder that testers get, in <build>/package.
set(PACKAGE ${CMAKE_BINARY_DIR}/package)
add_custom_target(
	package-folder
	COMMAND ${CMAKE_COMMAND} -E rm -rf ${PACKAGE}
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/package ${PACKAGE}
	COMMAND ${CMAKE_COMMAND} -E make_directory ${PACKAGE}/psvr2_lhsync/bin/win64 ${PACKAGE}/licenses
	COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:driver_psvr2_lhsync> ${PACKAGE}/psvr2_lhsync/bin/win64
	COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/doc/windows.md ${PACKAGE}/README.txt
	COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/LICENSE ${PACKAGE}/licenses/psvr2-lhsync.txt
	COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/third_party/questlhsync/LICENSE ${PACKAGE}/licenses/QuestLHSync.txt
	COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/third_party/minhook/LICENSE.txt ${PACKAGE}/licenses/MinHook.txt
	COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/third_party/openvr/LICENSE ${PACKAGE}/licenses/OpenVR.txt
	DEPENDS driver_psvr2_lhsync
	)
