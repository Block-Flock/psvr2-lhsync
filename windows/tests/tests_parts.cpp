// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
#include "catch_amalgamated.hpp"

#include "headset.hpp"
#include "packets.hpp"
#include "pose_hook.hpp"
#include "space.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

using lhwin::Headset;
using lhwin::Rigid;
using lhwin::Space;

namespace {

M3
turn(double yaw, double pitch, double roll)
{
	return Ry(yaw / kDeg) * Tilt(pitch / kDeg, 0) * Tilt(0, roll / kDeg);
}

Rigid
head(double t)
{
	return {turn(70 * std::sin(t * .37) + 30 * std::sin(t * .23), 18 * std::sin(t * .29), 6 * std::sin(t * .41)),
	        {.35 * std::sin(t * .21), 1.65 + .05 * std::sin(t * .5), .35 * std::sin(t * .17)}};
}

//! How far a hand would be off, around where the head is.
double
off(const Space &s, const Rigid &W, const Rigid &at)
{
	double worst = 0;
	for (V3 d : {V3{0.6, -0.3, 0}, V3{-0.6, -0.3, 0}, V3{0, -1.5, 0.3}, V3{0, 0, -0.7}}) {
		worst = std::max(worst, norm(s.W.R * (at.p + d) + s.W.p - (W.R * (at.p + d) + W.p)));
	}
	return worst;
}

struct Feed
{
	Space space;
	std::mt19937 rng{5};
	double t = 100, late = 0.012, lag = 0;

	void
	run(double seconds, const Rigid &W, const Rigid &C, const std::function<Rigid(double)> &motion = head)
	{
		std::normal_distribution<double> noise(0, 1);
		const double end = t + seconds;
		for (int i = 0; t < end; t += 1 / 120., i++) {
			Rigid own = motion(t);
			own.p += V3{noise(rng), noise(rng), noise(rng)} * 0.0007;
			space.push_own(t, ToQuat(own.R), own.p);
			for (int j = 0; j < 4; j++) { // Reported more often, and before the headset's own arrives.
				const double at = t + late + j / 480.;
				const Rigid r = W * motion(at - lag) * C;
				space.push_reported(at, ToQuat(r.R), r.p);
			}
		}
	}
};

} // namespace

TEST_CASE("SteamVR's space is found from the head's poses")
{
	const Rigid W = {turn(123, 0, 0), {1.2, -0.4, 0.8}};
	const Rigid C = {turn(0.4, -1.4, 0.5), {0.01, 0.02, -0.09}};
	Feed f;
	SECTION("as is") {}
	SECTION("with poses that are 8 ms late")
	{
		f.lag = 0.008;
	}
	f.run(10, W, C);
	REQUIRE(f.space.valid);
	CAPTURE(off(f.space, W, head(f.t)), f.space.error_m, f.space.error_deg);
	CHECK(off(f.space, W, head(f.t)) < 0.05);
	f.run(50, W, C);
	CAPTURE(off(f.space, W, head(f.t)));
	CHECK(off(f.space, W, head(f.t)) < 0.01);

	// The play area is set anew.
	const Rigid other = {turn(-40, 0, 0), {-0.3, 0.1, 2}};
	f.run(1.5, other, C);
	CHECK(f.space.jumps == 1);
	CHECK(off(f.space, other, head(f.t)) < 0.05);
	f.run(40, other, C);
	CHECK(off(f.space, other, head(f.t)) < 0.01);
	CHECK(f.space.jumps == 1);
}

TEST_CASE("SteamVR's space is followed while the headset's own turns")
{
	const Rigid C = {turn(0.4, -1.4, 0.5), {0.01, 0.02, -0.09}};
	const Rigid W = {turn(123, 0, 0), {1.2, -0.4, 0.8}};
	Feed f;
	f.run(60, W, C);
	double worst_now = 0, worst_mean = 0;
	for (int i = 0; i < 600; i++) { // Three degrees a minute.
		const Rigid w = W * Rigid{turn(-i * 0.005, 0, 0), {}};
		f.run(0.1, w, C);
		Space s = f.space;
		if (i > 300) {
			worst_mean = std::max(worst_mean, off(s, w, head(f.t)));
			s.W = s.now;
			worst_now = std::max(worst_now, off(s, w, head(f.t)));
		}
	}
	CAPTURE(worst_now, worst_mean);
	CHECK(f.space.jumps == 0);
	CHECK(worst_now < 0.012);
	CHECK(worst_now < worst_mean / 1.5);
}

