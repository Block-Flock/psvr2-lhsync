// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
/*!
 * @file
 * @brief  A SteamVR add-on that lines lighthouse devices up with a PS VR2 that runs on Sony's driver.
 *
 * usb_tap listens to what the headset sends, headset takes it apart, the sync finds where the base stations are from
 * the headset's own point of view, and space finds how SteamVR sees that. This file puts them together, and moves the
 * lighthouse devices as their driver reports them. How that is done follows QuestLHSync (MIT, CreoleVR).
 */
#include "headset.hpp"
#include "pose_hook.hpp"
#include "space.hpp"
#include "usb_tap.hpp"

#include "psvr2/psvr2_lighthouse_os.hpp"

#include "MinHook.h"
#include "openvr_driver.h"

#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef LHSYNC_VERSION
#define LHSYNC_VERSION "unknown"
#endif

namespace {

namespace fs = std::filesystem;
using lhwin::Rigid;

constexpr const char *SECTION = "driver_psvr2_lhsync";
constexpr uint64_t RECORDING_BYTES = 150ull << 20;
constexpr size_t RECORDINGS_KEPT = 3;
constexpr double KEPT_CALIBRATION_AFTER_S = 8;


/*
 *
 * Log
 *
 */

std::mutex log_mutex;
FILE *log_file;
std::atomic<bool> have_steamvr{false};
double started_s;

void
log_line(const std::string &text)
{
	std::lock_guard<std::mutex> lock(log_mutex);
	if (have_steamvr && vr::VRDriverLog() != nullptr) {
		vr::VRDriverLog()->Log(("psvr2-lhsync: " + text).c_str());
	}
	if (log_file != nullptr) {
		char at[32] = "";
		struct tm tm;
		if (lhos::local_time(time(nullptr), tm)) {
			strftime(at, sizeof(at), "%Y-%m-%d %H:%M:%S", &tm);
		}
		fprintf(log_file, "%s %9.3f  %s\n", at, lhos::monotonic_s() - started_s, text.c_str());
		fflush(log_file);
	}
}

__attribute__((format(printf, 1, 2))) std::string
format(const char *f, ...)
{
	char text[1024];
	va_list args;
	va_start(args, f);
	vsnprintf(text, sizeof(text), f, args);
	va_end(args);
	return text;
}

//! A path the C library can open, even if the user's name has letters that the system's code page lacks.
std::string
narrow(const std::wstring &path)
{
	const auto convert = [](const std::wstring &w, bool &lost) {
		BOOL replaced = FALSE;
		std::string out(w.size() * 3 + 1, 0);
		const int n = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, w.c_str(), -1, out.data(), (int)out.size(),
		                                  nullptr, &replaced);
		out.resize(n > 0 ? (size_t)n - 1 : 0);
		lost = replaced || n <= 0;
		return out;
	};
	bool lost = false;
	std::string out = convert(path, lost);
	if (lost) {
		wchar_t brief[MAX_PATH];
		const DWORD n = GetShortPathNameW(path.c_str(), brief, MAX_PATH);
		if (n > 0 && n < MAX_PATH) {
			out = convert(brief, lost);
		}
	}
	return out;
}

std::wstring
make_data_dir()
{
	PWSTR local = nullptr;
	fs::path dir;
	if (const wchar_t *other = _wgetenv(L"PSVR2_LHSYNC_DIR")) { // For tests.
		dir = other;
	} else if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
		dir = fs::path(local) / L"psvr2-lhsync";
	}
	CoTaskMemFree(local);
	std::error_code ignored;
	fs::create_directories(dir / L"state", ignored);
	fs::create_directories(dir / L"recordings", ignored);
	return dir.wstring();
}


/*
 *
 * Moving the devices
 *
 */

enum Kind
{
	UNKNOWN,
	HMD,
	STATION,
	DEVICE,
	OTHER,
};

struct Device
{
	std::atomic<int> kind{UNKNOWN};
	std::string serial; //!< Written once, before kind.
	std::mutex mutex;
	bool have_pose = false;
	xrt_pose pose = {};
	uint32_t channel = 0;
	char letter = 0; //!< What a 1.0 station shows.
};

Device devices[vr::k_unMaxTrackedDeviceCount];
std::atomic<bool> moving{false}; //!< Off before and after our time.
std::atomic<uint64_t> moved_poses{0}, hmd_poses{0};

