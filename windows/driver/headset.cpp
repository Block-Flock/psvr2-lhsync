// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
#include "headset.hpp"

#include "psvr2/psvr2_lighthouse_os.hpp"

#include "mathx.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace lhwin {
namespace {

constexpr size_t STATUS_HEADER = 32, IMU_RECORD = 24, SLAM_RECORD = 512, LD_PAYLOAD = 36944;
constexpr size_t LD_HEADER = 0x40, LD_CAMERA = 4 + 256 * 0x24;
constexpr size_t VD_HEADER = 32, VD_ENTRY = 12, VD_MOST = 4 << 20;
constexpr uint16_t VD_CAMERAS = 0x11;
constexpr int64_t IMU_PERIOD_NS = 500000;
constexpr int CLOCK_SAMPLES = 100;

template <typename T>
T
get(const uint8_t *at)
{
	T value;
	memcpy(&value, at, sizeof(value));
	return value;
}

} // namespace

Headset::Headset(std::string calibration_file, Log log, OnHead on_head)
    : calibration_file(std::move(calibration_file)), log(std::move(log)), on_head(std::move(on_head))
{}

void
Headset::set_sync(psvr2_lighthouse_sync *to)
{
	std::lock_guard<std::mutex> lock(mutex);
	ls = to;
	if (ls != nullptr && !calibration.empty()) { // The headset won't send it again.
		psvr2_lighthouse_sync_set_calibration(ls, calibration.data(), calibration.size());
	}
}

Headset::Status
Headset::status() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return now;
}

void
Headset::packet(uint8_t endpoint, const uint8_t *data, size_t size, double host_s)
{
	if (data == nullptr || size == 0 || (endpoint & 0x80) == 0) {
		return;
	}
	std::lock_guard<std::mutex> lock(mutex);
	EndpointStats &s = now.endpoint[endpoint & 0x0f];
	s.reads++;
	s.bytes += size;
	s.smallest = std::min(s.smallest, size);
	s.biggest = std::max(s.biggest, size);
	s.last_s = host_s;
	memcpy(s.start, data, std::min(size, sizeof(s.start)));
	if (ls == nullptr) {
		return;
	}

	switch (endpoint) {
	case STATUS: on_status(data, size, host_s); break;
	case SLAM: on_slam(data, size); break;
	case LED_DETECTOR: on_led_detector(data, size); break;
	case CALIBRATION: on_calibration(data, size); break;
	default: break;
	}
}

//! Everything the headset sends has the same 32 bit clock, which overflows after 71 minutes.
int64_t
Headset::unwrap(uint32_t us)
{
	if (!have_vts) {
		have_vts = true;
		vts_us = us;
		vts_ns = (int64_t)us * 1000;
	}
	const int32_t delta = (int32_t)(us - vts_us);
	const int64_t ns = vts_ns + (int64_t)delta * 1000;
	if (delta > 0 || delta < -1000000) { // It went on, or started over.
		vts_us = us;
		vts_ns = ns;
	}
	return ns;
}

void
Headset::on_status(const uint8_t *data, size_t size, double host_s)
{
	if (size < STATUS_HEADER + IMU_RECORD) {
		now.endpoint[STATUS & 0x0f].bad++;
		return;
	}
	const int64_t received_ns = (int64_t)(host_s * 1e9);
	const size_t count = (size - STATUS_HEADER) / IMU_RECORD;
	for (size_t i = 0; i < count; i++) {
		const int64_t at = unwrap(get<uint32_t>(data + STATUS_HEADER + i * IMU_RECORD));
		const int64_t got = received_ns - (int64_t)(count - 1 - i) * IMU_PERIOD_NS - at;
		if (clock_samples == 0 || std::llabs(got - host_minus_vts_ns) > 200000000) {
			clock_samples = 0;
			host_minus_vts_ns = got;
		} else {
			// As the Linux driver does, a slow average over the jitter of USB.
			host_minus_vts_ns = (host_minus_vts_ns - got) * 993 / 1000 + got;
		}
		clock_samples = std::min(clock_samples + 1, CLOCK_SAMPLES);
	}
	now.clock = clock_samples >= CLOCK_SAMPLES;
	if (now.clock) {
		psvr2_lighthouse_sync_push_clock(ls, host_minus_vts_ns);
	}
}