TEST_CASE("SteamVR's space is not guessed from nonsense")
{
	Feed f;
	std::mt19937 rng(3);
	std::uniform_real_distribution<double> any(-1, 1);
	f.run(20, {}, {}, [&](double) {
		return Rigid{turn(180 * any(rng), 40 * any(rng), 0), {any(rng), any(rng), any(rng)}};
	});
	CHECK_FALSE(f.space.valid);
}

// What SteamVR has one piece of code for: pose updates, and button presses with a handle of 64 bits.
#if defined(__x86_64__)
#define MS __attribute__((ms_abi, used))
extern "C" {
static struct
{
	int poses, buttons;
	uint64_t handle, value;
	double time;
} hook_got;
MS void
test_hook_pose(void *, uint32_t id, const void *, uint32_t size)
{
	hook_got.poses += id == 5 && size == LHWIN_POSE_SIZE;
}
MS int
test_hook_button(void *self, uint64_t handle, uint64_t value, double time)
{
	hook_got.buttons += self == &hook_got;
	hook_got.handle = handle;
	hook_got.value = value;
	hook_got.time = time;
	return 1234;
}
__attribute__((used)) void *test_hook_original = (void *)&test_hook_button;
}
typedef int(__attribute__((ms_abi)) HookButton)(void *, uint64_t, uint64_t, double);
typedef int(__attribute__((ms_abi)) HookAny)(void *, uint64_t, uint64_t, uint64_t);
LHWIN_POSE_HOOK(test_hook, test_hook_pose, test_hook_original);

TEST_CASE("Only poses are taken by the hook")
{
	hook_got = {};
	void *volatile hook = (void *)&test_hook; // Else the compiler calls it as what it is declared as.
	const auto button = (HookButton *)hook;
	CHECK(button(&hook_got, 0x1200000004, 1, 0.25) == 1234);
	CHECK(hook_got.handle == 0x1200000004);
	CHECK(hook_got.value == 1);
	CHECK(hook_got.time == 0.25);

	const auto any = (HookAny *)hook;
	any(&hook_got, 0x1200000004, 0x7fff00000000, LHWIN_POSE_SIZE); // Leftovers of a pose.
	any(&hook_got, 5, 1, LHWIN_POSE_SIZE);
	any(&hook_got, 5, 0x7fff00000000, 1);
	CHECK(hook_got.buttons == 4);
	CHECK(hook_got.poses == 0);

	any(&hook_got, 5, 0x7fff00000000, LHWIN_POSE_SIZE);
	CHECK(hook_got.poses == 1);
	CHECK(hook_got.buttons == 4);
}
#endif