std::mutex shown_mutex;
bool shown_valid = false;
vr::HmdQuaternion_t shown_q = {1, 0, 0, 0};
V3 shown_p;

//! Guards what the threads that report poses use.
std::mutex work_mutex;
psvr2_lighthouse_sync *sync_ls;
lhwin::Space space;
FILE *space_file;
uint64_t space_bytes;

vr::HmdQuaternion_t
mul(const vr::HmdQuaternion_t &a, const vr::HmdQuaternion_t &b)
{
	return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
	        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}

V3
rotate(const vr::HmdQuaternion_t &q, V3 v)
{
	const V3 u = {q.x, q.y, q.z};
	const V3 c = cross(u, v);
	return v + c * (2 * q.w) + cross(u, c) * 2;
}

//! As SteamVR has it, in what it calls the raw universe. False if it isn't a pose.
bool
raw_pose(const vr::DriverPose_t &p, V3 &at, Quat &q)
{
	const V3 head = rotate(p.qRotation, {p.vecDriverFromHeadTranslation[0], p.vecDriverFromHeadTranslation[1],
	                                     p.vecDriverFromHeadTranslation[2]});
	at = rotate(p.qWorldFromDriverRotation, V3{p.vecPosition[0], p.vecPosition[1], p.vecPosition[2]} + head) +
	     V3{p.vecWorldFromDriverTranslation[0], p.vecWorldFromDriverTranslation[1],
	        p.vecWorldFromDriverTranslation[2]};
	const vr::HmdQuaternion_t r = mul(mul(p.qWorldFromDriverRotation, p.qRotation), p.qDriverFromHeadRotation);
	const double n = r.w * r.w + r.x * r.x + r.y * r.y + r.z * r.z;
	q = {r.w, r.x, r.y, r.z};
	return n > 0.9 && n < 1.1 && std::isfinite(at.x + at.y + at.z);
}

//! Returns whether the pose was changed.
bool
on_pose(uint32_t id, vr::DriverPose_t &p)
{
	if (!moving || id >= vr::k_unMaxTrackedDeviceCount) {
		return false;
	}
	Device &d = devices[id];
	const int kind = d.kind;
	if (kind == UNKNOWN || kind == OTHER) {
		return false;
	}

	V3 at;
	Quat q;
	const bool good =
	    p.poseIsValid && p.deviceIsConnected && p.result == vr::TrackingResult_Running_OK && raw_pose(p, at, q);
	const double t = lhos::monotonic_s() + p.poseTimeOffset;

	if (kind == HMD) {
		if (good) {
			hmd_poses++;
			std::lock_guard<std::mutex> lock(work_mutex);
			space.push_reported(t, q, at);
			static double next = 0;
			if (space_file != nullptr && t >= next && space_bytes < RECORDING_BYTES / 4) {
				next = t + 0.02;
				const int n = fprintf(space_file, "H %.6f %.6f %.6f %.6f %.6f %.5f %.5f %.5f %.4f\n", t, q.w, q.x,
				                      q.y, q.z, at.x, at.y, at.z, p.poseTimeOffset);
				space_bytes += n > 0 ? (uint64_t)n : 0;
			}
		}
		return false;
	}

	if (good && kind == STATION) {
		std::lock_guard<std::mutex> lock(d.mutex);
		d.pose = {{(float)q.x, (float)q.y, (float)q.z, (float)q.w}, {(float)at.x, (float)at.y, (float)at.z}};
		d.have_pose = true;
	} else if (good) {
		std::lock_guard<std::mutex> lock(work_mutex);
		if (sync_ls != nullptr) {
			const xrt_vec3 v = {(float)at.x, (float)at.y, (float)at.z};
			psvr2_lighthouse_sync_push_device(sync_ls, id, &v, (int64_t)(t * 1e9));
		}
	}

	std::lock_guard<std::mutex> lock(shown_mutex);
	if (!shown_valid) {
		return false;
	}
	const V3 w = rotate(shown_q, {p.vecWorldFromDriverTranslation[0], p.vecWorldFromDriverTranslation[1],
	                              p.vecWorldFromDriverTranslation[2]}) +
	             shown_p;
	p.qWorldFromDriverRotation = mul(shown_q, p.qWorldFromDriverRotation);
	for (int i = 0; i < 3; i++) {
		p.vecWorldFromDriverTranslation[i] = w[i];
	}
	moved_poses++;
	return true;
}

