// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
/*!
 * @file
 * @brief  Runs the add-on as SteamVR would, next to a stand-in for Sony's driver, with a recording of a simulated
 *         room played in real time. Checks that lighthouse devices end up where they really are.
 *
 * fake-steamvr <add-on dll> <winusb or libusb> <recording> [room] [norecord] [realign]
 */
#include "packets.hpp"

#include "psvr2/psvr2_lighthouse_os.hpp"

#include "openvr_driver.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Pose
{
	M3 R;
	V3 p;

	Pose
	operator*(const Pose &o) const
	{
		return {R * o.R, R * o.p + p};
	}
};

const M3 IDENTITY;
//! The simulation's, from lighthouse space to the headset's.
const Pose TRUTH = {Ry(37 / kDeg), {0.8, 0.05, -1.3}};
//! What our Sony does to the headset's poses.
const Pose WORLD = {Ry(123 / kDeg), {1.2, -0.4, 0.8}}, HEAD = {Tilt(-1.4 / kDeg, 0), {0.01, 0.02, -0.09}};

struct FakeDevice
{
	const char *system, *serial, *model;
	int32_t type;
	bool added = false;
	vr::DriverPose_t last = {};
};
std::vector<FakeDevice> devices = {
    {"playstation_vr2", "SECRET-HMD-SERIAL", "PlayStation VR2", vr::TrackedDeviceClass_HMD},
    {"lighthouse", "LHB-0000000A", "HTC V2-XD/XE", vr::TrackedDeviceClass_TrackingReference},
    {"lighthouse", "LHB-0000000B", "HTC V2-XD/XE", vr::TrackedDeviceClass_TrackingReference},
    {"lighthouse", "LHB-0000000C", "HTC V2-XD/XE", vr::TrackedDeviceClass_TrackingReference},
    {"lighthouse", "SECRET-LHR-1", "Knuckles Right", vr::TrackedDeviceClass_Controller},
    {"lighthouse", "SECRET-LHR-2", "VIVE Tracker", vr::TrackedDeviceClass_GenericTracker},
    {"other", "SECRET-X", "Something", vr::TrackedDeviceClass_GenericTracker},
};

struct Host : vr::IVRServerDriverHost
{
	bool
	TrackedDeviceAdded(const char *, vr::ETrackedDeviceClass, vr::ITrackedDeviceServerDriver *) override
	{
		return true;
	}
	__attribute__((noinline)) void
	TrackedDevicePoseUpdated(uint32_t id, const vr::DriverPose_t &pose, uint32_t size) override
	{
		if (id < devices.size() && size == sizeof(pose)) {
			devices[id].last = pose;
		}
	}
	void
	VsyncEvent(double) override
	{}
	void
	VendorSpecificEvent(uint32_t, vr::EVREventType, const vr::VREvent_Data_t &, double) override
	{}
	bool
	IsExiting() override
	{
		return false;
	}
	bool
	PollNextEvent(vr::VREvent_t *, uint32_t) override
	{
		return false;
	}
	void
	GetRawTrackedDevicePoses(float, vr::TrackedDevicePose_t *, uint32_t) override
	{}
	void
	RequestRestart(const char *, const char *, const char *, const char *) override
	{}
	uint32_t
	GetFrameTimings(vr::Compositor_FrameTiming *, uint32_t) override
	{
		return 0;
	}
	void
	SetDisplayEyeToHead(uint32_t, const vr::HmdMatrix34_t &, const vr::HmdMatrix34_t &) override
	{}
	void
	SetDisplayProjectionRaw(uint32_t, const vr::HmdRect2_t &, const vr::HmdRect2_t &) override
	{}
	void
	SetRecommendedRenderTargetSize(uint32_t, uint32_t, uint32_t) override
	{}
};

//! Buttons, just the start of vr::IVRDriverInput. Handles use all 64 bits.
constexpr uint64_t BUTTON = (7ull << 32) | 4;
struct Input
{
	uint64_t handle = 0;
	bool value = false;
	double time = 0;