TEST_CASE("The headset's packets are understood")
{
	const auto dir = std::filesystem::temp_directory_path() / ("lhsync-parts-" + std::to_string(std::random_device{}()));
	std::filesystem::create_directories(dir);
	const std::string kept = (dir / "calibration.bin").string(), state = dir.string();
	psvr2_lighthouse_sync_params params = {};
	params.log_level = U_LOGGING_ERROR;
	params.state_dir = state.c_str();
	params.manual = true;
	psvr2_lighthouse_sync *ls = psvr2_lighthouse_sync_create(&params);

	double last_host = 0;
	int heads = 0;
	double worst_m = 0, worst_deg = 0, worst_s = 0;
	double t = 0;
	constexpr double HOST_AHEAD = 5000;
	Headset h(kept, [](const std::string &) {}, [&](double host, xrt_pose &p) {
		const Rigid real = head(t);
		const auto &o = p.orientation;
		worst_deg = std::max(worst_deg, RotDeg(ToM3(Quat{o.w, o.x, o.y, o.z}) * T(real.R)));
		worst_m = std::max(worst_m, norm(V3{p.position.x, p.position.y, p.position.z} - real.p));
		worst_s = std::max(worst_s, std::fabs(host - (t + HOST_AHEAD)));
		CHECK(host > last_host);
		last_host = host;
		heads++;
		return true;
	});
	h.set_sync(ls);

	// Starts a second before the headset's clock overflows.
	const auto vts = [](double at) { return (uint32_t)(0xffffffffu - 1000000u + (uint64_t)(at * 1e6)); };
	packets::Bytes ld(36944, 0);
	ld[0] = 'L';
	ld[1] = 'D';
	ld[0x40] = 3;
	for (int i = 0; i < 3000; i++) {
		t = i * 0.001;
		const packets::Bytes s = packets::status(vts(t));
		h.packet(Headset::STATUS, s.data(), s.size(), t + HOST_AHEAD);
		if (i % 8 == 0) {
			const Rigid r = head(t);
			const packets::Bytes p = packets::slam(vts(t), ToQuat(r.R), r.p);
			h.packet(Headset::SLAM, p.data(), p.size(), t + HOST_AHEAD);
		}
		if (i % 17 == 0) {
			packets::put<uint32_t>(ld, 8, vts(t));
			if (i % 2 == 0) {
				h.packet(Headset::LED_DETECTOR, ld.data(), ld.size(), t);
			} else { // In pieces.
				h.packet(Headset::LED_DETECTOR, ld.data(), 16384, t);
				h.packet(Headset::LED_DETECTOR, ld.data() + 16384, ld.size() - 16384, t);
			}
		}
	}
	const Headset::Status got = h.status();
	CHECK(got.clock);
	CHECK(heads > 340);
	CHECK(got.poses == (uint64_t)heads);
	CHECK(got.frames > 165);
	CHECK(got.spots == 3 * got.frames);
	CHECK(worst_m < 1e-5);
	CHECK(worst_deg < 1e-3);
	CHECK(worst_s < 0.001);
	CHECK(got.endpoint[3].bad + got.endpoint[8].bad + got.endpoint[9].bad == 0);

	// Rubbish is refused.
	std::mt19937 rng(1);
	for (int i = 0; i < 2000; i++) {
		packets::Bytes junk(rng() % 3000 + 1);
		for (uint8_t &b : junk) {
			b = (uint8_t)rng();
		}
		if (i % 2 == 0 && junk.size() > 1) {
			const char *starts[] = {"SL", "LD", "VD"};
			memcpy(junk.data(), starts[i / 2 % 3], 2);
		}
		for (uint8_t e : {Headset::SLAM, Headset::STATUS, Headset::LED_DETECTOR, Headset::CALIBRATION}) {
			h.packet(e, junk.data(), junk.size(), t);
		}
	}
	CHECK_FALSE(h.status().calibration);

	h.set_sync(nullptr);
	psvr2_lighthouse_sync_reference(&ls, nullptr);
	std::filesystem::remove_all(dir);
}

// REPLAY=recording.txt windows-parts-tests "[replay]", takes the head's movement from a real recording.
TEST_CASE("SteamVR's space with a real head", "[.][replay]")
{
	REQUIRE(getenv("REPLAY") != nullptr);
	const Rigid W = {turn(123, 0, 0), {1.2, -0.4, 0.8}};
	const Rigid C = {turn(0.4, -1.4, 0.5), {0.01, 0.02, -0.09}};
	Space s;
	std::ifstream in(getenv("REPLAY"));
	std::string line;
	double first = -1, valid_at = -1, next = 0;
	while (std::getline(in, line)) {
		if (line.rfind("P ", 0) != 0) {
			continue;
		}
		std::istringstream v(line.substr(2));
		int64_t ns;
		Quat q;
		V3 p;
		v >> ns >> q.w >> q.x >> q.y >> q.z >> p.x >> p.y >> p.z;
		const double t = (double)ns * 1e-9;
		first = first < 0 ? t : first;
		const Rigid own = {ToM3(q), p}, r = W * own * C;
		s.push_reported(t, ToQuat(r.R), r.p);
		s.push_own(t, q, p);
		if (s.valid && valid_at < 0) {
			valid_at = t;
			printf("valid after %.1f s, off %.1f mm\n", t - first, 1000 * off(s, W, own));
		}
		if (s.valid && t >= next) {
			next = t + 20;
			printf("%.0f s: off %.1f mm, left %.1f mm %.2f deg, jumps %d\n", t - first, 1000 * off(s, W, own),
			       1000 * s.error_m, s.error_deg, s.jumps);
		}
	}
}