/*
 * Every driver reports its poses with IVRServerDriverHost::TrackedDevicePoseUpdated. SteamVR has a few versions of
 * that, and one may call the other.
 */
using PoseUpdated = void (*)(void *, uint32_t, const vr::DriverPose_t &, uint32_t);
constexpr const char *HOSTS[] = {"IVRServerDriverHost_006", "IVRServerDriverHost_005", "IVRServerDriverHost_004"};
constexpr int HOST_COUNT = 3;
void *host_target[HOST_COUNT];
thread_local bool inside = false;

} // namespace

// What the hooked functions did before. By name, as assembly needs them.
extern "C" {
PoseUpdated lhsync_original_0, lhsync_original_1, lhsync_original_2;
}

namespace {

void
pose_updated(PoseUpdated original, void *self, uint32_t id, const vr::DriverPose_t &pose, uint32_t size)
{
	if (inside) {
		original(self, id, pose, size);
		return;
	}
	inside = true;
	vr::DriverPose_t changed = pose;
	const bool use = on_pose(id, changed);
	original(self, id, use ? changed : pose, size);
	inside = false;
}

} // namespace

static_assert(sizeof(vr::DriverPose_t) == LHWIN_POSE_SIZE);
#define LHSYNC_HOOK(I)                                                                                                 \
	extern "C" __attribute__((used)) void lhsync_pose_updated_##I(void *self, uint32_t id,                         \
	                                                              const vr::DriverPose_t &pose, uint32_t size)     \
	{                                                                                                              \
		pose_updated(lhsync_original_##I, self, id, pose, size);                                               \
	}                                                                                                              \
	LHWIN_POSE_HOOK(lhsync_hook_##I, lhsync_pose_updated_##I, lhsync_original_##I)
LHSYNC_HOOK(0);
LHSYNC_HOOK(1);
LHSYNC_HOOK(2);

namespace {

void
hook_host(int i, void *replacement, PoseUpdated &original)
{
	vr::EVRInitError error = vr::VRInitError_None;
	void *host = vr::VRDriverContext()->GetGenericInterface(HOSTS[i], &error);
	if (host == nullptr) {
		return;
	}
	void *target = (*(void ***)host)[1];
	for (void *other : host_target) {
		if (other == target) {
			return;
		}
	}
	if (MH_CreateHook(target, replacement, (void **)&original) != MH_OK || MH_EnableHook(target) != MH_OK) {
		log_line(std::string("steamvr: can't hook ") + HOSTS[i]);
		return;
	}
	host_target[i] = target;
	log_line(std::string("steamvr: hooked ") + HOSTS[i]);
}


/*
 *
 * The add-on
 *
 */

std::unique_ptr<lhwin::Headset> headset; //!< Stays, as a read may return late.

class Provider : public vr::IServerTrackedDeviceProvider
{
public:
	//! As soon as the DLL is loaded, as Sony's driver may start next.
	void
	prepare()
	{
		if (prepared) {
			return;
		}
		prepared = true;
		started_s = lhos::monotonic_s();
		// Hooked functions return through here even after SteamVR is done with us.
		HMODULE self;
		GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
		                   (LPCWSTR)(void *)&log_line, &self);

		dir = make_data_dir();
		DeleteFileW((fs::path(dir) / L"realign").c_str()); // From before.
		const fs::path logs = fs::path(dir) / L"psvr2-lhsync.log";
		std::error_code ignored;
		if (fs::file_size(logs, ignored) > (5u << 20) && !ignored) {
			fs::rename(logs, fs::path(dir) / L"psvr2-lhsync.old.log", ignored);
		}
		log_file = _wfopen(logs.c_str(), L"abN");
		log_line("---- psvr2-lhsync " LHSYNC_VERSION " loaded");

		headset = std::make_unique<lhwin::Headset>(
		    narrow(dir) + "\\state\\calibration.bin", log_line, [](double t, xrt_pose &pose) {
			    std::lock_guard<std::mutex> lock(work_mutex);
			    const auto &o = pose.orientation;
			    const auto &p = pose.position;
			    const Rigid own = {ToM3(Quat{o.w, o.x, o.y, o.z}), {p.x, p.y, p.z}};
			    space.push_own(t, Quat{o.w, o.x, o.y, o.z}, own.p);
			    if (!space.valid) {
				    return false;
			    }
			    // The headset's own space turns by degrees in half an hour, SteamVR's doesn't.
			    const Rigid at = space.now * own;
			    const Quat q = ToQuat(at.R);
			    pose = {{(float)q.x, (float)q.y, (float)q.z, (float)q.w},
			            {(float)at.p.x, (float)at.p.y, (float)at.p.z}};
			    static double next = 0;
			    if (space_file != nullptr && (t >= next || t < next - 1)) {
				    next = t + 0.5;
				    const Quat w = ToQuat(space.now.R);
				    const V3 v = space.now.p;
				    fprintf(space_file, "W %.6f %.6f %.6f %.6f %.6f %.5f %.5f %.5f\n", t, w.w, w.x, w.y, w.z, v.x,
				            v.y, v.z);
			    }
			    return true;
		    });
		start_sync(true);
		start_tap();
	}

	vr::EVRInitError
	Init(vr::IVRDriverContext *context) override
	{
		VR_INIT_SERVER_DRIVER_CONTEXT(context);
		have_steamvr = true;
		prepare();
		start_tap();
		log_line("steamvr: started us");

		vr::EVRSettingsError error = vr::VRSettingsError_None;
		const bool record = vr::VRSettings()->GetBool(SECTION, "record", &error);
		if (error == vr::VRSettingsError_None && !record) {
			start_sync(false);
		}
		// SteamVR otherwise only loads the headset's driver, so no lighthouse devices.
		if (!vr::VRSettings()->GetBool(vr::k_pch_SteamVR_Section, "activateMultipleDrivers", &error) ||
		    error != vr::VRSettingsError_None) {
			vr::VRSettings()->SetBool(vr::k_pch_SteamVR_Section, "activateMultipleDrivers", true, &error);
			log_line("steamvr: turned activateMultipleDrivers on, RESTART STEAMVR once for it to work");
			restart_needed = true;
		}

		if (!minhook) {
			minhook = MH_Initialize() == MH_OK;
			if (minhook) {
				hook_host(0, (void *)&lhsync_hook_0, lhsync_original_0);
				hook_host(1, (void *)&lhsync_hook_1, lhsync_original_1);
				hook_host(2, (void *)&lhsync_hook_2, lhsync_original_2);
			} else {
				log_line("steamvr: can't hook anything, devices won't be moved");
			}
		}
		moving = true;
		running = true;
		worker = std::thread([this] { work(); });
		return vr::VRInitError_None;
	}

	void
	Cleanup() override
	{
		log_line("steamvr: stops");
		running = false;
		if (worker.joinable()) {
			worker.join();
		}
		moving = false; // The hooks stay, and pass everything on as it is.
		lhwin::tap::stop();
		tapping = false;
		stop_sync();
		{
			std::lock_guard<std::mutex> lock(log_mutex);
			have_steamvr = false;
		}
		write_status("SteamVR is not running. This is how it was before it stopped:\r\n\r\n" + last_status);
		VR_CLEANUP_SERVER_DRIVER_CONTEXT();
	}

	const char *const *
	GetInterfaceVersions() override
	{
		return vr::k_InterfaceVersions;
	}

	void
	RunFrame() override
	{
		const double now = lhos::monotonic_s();
		if (now >= next_look) {
			next_look = now + 0.5;
			for (uint32_t i = 0; i < vr::k_unMaxTrackedDeviceCount; i++) {
				look_at(i);
			}
		}
	}

	bool
	ShouldBlockStandbyMode() override
	{
		return false;
	}
	void
	EnterStandby() override
	{}
	void
	LeaveStandby() override
	{}

private:
	bool prepared = false, minhook = false, tapping = false, restart_needed = false;
	std::wstring dir;
	std::atomic<bool> running{false};
	std::thread worker;
	double next_look = 0;
	std::string last_status; //!< The worker's, until it is joined.

	void
	start_tap()
	{
		if (!tapping) {
			tapping = true;
			lhwin::tap::start([](uint8_t endpoint, const uint8_t *data, size_t size,
			                     double t) { headset->packet(endpoint, data, size, t); },
			                  log_line);
		}
	}

	void
	remove_old_recordings()
	{
		for (const wchar_t *prefix : {L"recording-", L"steamvr-"}) {
			std::vector<fs::path> all;
			std::error_code ignored;
			for (const auto &entry : fs::directory_iterator(fs::path(dir) / L"recordings", ignored)) {
				if (entry.path().filename().wstring().rfind(prefix, 0) == 0) {
					all.push_back(entry.path());
				}
			}
			std::sort(all.begin(), all.end());
			for (size_t i = 0; i + RECORDINGS_KEPT - 1 < all.size(); i++) {
				fs::remove(all[i], ignored);
			}
		}
	}

	void
	start_sync(bool record)
	{
		stop_sync();
		const std::string state = narrow(dir) + "\\state", recordings = narrow(dir) + "\\recordings";
		psvr2_lighthouse_sync_params params = {};
		params.log_level = U_LOGGING_INFO;
		params.state_dir = state.c_str();
		params.steady_space = true;
		if (record) {
			remove_old_recordings();
			params.record_dir = recordings.c_str();
			params.record_max_bytes = RECORDING_BYTES;
		}
		psvr2_lighthouse_sync *ls = psvr2_lighthouse_sync_create(&params);
		{
			std::lock_guard<std::mutex> lock(work_mutex);
			sync_ls = ls;
			space = {};
			space_bytes = 0;
			if (record) {
				char name[64] = "";
				struct tm tm;
				if (lhos::local_time(time(nullptr), tm)) {
					strftime(name, sizeof(name), "\\steamvr-%Y%m%d-%H%M%S.txt", &tm);
				}
				space_file = lhos::open_for_writing(recordings + name);
			}
		}
		headset->set_sync(ls);
	}

	void
	stop_sync()
	{
		headset->set_sync(nullptr);
		psvr2_lighthouse_sync *ls = nullptr;
		{
			std::lock_guard<std::mutex> lock(work_mutex);
			std::swap(ls, sync_ls);
			if (space_file != nullptr) {
				fclose(space_file);
				space_file = nullptr;
			}
		}
		psvr2_lighthouse_sync_reference(&ls, nullptr);
		std::lock_guard<std::mutex> lock(shown_mutex);
		shown_valid = false;
	}

	static std::string
	property(vr::PropertyContainerHandle_t container, vr::ETrackedDeviceProperty which)
	{
		char text[256] = "";
		vr::ETrackedPropertyError error = vr::TrackedProp_Success;
		vr::VRProperties()->GetStringProperty(container, which, text, sizeof(text), &error);
		return error == vr::TrackedProp_Success ? text : "";
	}

	//! Finds out what a device is, a bit after it was added.
	void
	look_at(uint32_t i)
	{
		Device &d = devices[i];
		if (d.kind != UNKNOWN && d.kind != STATION) {
			return;
		}
		const auto container = vr::VRProperties()->TrackedDeviceToPropertyContainer(i);
		if (container == vr::k_ulInvalidPropertyContainer) {
			return;
		}
		if (d.kind == STATION) {
			// The mode of a 2.0 station is its channel, one of the first kind has a letter or openhouse's slot.
			const std::string label = property(container, vr::Prop_ModeLabel_String);
			const bool letter = label.size() == 1 && isalpha((unsigned char)label[0]);
			// Openhouse calls any station a 2.0 one until it has heard it for a while.
			const bool first_kind =
			    letter || property(container, vr::Prop_ModelNumber_String).rfind("HTC", 0) == 0;
			const int channel = first_kind ? 0 : atoi(label.c_str());
			std::lock_guard<std::mutex> lock(d.mutex);
			d.channel = channel >= 1 && channel <= 16 ? (uint32_t)channel : 0;
			d.letter = letter ? label[0] : 0;
			return;
		}
		const std::string system = property(container, vr::Prop_TrackingSystemName_String);
		if (system.empty()) {
			return;
		}
		vr::ETrackedPropertyError error = vr::TrackedProp_Success;
		const int32_t type = vr::VRProperties()->GetInt32Property(container, vr::Prop_DeviceClass_Int32, &error);
		d.serial = property(container, vr::Prop_SerialNumber_String);
		const std::string model = property(container, vr::Prop_ModelNumber_String);
		int kind = OTHER;
		if (type == vr::TrackedDeviceClass_HMD) {
			kind = system == "lighthouse" ? OTHER : HMD;
		} else if (system == "lighthouse") {
			kind = type == vr::TrackedDeviceClass_TrackingReference ? STATION : DEVICE;
		}
		d.kind = kind;
		// The headset's and controllers' serial numbers are nobody's business.
		log_line(format("device %u: %s, %s%s%s, %s", i, system.c_str(), model.c_str(), kind == STATION ? " " : "",
		                kind == STATION ? d.serial.c_str() : "",
		                kind == HMD       ? "the headset"
		                : kind == STATION ? "a base station"
		                : kind == DEVICE  ? "will be moved"
		                                  : "left alone"));
	}

	void
	write_status(const std::string &text)
	{
		const fs::path path = fs::path(dir) / L"status.txt", tmp = fs::path(dir) / L"status.tmp";
		if (FILE *f = _wfopen(tmp.c_str(), L"wbN")) {
			fwrite(text.data(), 1, text.size(), f);
			fclose(f);
			MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
		}
	}

	void
	work()
	{
		double next_status = 0, next_stations = 0, next_log = 0, tapped_s = -1;
		int jumps = 0;
		bool was_aligned = false, was_space = false;
		const double from = lhos::monotonic_s();
		while (running) {
			const double now = lhos::monotonic_s();

			// Where lighthouse devices are to be shown. The sync gets its head poses in SteamVR's space.
			xrt_pose found;
			const bool aligned = psvr2_lighthouse_sync_get_alignment(sync_ls, &found);
			lhwin::Space s;
			{
				std::lock_guard<std::mutex> lock(work_mutex);
				s.valid = space.valid;
				s.W = space.W;
				s.C = space.C;
				s.error_m = space.error_m;
				s.error_deg = space.error_deg;
				s.jumps = space.jumps;
				s.used = space.used;
			}
			Rigid x;
			if (aligned && s.valid) {
				const auto &o = found.orientation;
				x = {ToM3(Quat{o.w, o.x, o.y, o.z}), {found.position.x, found.position.y, found.position.z}};
				const Quat q = ToQuat(x.R);
				std::lock_guard<std::mutex> lock(shown_mutex);
				shown_q = {q.w, q.x, q.y, q.z};
				shown_p = x.p;
				shown_valid = true;
			}
			if (s.valid != was_space) {
				was_space = s.valid;
				log_line(format("space: found how SteamVR sees the headset, left over %.1f mm %.2f deg", s.error_m * 1000,
				                s.error_deg));
			}
			if (s.jumps != jumps) {
				jumps = s.jumps;
				log_line("space: SteamVR's space moved, following");
			}
			if (aligned != was_aligned) {
				was_aligned = aligned;
				log_line(aligned ? "aligned with the base stations" : "lost the alignment");
			}

			if (now >= next_stations) {
				next_stations = now + 0.5;
				for (Device &d : devices) {
					if (d.kind == STATION) {
						std::lock_guard<std::mutex> lock(d.mutex);
						if (d.have_pose) {
							psvr2_lighthouse_sync_set_station(sync_ls, d.serial.c_str(), &d.pose, d.channel);
							psvr2_lighthouse_sync_set_station_letter(sync_ls, d.serial.c_str(), d.letter);
						}
					}
				}
			}

			const lhwin::Headset::Status h = headset->status();
			const auto &ld = h.endpoint[lhwin::Headset::LED_DETECTOR & 0x0f];
			if (tapped_s < 0 && h.endpoint[lhwin::Headset::STATUS & 0x0f].reads > 0) {
				tapped_s = now;
			}
			if (!h.calibration && tapped_s > 0 && now - tapped_s > KEPT_CALIBRATION_AFTER_S) {
				headset->use_kept_calibration();
				tapped_s = 1e18; // Once.
			}

			if (now >= next_status) {
				next_status = now + 1;
				// The status window's button. Devices stay where they are until there is something new.
				if (DeleteFileW((fs::path(dir) / L"realign").c_str())) {
					log_line("asked to line up again");
					psvr2_lighthouse_sync_start_over(sync_ls);
				}
				last_status = describe(h, s, aligned, now);
				write_status(last_status);
			}
			if (now >= next_log) {
				next_log = now + (now - from < 120 ? 10 : 60);
				log_line(format("usb: status %llu, slam %llu, leds %llu (%llu to %llu bytes, starts %02x%02x), "
				                "calibration %s, clock %s, bad %llu/%llu/%llu, unfinished %d",
				                n(h.endpoint[8].reads), n(h.endpoint[3].reads), n(ld.reads),
				                n(ld.reads > 0 ? ld.smallest : 0), n(ld.biggest), ld.start[0], ld.start[1],
				                h.calibration ? (h.calibration_kept ? "kept" : "yes") : "NO", h.clock ? "yes" : "NO",
				                n(h.endpoint[8].bad), n(h.endpoint[3].bad), n(ld.bad), lhwin::tap::unfinished()));
				std::string others = "usb: all";
				for (int i = 0; i < 16; i++) {
					const auto &e = h.endpoint[i];
					if (e.reads > 0) {
						others += format("  %02x:%llu/%llukB", 0x80 | i, n(e.reads), n(e.bytes / 1000));
					}
				}
				log_line(others);
				log_line(format("state: head poses %llu, light frames %llu, spots %llu, SteamVR head poses %llu, "
				                "moved %llu, aligned %d",
				                n(h.poses), n(h.frames), n(h.spots), n(hmd_poses), n(moved_poses), aligned));
				if (s.valid) {
					const Quat q = ToQuat(s.W.R), c = ToQuat(s.C.R);
					log_line(format("space: left over %.1f mm %.2f deg of %llu, jumps %d, W %.4f %.4f %.4f %.4f  %.3f "
					                "%.3f %.3f, C %.4f %.4f %.4f %.4f  %.3f %.3f %.3f",
					                s.error_m * 1000, s.error_deg, n(s.used), s.jumps, q.w, q.x, q.y, q.z, s.W.p.x,
					                s.W.p.y, s.W.p.z, c.w, c.x, c.y, c.z, s.C.p.x, s.C.p.y, s.C.p.z));
				}
				if (aligned && s.valid) {
					const Quat q = ToQuat(x.R);
					std::lock_guard<std::mutex> lock(work_mutex);
					if (space_file != nullptr) {
						fprintf(space_file, "X %.3f %.6f %.6f %.6f %.6f %.5f %.5f %.5f\n", now, q.w, q.x, q.y, q.z,
						        x.p.x, x.p.y, x.p.z);
						fflush(space_file);
					}
				}
			}
			Sleep(10);
		}
	}

	static unsigned long long
	n(uint64_t v)
	{
		return v;
	}

	//! What the status window shows. It looks for these words, see scripts/status.ps1.
	std::string
	describe(const lhwin::Headset::Status &h, const lhwin::Space &s, bool aligned, double now) const
	{
		int stations = 0, others = 0;
		for (Device &d : devices) {
			if (d.kind == STATION) {
				std::lock_guard<std::mutex> lock(d.mutex);
				stations += d.have_pose;
			}
			others += d.kind == DEVICE;
		}
		const auto fresh = [&](uint8_t e) {
			const auto &x = h.endpoint[e & 0x0f];
			return x.reads > 0 && now - x.last_s < 3;
		};
		std::string out = "psvr2-lhsync " LHSYNC_VERSION "\r\n\r\n";
		const auto line = [&](bool ok, const std::string &text) { out += (ok ? "[ok]   " : "[..]   ") + text + "\r\n"; };
		if (restart_needed) {
			out += "[!!]   Close SteamVR and start it again once, a setting was changed\r\n";
		}
		const std::string source = lhwin::tap::source();
		line(!source.empty(), "Sony's driver found" + (source.empty() ? "" : ": " + source));
		line(fresh(lhwin::Headset::STATUS) && h.clock, "Headset sends its motion");
		line(fresh(lhwin::Headset::SLAM) && h.poses > 0, "Headset tracks itself");
		line(fresh(lhwin::Headset::LED_DETECTOR) && h.frames > 0, "Headset's cameras report lights");
		line(h.calibration, "Camera calibration known");
		line(s.valid, "SteamVR's space understood (move your head about, slowly)");
		line(stations >= 2, format("Base stations: %d (2 or more needed)", stations));
		line(others > 0, format("Lighthouse controllers and trackers: %d", others));
		line(aligned && s.valid, aligned && s.valid ? "ALIGNED" : "Aligned (look around the room, at every base station)");
		return out;
	}
};

Provider provider;

} // namespace

//! What the sync logs goes into the same file.
extern "C" void
u_log(const char *, int, const char *, enum u_logging_level, const char *f, ...)
{
	char text[2048];
	va_list args;
	va_start(args, f);
	vsnprintf(text, sizeof(text), f, args);
	va_end(args);
	log_line(text);
}

extern "C" __declspec(dllexport) void *
HmdDriverFactory(const char *name, int *result)
{
	if (strcmp(name, vr::IServerTrackedDeviceProvider_Version) == 0) {
		provider.prepare();
		return &provider;
	}
	if (result != nullptr) {
		*result = vr::VRInitError_Init_InterfaceNotFound;
	}
	return nullptr;
}
