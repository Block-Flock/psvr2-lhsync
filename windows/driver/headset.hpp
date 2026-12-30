// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
/*!
 * @file
 * @brief  Takes the PS VR2's USB packets apart and hands them to the sync. The layouts are those of the Linux driver
 *         (psvr2_protocol.h in psvr2-ohls).
 */
#pragma once

#include "psvr2/psvr2_lighthouse_sync.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace lhwin {

//! What came in on one of the headset's USB endpoints.
struct EndpointStats
{
	uint64_t reads = 0, bytes = 0, bad = 0;
	size_t smallest = SIZE_MAX, biggest = 0;
	double last_s = -1;
	uint8_t start[4] = {};
};

class Headset
{
public:
	static constexpr uint8_t SLAM = 0x83, CAMERA = 0x87, STATUS = 0x88, LED_DETECTOR = 0x89, CALIBRATION = 0x8b;

	using Log = std::function<void(const std::string &)>;
	//! Gets every head pose with the host's time of it. Can move it into another space for the sync, or keep it from it
	//! by returning false.
	using OnHead = std::function<bool(double host_s, xrt_pose &pose)>;

	//! @p calibration_file keeps the last calibration, for when a start comes too late to see it.
	Headset(std::string calibration_file, Log log, OnHead on_head);

	//! Where it goes, nullptr to stop. Waits for packets being handled.
	void
	set_sync(psvr2_lighthouse_sync *ls);

	//! A finished read, from any thread.
	void
	packet(uint8_t endpoint, const uint8_t *data, size_t size, double host_s);

	//! Uses the kept calibration if none came. Once is enough.
	void
	use_kept_calibration();

	struct Status
	{
		EndpointStats endpoint[16];
		bool calibration = false, calibration_kept = false, clock = false;
		uint64_t poses = 0, frames = 0, spots = 0;
	};

	Status
	status() const;

private:
	void
	on_status(const uint8_t *data, size_t size, double host_s);
	void
	on_slam(const uint8_t *data, size_t size);
	void
	on_led_detector(const uint8_t *data, size_t size);
	void
	on_calibration(const uint8_t *data, size_t size);
	bool
	set_calibration(const uint8_t *data, size_t size);
	int64_t
	unwrap(uint32_t vts_us);

	mutable std::mutex mutex;
	std::string calibration_file;
	Log log;
	OnHead on_head;
	psvr2_lighthouse_sync *ls = nullptr;
	Status now;

	bool have_vts = false;
	uint32_t vts_us = 0; //!< The last one seen, and the same without overflows.
	int64_t vts_ns = 0;
	int64_t host_minus_vts_ns = 0;
	int clock_samples = 0;
	std::vector<uint8_t> calibration, partial_ld, partial_vd;
};

} // namespace lhwin