void
Headset::on_slam(const uint8_t *data, size_t size)
{
	if (size % SLAM_RECORD != 0) {
		now.endpoint[SLAM & 0x0f].bad++;
	}
	for (; size >= SLAM_RECORD; data += SLAM_RECORD, size -= SLAM_RECORD) {
		if (data[0] != 'S' || data[1] != 'L') {
			now.endpoint[SLAM & 0x0f].bad++;
			continue;
		}
		float p[3], q[4];
		memcpy(p, data + 16, sizeof(p));
		memcpy(q, data + 28, sizeof(q));
		const double len = std::sqrt((double)q[0] * q[0] + (double)q[1] * q[1] + (double)q[2] * q[2] +
		                             (double)q[3] * q[3]);
		if (!(len > 0.7 && len < 1.4) || !std::isfinite(p[0] + p[1] + p[2]) || !now.clock) {
			continue;
		}
		// The headset's axes to OpenXR's, its upright, and from its IMU to the head.
		const Quat raw = {q[0] / len, -q[2] / len, -q[1] / len, q[3] / len};
		const M3 R = ToM3(Quat{std::sqrt(0.5), 0, 0, std::sqrt(0.5)}) * ToM3(raw);
		const V3 at = V3{p[2], p[1], -p[0]} + R * V3{0.000247, -0.000273, 0.104826};
		const Quat o = ToQuat(R);
		const xrt_pose pose = {{(float)o.x, (float)o.y, (float)o.z, (float)o.w},
		                       {(float)at.x, (float)at.y, (float)at.z}};
		const int64_t ns = unwrap(get<uint32_t>(data + 8));
		psvr2_lighthouse_sync_push_head_pose(ls, &pose, ns);
		now.poses++;
		if (on_head) {
			on_head((double)(ns + host_minus_vts_ns) * 1e-9, pose);
		}
	}
}

void
Headset::on_led_detector(const uint8_t *data, size_t size)
{
	// It might be read in pieces.
	if (size >= 2 && data[0] == 'L' && data[1] == 'D') {
		partial_ld.clear();
	} else if (partial_ld.empty()) {
		now.endpoint[LED_DETECTOR & 0x0f].bad++;
		return;
	}
	if (partial_ld.size() + size > 4 * LD_PAYLOAD) {
		partial_ld.clear();
		return;
	}
	partial_ld.insert(partial_ld.end(), data, data + size);
	if (partial_ld.size() < LD_PAYLOAD) {
		return;
	}
	if (now.clock) {
		for (int c = 0; c < 4; c++) {
			now.spots += partial_ld[LD_HEADER + (size_t)c * LD_CAMERA];
		}
		const uint32_t us = get<uint32_t>(partial_ld.data() + 8);
		psvr2_lighthouse_sync_push_ld(ls, partial_ld.data(), partial_ld.size(), us, unwrap(us));
		now.frames++;
	}
	partial_ld.clear();
}

void
Headset::on_calibration(const uint8_t *data, size_t size)
{
	if (size >= 2 && data[0] == 'V' && data[1] == 'D') {
		partial_vd.clear();
	} else if (partial_vd.empty()) {
		return;
	}
	if (partial_vd.size() + size > VD_MOST) {
		partial_vd.clear();
		return;
	}
	partial_vd.insert(partial_vd.end(), data, data + size);

	const uint8_t *at = partial_vd.data();
	size_t left = partial_vd.size();
	while (left >= VD_HEADER) {
		if (at[0] != 'V' || at[1] != 'D') {
			break;
		}
		const uint32_t length = get<uint32_t>(at + 4);
		const size_t entries = get<uint16_t>(at + 8);
		if (length < VD_HEADER + entries * VD_ENTRY || length > VD_MOST) {
			break;
		}
		if (length > left) {
			partial_vd.erase(partial_vd.begin(), partial_vd.end() - (std::ptrdiff_t)left);
			return; // The rest is still to come.
		}
		for (size_t i = 0; i < entries; i++) {
			const uint8_t *entry = at + VD_HEADER + i * VD_ENTRY;
			const uint32_t bytes = get<uint32_t>(entry + 4), offset = get<uint32_t>(entry + 8);
			if (get<uint16_t>(entry) != VD_CAMERAS || offset > length || bytes > length - offset) {
				continue;
			}
			if (set_calibration(at + offset, bytes)) {
				now.calibration_kept = false;
				const std::string tmp = calibration_file + ".tmp";
				if (FILE *f = lhos::open_for_writing(tmp)) {
					const bool ok = fwrite(at + offset, 1, bytes, f) == bytes;
					if (fclose(f) == 0 && ok) {
						lhos::replace_file(tmp, calibration_file);
					}
				}
				log("calibration: got it from the headset");
			} else {
				log("calibration: the headset's cameras are described in a way I don't know (" +
				    std::to_string(bytes) + " bytes)");
			}
		}
		at += length;
		left -= length;
	}
	partial_vd.clear();
}

bool
Headset::set_calibration(const uint8_t *data, size_t size)
{
	if (ls == nullptr || !psvr2_lighthouse_sync_set_calibration(ls, data, size)) {
		return false;
	}
	calibration.assign(data, data + size);
	now.calibration = true;
	return true;
}

void
Headset::use_kept_calibration()
{
	std::lock_guard<std::mutex> lock(mutex);
	if (now.calibration) {
		return;
	}
	std::vector<uint8_t> data(1 << 16);
	size_t size = 0;
	if (FILE *f = fopen(calibration_file.c_str(), "rb")) {
		size = fread(data.data(), 1, data.size(), f);
		fclose(f);
	}
	if (size > 0 && set_calibration(data.data(), size)) {
		now.calibration_kept = true;
		log("calibration: using the one from last time, right as long as it's the same headset");
	}
}

} // namespace lhwin