	virtual vr::EVRInputError
	CreateBooleanComponent(uint64_t, const char *, uint64_t *)
	{
		return vr::VRInputError_None;
	}
	virtual vr::EVRInputError
	UpdateBooleanComponent(uint64_t h, bool v, double t)
	{
		handle = h;
		value = v;
		time = t;
		return h == BUTTON ? vr::VRInputError_None : vr::VRInputError_InvalidHandle;
	}
};

} // namespace

/*
 * SteamVR gives drivers objects that only pass calls on. Their functions are the same code for every interface, so one
 * that is hooked for one is hooked for all.
 */
#define PASS_ON(N)                                                                                                     \
	__asm__(".text\n.p2align 4\n.globl pass_on_" #N "\npass_on_" #N ":\n"                                          \
	        "	movq 8(%rcx), %rcx\n	movq (%rcx), %rax\n	jmp *8*" #N "(%rax)\n	.p2align 4, 0xcc\n");      \
	extern "C" void pass_on_##N()
PASS_ON(0);
PASS_ON(1);
PASS_ON(2);
PASS_ON(3);
PASS_ON(4);
PASS_ON(5);

namespace {

void (*const pass_on[])() = {pass_on_0, pass_on_1, pass_on_2, pass_on_3, pass_on_4, pass_on_5};
struct PassOn
{
	void (*const *functions)() = pass_on;
	void *to;
};

struct Settings : vr::IVRSettings
{
	std::map<std::string, bool> bools;

	const char *
	GetSettingsErrorNameFromEnum(vr::EVRSettingsError) override
	{
		return "";
	}
	void
	SetBool(const char *s, const char *k, bool v, vr::EVRSettingsError *e) override
	{
		bools[std::string(s) + "." + k] = v;
		set(e, true);
	}
	void
	SetInt32(const char *, const char *, int32_t, vr::EVRSettingsError *) override
	{}
	void
	SetFloat(const char *, const char *, float, vr::EVRSettingsError *) override
	{}
	void
	SetString(const char *, const char *, const char *, vr::EVRSettingsError *) override
	{}
	bool
	GetBool(const char *s, const char *k, vr::EVRSettingsError *e) override
	{
		const auto it = bools.find(std::string(s) + "." + k);
		set(e, it != bools.end());
		return it != bools.end() && it->second;
	}
	int32_t
	GetInt32(const char *, const char *, vr::EVRSettingsError *e) override
	{
		set(e, false);
		return 0;
	}
	float
	GetFloat(const char *, const char *, vr::EVRSettingsError *e) override
	{
		set(e, false);
		return 0;
	}
	void
	GetString(const char *, const char *, char *v, uint32_t n, vr::EVRSettingsError *e) override
	{
		if (n > 0) {
			v[0] = 0;
		}
		set(e, false);
	}
	void
	RemoveSection(const char *, vr::EVRSettingsError *) override
	{}
	void
	RemoveKeyInSection(const char *, const char *, vr::EVRSettingsError *) override
	{}
	static void
	set(vr::EVRSettingsError *e, bool ok)
	{
		if (e != nullptr) {
			*e = ok ? vr::VRSettingsError_None : vr::VRSettingsError_UnsetSettingHasNoDefault;
		}
	}
};

struct Properties : vr::IVRProperties
{
	vr::ETrackedPropertyError
	ReadPropertyBatch(vr::PropertyContainerHandle_t c, vr::PropertyRead_t *all, uint32_t count) override
	{
		const FakeDevice &d = devices.at(c - 100);
		for (uint32_t i = 0; i < count; i++) {
			vr::PropertyRead_t &r = all[i];
			const char *text = nullptr;
			switch (r.prop) {
			case vr::Prop_TrackingSystemName_String: text = d.system; break;
			case vr::Prop_SerialNumber_String: text = d.serial; break;
			case vr::Prop_ModelNumber_String: text = d.model; break;
			case vr::Prop_ModeLabel_String: text = "b"; break;
			default: break;
			}
			r.eError = vr::TrackedProp_Success;
			if (text != nullptr && r.unBufferSize > strlen(text)) {
				strcpy((char *)r.pvBuffer, text);
				r.unTag = vr::k_unStringPropertyTag;
				r.unRequiredBufferSize = (uint32_t)strlen(text) + 1;
			} else if (r.prop == vr::Prop_DeviceClass_Int32 && r.unBufferSize >= 4) {
				memcpy(r.pvBuffer, &d.type, 4);
				r.unTag = vr::k_unInt32PropertyTag;
				r.unRequiredBufferSize = 4;
			} else {
				r.eError = vr::TrackedProp_UnknownProperty;
			}
		}
		return vr::TrackedProp_Success;
	}
	vr::ETrackedPropertyError
	WritePropertyBatch(vr::PropertyContainerHandle_t, vr::PropertyWrite_t *, uint32_t) override
	{
		return vr::TrackedProp_Success;
	}
	const char *
	GetPropErrorNameFromEnum(vr::ETrackedPropertyError) override
	{
		return "";
	}
	vr::PropertyContainerHandle_t
	TrackedDeviceToPropertyContainer(vr::TrackedDeviceIndex_t i) override
	{
		return i < devices.size() && devices[i].added ? 100 + i : vr::k_ulInvalidPropertyContainer;
	}
};

struct DriverLog : vr::IVRDriverLog
{
	void
	Log(const char *text) override
	{
		printf("%s\n", text);
	}
};

struct Context : vr::IVRDriverContext
{
	Host real_host;
	Input real_input;
	PassOn host{.to = &real_host}, input{.to = &real_input};
	Settings settings;
	Properties properties;
	DriverLog log;

	void *
	GetGenericInterface(const char *name, vr::EVRInitError *e) override
	{
		if (e != nullptr) {
			*e = vr::VRInitError_None;
		}
		const std::string s = name;
		if (s == vr::IVRServerDriverHost_Version || s == "IVRServerDriverHost_005") {
			return &host;
		}
		if (s == vr::IVRDriverInput_Version) {
			return &input;
		}
		if (s == vr::IVRSettings_Version) {
			return &settings;
		}
		if (s == vr::IVRProperties_Version) {
			return &properties;
		}
		if (s == vr::IVRDriverLog_Version) {
			return &log;
		}
		if (s == vr::IVRDriverManager_Version || s == vr::IVRResources_Version) {
			return &log; // Has to be there, isn't used.
		}
		if (e != nullptr) {
			*e = vr::VRInitError_Init_InterfaceNotFound;
		}
		return nullptr;
	}
	vr::DriverHandle_t
	GetDriverHandle() override
	{
		return 1;
	}
};

vr::DriverPose_t
driver_pose(const Pose &at)
{
	vr::DriverPose_t p = {};
	const Quat q = ToQuat(at.R);
	p.qWorldFromDriverRotation = {1, 0, 0, 0};
	p.qDriverFromHeadRotation = {1, 0, 0, 0};
	p.qRotation = {q.w, q.x, q.y, q.z};
	for (int i = 0; i < 3; i++) {
		p.vecPosition[i] = at.p[i];
	}
	p.result = vr::TrackingResult_Running_OK;
	p.poseIsValid = p.deviceIsConnected = true;
	return p;
}

//! Where a device was shown.
V3
shown(const vr::DriverPose_t &p)
{
	const auto &w = p.qWorldFromDriverRotation;
	return ToM3(Quat{w.w, w.x, w.y, w.z}) * V3{p.vecPosition[0], p.vecPosition[1], p.vecPosition[2]} +
	       V3{p.vecWorldFromDriverTranslation[0], p.vecWorldFromDriverTranslation[1],
	          p.vecWorldFromDriverTranslation[2]};
}

packets::Bytes
unhex(const std::string &hex)
{
	packets::Bytes data;
	for (size_t i = 0; i + 1 < hex.size(); i += 2) {
		data.push_back((uint8_t)std::stoi(hex.substr(i, 2), nullptr, 16));
	}
	return data;
}

template <typename F>
F
function(HMODULE module, const char *name)
{
	F f = (F)(void *)GetProcAddress(module, name);
	if (f == nullptr) {
		printf("FAILED: no %s\n", name);
		exit(1);
	}
	return f;
}

HMODULE
load(const std::string &path)
{
	HMODULE module = LoadLibraryExA(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (module == nullptr) {
		printf("FAILED: can't load %s, error %lu\n", path.c_str(), GetLastError());
		exit(1);
	}
	return module;
}

} // namespace

int
main(int argc, char **argv)
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	if (argc < 4) {
		printf("fake-steamvr <add-on dll> <folder of the fakes> <recording> [room] [norecord] [realign]\n");
		return 1;
	}
	const std::string fakes = argv[2];
	const bool libusb = fakes.find("libusb") != std::string::npos;
	bool with_room = false, no_record = false, realign = false;
	for (int i = 4; i < argc; i++) {
		with_room |= strcmp(argv[i], "room") == 0;
		no_record |= strcmp(argv[i], "norecord") == 0;
		realign |= strcmp(argv[i], "realign") == 0;
	}

	// The add-on first here, then Sony's. SteamVR does it in either order.
	const HMODULE addon = load(argv[1]);
	const auto factory = function<void *(*)(const char *, int *)>(addon, "HmdDriverFactory");
	int error = 0;
	auto *provider = (vr::IServerTrackedDeviceProvider *)factory(vr::IServerTrackedDeviceProvider_Version, &error);
	if (provider == nullptr || factory("something else", &error) != nullptr) {
		printf("FAILED: the factory\n");
		return 1;
	}
	const HMODULE usb = load(fakes + (libusb ? "\\libusb-1.0.dll" : "\\winusb.dll"));
	const HMODULE sony = load(fakes + "\\driver_playstation_vr2.dll");
	Sleep(50);
	function<void (*)()>(sony, "fake_start")();
	const auto feed = function<void (*)(int, const unsigned char *, size_t)>(usb, "fake_feed");
	const auto send = [&](int endpoint, const packets::Bytes &b) { feed(endpoint, b.data(), b.size()); };

	Context context;
	if (no_record) {
		// The headset sends its calibration before SteamVR gets to us, and only then.
		context.settings.bools["driver_psvr2_lhsync.record"] = false;
		std::ifstream in(argv[3]);
		std::string word;
		while (in >> word && word != "C") {
		}
		in >> word;
		send(0x8b, packets::calibration(unhex(word)));
		Sleep(300);
	}
	if (provider->Init(&context) != vr::VRInitError_None) {
		printf("FAILED: Init\n");
		return 1;
	}
	if (!context.settings.bools["steamvr.activateMultipleDrivers"]) {
		printf("FAILED: activateMultipleDrivers isn't on\n");
		return 1;
	}
	for (FakeDevice &d : devices) {
		d.added = true;
	}
	auto *host = (vr::IVRServerDriverHost *)(void *)&context.host;
	auto *input = (vr::IVRDriverInput *)(void *)&context.input;
	int presses = 0, lost_presses = 0;
	const auto report = [&](uint32_t id, const Pose &at) {
		const vr::DriverPose_t p = driver_pose(at);
		host->TrackedDevicePoseUpdated(id, p, sizeof(p));
	};

	HANDLE mapping = nullptr;
	openhouse_room *room = nullptr;
	if (with_room) {
		mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(*room),
		                             OPENHOUSE_ROOM_WIN32_NAME);
		room = (openhouse_room *)MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(*room));
		room->magic = OPENHOUSE_ROOM_MAGIC;
		room->version = OPENHOUSE_ROOM_VERSION;
		room->pid = (int)GetCurrentProcessId();
		room->settled = 1;
		room->epoch = 1;
		strcpy(room->room, "test");
	}

	std::ifstream in(argv[3]);
	std::string line;
	std::map<std::string, Pose> stations;
	V3 device[2];
	Pose own;
	double first = -1, start = 0, now = 0, next_frame = 0, next_status = 0, aligned_at = -1, worst = 0;
	int64_t vts_ns = 0;
	const std::string data = getenv("PSVR2_LHSYNC_DIR") != nullptr ? getenv("PSVR2_LHSYNC_DIR") : ".";
	bool asked = false, let_go = false;
	std::mt19937 rng(1);
	std::normal_distribution<double> noise(0, 1);
	while (std::getline(in, line)) {
		std::istringstream s(line);
		std::string kind;
		s >> kind;
		if (kind == "C") {
			std::string hex;
			s >> hex;
			if (!no_record) {
				send(0x8b, packets::calibration(unhex(hex)));
			}
		} else if (kind == "S") {
			std::string serial;
			int channel;
			Quat q;
			V3 p;
			s >> serial >> channel >> q.w >> q.x >> q.y >> q.z >> p.x >> p.y >> p.z;
			stations[serial] = {ToM3(q), p};
		} else if (kind == "D") {
			unsigned id;
			int64_t at;
			V3 p;
			s >> id >> at >> p.x >> p.y >> p.z;
			device[id & 1] = p;
		} else if (kind == "P") {
			Quat q;
			V3 p;
			s >> vts_ns >> q.w >> q.x >> q.y >> q.z >> p.x >> p.y >> p.z;
			const double t = (double)vts_ns * 1e-9;
			if (first < 0) {
				first = t;
				start = lhos::monotonic_s();
			}
			// In real time.
			while ((now = lhos::monotonic_s() - start) < t - first) {
				Sleep(1);
			}
			const uint32_t us = (uint32_t)(vts_ns / 1000);
			send(0x88, packets::status(us, 16));
			own = {ToM3(q), p};
			// What the headset itself says turns slowly, which Sony's driver makes up for.
			const Pose turned = Pose{Ry(3 * now / 60 / kDeg), {0.001 * now, 0, 0}} * own;
			send(0x83, packets::slam(us, ToQuat(turned.R), turned.p));

			report(0, WORLD * own * HEAD);
			for (int i = 0; i < 2; i++) {
				report(4 + (uint32_t)i, {IDENTITY, device[i]});
			}
			report(6, {IDENTITY, {1, 2, 3}});
			// Buttons of any driver work as ever.
			const bool down = ++presses % 2 == 0;
			context.real_input = {};
			const auto result = input->UpdateBooleanComponent(BUTTON, down, 0.25);
			lost_presses += result != vr::VRInputError_None || context.real_input.handle != BUTTON ||
			                context.real_input.value != down || context.real_input.time != 0.25;
			for (uint32_t i = 1; i <= 3; i++) {
				if (stations.count(devices[i].serial) != 0) {
					report(i, stations[devices[i].serial]);
				}
			}
			if (room != nullptr) {
				room->seq++;
				int n = 0;
				for (const auto &[serial, pose] : stations) {
					openhouse_room_base &b = room->bases[n++];
					const Quat o = ToQuat(pose.R);
					strcpy(b.serial, serial.c_str());
					b.visible = b.placed = 1;
					b.sigma = 0.002;
					b.q[0] = o.w, b.q[1] = o.x, b.q[2] = o.y, b.q[3] = o.z;
					for (int i = 0; i < 3; i++) {
						b.p[i] = pose.p[i];
					}
				}
				room->count = n;
				room->beat = lhos::monotonic_s();
				room->seq++;
			}

			if (now >= next_frame) {
				next_frame = now + 1 / 90.;
				provider->RunFrame();
			}
			if (realign && !asked && now > 45) {
				asked = true;
				std::ofstream(data + "\\realign") << "x";
			}
			const bool moved = norm(shown(devices[5].last) - device[1]) > 0.01;
			if (asked && now > 48 && !moved) {
				let_go = true;
			}
			if (moved) {
				aligned_at = aligned_at < 0 ? now : aligned_at;
				double off = 0;
				for (int i = 0; i < 2; i++) {
					off = std::max(off, norm(shown(devices[4 + (size_t)i].last) - (WORLD * TRUTH * Pose{IDENTITY, device[i]}).p));
				}
				if (now > 90) {
					worst = std::max(worst, off);
				}
				if (now >= next_status) {
					printf("== %.0f s: devices are %.1f cm off\n", now, off * 100);
				}
			}
			if (now >= next_status) {
				next_status = now + 10;
			}
		} else if (kind == "L") {
			int64_t t_us = 0;
			s >> t_us;
			packets::Bytes ld(36944, 0);
			ld[0] = 'L';
			ld[1] = 'D';
			packets::put<uint32_t>(ld, 8, (uint32_t)t_us);
			for (size_t c = 0; c < 4; c++) {
				std::string camera;
				s >> camera;
				const size_t at = 0x40 + c * (4 + 256 * 0x24);
				const packets::Bytes leds = unhex(camera.substr(camera.find(':') + 1));
				ld[at] = (uint8_t)std::stoi(camera);
				std::copy(leds.begin(), leds.end(), ld.begin() + (std::ptrdiff_t)at + 3);
			}
			send(0x89, ld);
		}
	}

	const V3 stranger = shown(devices[6].last);
	const vr::DriverPose_t hmd = devices[0].last;
	const V3 head_off = shown(hmd) - (WORLD * own * HEAD).p;

	// SteamVR closes: our part first, with Sony's still reading.
	provider->Cleanup();
	report(4, {IDENTITY, {1, 1, 1}});
	const double after = norm(shown(devices[4].last) - V3{1, 1, 1});
	send(0x88, packets::status((uint32_t)(vts_ns / 1000)));
	Sleep(50);
	function<void (*)()>(usb, "fake_close")();
	const long long read = function<long long (*)()>(sony, "fake_stop")();
	FreeLibrary(addon);
	report(4, {IDENTITY, {1, 1, 1}});

	int failures = 0;
	const auto check = [&](bool ok, const char *what) {
		printf("%s: %s\n", ok ? "ok" : "FAILED", what);
		failures += !ok;
	};
	printf("aligned after %.1f s, at worst %.1f cm off at the end, Sony's stand-in read %lld bytes\n", aligned_at,
	       worst * 100, read);
	check(aligned_at > 0 && aligned_at < 85, "devices were moved");
	check(worst < 0.05, "to where they really are");
	check(norm(stranger - V3{1, 2, 3}) < 1e-9, "devices of other drivers are left alone");
	check(norm(head_off) < 1e-6, "so is the headset");
	check(presses > 1000 && lost_presses == 0, "controllers' buttons get through");
	if (realign) {
		std::ifstream log(data + "\\psvr2-lhsync.log");
		int aligned = 0, starts = 0;
		for (std::string l; std::getline(log, l);) {
			aligned += l.find("aligned with the base stations") != std::string::npos;
			starts += l.find("starting over, as asked") != std::string::npos;
		}
		check(asked && starts == 1 && aligned == 2, "it lined up again when asked");
		check(!let_go, "and devices stayed where they were meanwhile");
	}
	check(after < 1e-9, "nothing is moved once SteamVR is done with the add-on");
	check(read > 1000000, "Sony's driver still gets its data");
	if (room != nullptr) {
		UnmapViewOfFile(room);
		CloseHandle(mapping);
	}
	return failures == 0 ? 0 : 1;
}
