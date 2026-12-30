// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
/*!
 * @file
 * @brief  Listens to what Sony's PS VR2 driver reads from the headset.
 *
 * Only one program can have the headset open, and that's Sony's driver. So this puts itself between that driver and
 * the public functions it reads USB with: WinUSB's, or libusb's where PSVR2 Toolkit is installed. That is done in
 * the driver's import table in memory. No file is changed, none of Sony's code either, and nothing is sent to the
 * headset.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace lhwin::tap {

using OnPacket = std::function<void(uint8_t endpoint, const uint8_t *data, size_t size, double host_s)>;
using Log = std::function<void(const std::string &)>;

//! Starts to look for the driver, and hooks it as soon as it is loaded. Does nothing the second time.
void
start(OnPacket on_packet, Log log);

//! Takes the hooks out again. Reads that are still waiting return through here, so the DLL has to stay loaded.
void
stop();

//! For people, like "driver_playstation_vr2.dll through WinUSB". Empty until there is one.
std::string
source();

//! Reads that were started and never seen to end.
int
unfinished();

} // namespace lhwin::tap
