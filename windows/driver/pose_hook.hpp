// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
/*!
 * @file
 * @brief  Lets only pose updates into a hook of IVRServerDriverHost::TrackedDevicePoseUpdated.
 *
 * What SteamVR hands to drivers only passes calls on, and functions in the same place of different interfaces can be
 * one and the same code. IVRDriverInput::UpdateBooleanComponent is in the same place as TrackedDevicePoseUpdated, so
 * button presses came through the hook too, and lost half of their handle and their time.
 *
 * So this looks at what is passed before any compiled code can touch it. All else goes on with every register as it
 * was.
 */
#pragma once

#include <cstdint>

//! Bytes of vr::DriverPose_t.
#define LHWIN_POSE_SIZE 280

/*!
 * Defines the function @p name to hook with. It goes on to @p handler for poses, else to what the variable
 * @p original points to. Both have to be extern "C".
 *
 * A pose has a device number below 64, a real address and the right size.
 */
#define LHWIN_TEXT_(x) #x
#define LHWIN_TEXT(x) LHWIN_TEXT_(x)
#define LHWIN_POSE_HOOK(name, handler, original)                                                                       \
	__asm__(".text\n"                                                                                              \
	        ".p2align 4\n"                                                                                         \
	        ".globl " #name "\n" #name ":\n"                                                                       \
	        "	cmpl $" LHWIN_TEXT(LHWIN_POSE_SIZE) ", %r9d\n"                                                                       \
	        "	jne 1f\n"                                                                                      \
	        "	cmpq $64, %rdx\n"                                                                              \
	        "	jae 1f\n"                                                                                      \
	        "	cmpq $0x10000, %r8\n"                                                                          \
	        "	jb 1f\n"                                                                                       \
	        "	jmp " #handler "\n"                                                                            \
	        "1:	jmp *" #original "(%rip)\n");                                                                  \
	extern "C" void name()
