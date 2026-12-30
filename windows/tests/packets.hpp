// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
//! @file @brief Makes USB packets like the headset's, for tests.
#pragma once

#include "xrt/xrt_defines.h"

#include "mathx.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace packets {

using Bytes = std::vector<uint8_t>;

template <typename T>
void
put(Bytes &b, size_t at, T value)
{
	memcpy(&b[at], &value, sizeof(value));
}

//! @p count IMU samples, the last of them at @p vts_us.
inline Bytes
status(uint32_t vts_us, int count = 2)
{
	Bytes b(32 + (size_t)count * 24, 0);
	for (int i = 0; i < count; i++) {
		put<uint32_t>(b, 32 + (size_t)i * 24, vts_us - (uint32_t)(count - 1 - i) * 500);
	}
	return b;
}

//! For a pose of the head as the Linux driver has it, undoing what is done to it.
inline Bytes
slam(uint32_t vts_us, const Quat &q, V3 p)
{
	const M3 R = ToM3(q);
	const V3 at = p - R * V3{0.000247, -0.000273, 0.104826};
	const Quat raw = ToQuat(T(ToM3(Quat{std::sqrt(0.5), 0, 0, std::sqrt(0.5)})) * R);
	Bytes b(512, 0);
	memcpy(b.data(), "SLA\x01", 4);
	put<uint32_t>(b, 4, 512);
	put<uint32_t>(b, 8, vts_us);
	put<uint32_t>(b, 12, 3);
	put<float>(b, 16, (float)-at.z);
	put<float>(b, 20, (float)at.y);
	put<float>(b, 24, (float)at.x);
	put<float>(b, 28, (float)raw.w);
	put<float>(b, 32, (float)-raw.y);
	put<float>(b, 36, (float)-raw.x);
	put<float>(b, 40, (float)raw.z);
	return b;
}

//! The camera calibration among something else, as the headset sends it once.
inline Bytes
calibration(const Bytes &block)
{
	const uint32_t first = 0x200, size = first + 16 + (uint32_t)block.size();
	Bytes b(size, 0);
	b[0] = 'V';
	b[1] = 'D';
	put<uint16_t>(b, 2, 0x200);
	put<uint32_t>(b, 4, size);
	put<uint16_t>(b, 8, 2);
	put<uint16_t>(b, 32, 0x0a);
	put<uint32_t>(b, 36, 16);
	put<uint32_t>(b, 40, first);
	put<uint16_t>(b, 44, 0x11);
	put<uint32_t>(b, 48, (uint32_t)block.size());
	put<uint32_t>(b, 52, first + 16);
	std::copy(block.begin(), block.end(), b.begin() + first + 16);
	return b;
}

} // namespace packets
