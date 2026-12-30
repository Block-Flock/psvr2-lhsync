// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
/*!
 * @file
 * @brief  Finds how SteamVR's space sits to the one the headset tracks itself in.
 *
 * Sony's driver turns and moves the headset's own poses before SteamVR gets them (the play area, the point between
 * the eyes). How isn't documented and could change, so it is measured: for every pose, reported = W * own * C with
 * the same W and C. W is what lighthouse devices need.
 */
#pragma once

#include "mathx.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>

namespace lhwin {

struct Rigid
{
	M3 R;
	V3 p;

	Rigid
	operator*(const Rigid &o) const
	{
		return {R * o.R, R * o.p + p};
	}
};

class Space
{
public:
	bool valid = false;
	Rigid W, C;            //!< Best known, moved gently.
	/*!
	 * W as it is right now. The space the headset tracks itself in turns slowly, some degrees in half an hour, and
	 * Sony's driver makes up for it all the time. W is the mean of many seconds and lags behind that.
	 */
	Rigid now;
	double error_m = 0;    //!< Median of what's left.
	double error_deg = 0;
	int jumps = 0;
	size_t used = 0;

	//! The headset's own pose, in order of time.
	void
	push_own(double t, const Quat &q, V3 p)
	{
		if (!own.empty() && t <= own.back().t) {
			if (t < own.back().t - 1) {
				own.clear();
			}
			return;
		}
		own.push_back({t, q, p});
		while (own.size() > 400) {
			own.pop_front();
		}
		take();
	}

	//! What SteamVR was told, for the time it is of.
	void
	push_reported(double t, const Quat &q, V3 p)
	{
		if (!waiting.empty() && t < waiting.back().t + 0.02 && t > waiting.back().t - 1) {
			return; // More than enough.
		}
		waiting.push_back({t, q, p});
		while (waiting.size() > 100) {
			waiting.pop_front();
		}
		take();
	}

private:
	struct Timed
	{
		double t;
		Quat q;
		V3 p;
	};
	struct Pair
	{
		Rigid own, reported;
	};

	static constexpr size_t MOST = 240, LEAST = 25;

	std::deque<Timed> own, waiting;
	std::deque<Pair> pairs;
	std::vector<Pair> odd; //!< In a row, that don't fit.
	double last_t = -1e18, next_solve = -1e18, last_now = -1e18;

	static constexpr double FOLLOW_S = 1.0;

	void
	follow(const Pair &p, double t)
	{
		const double dt = t - last_now;
		last_now = t;
		if (dt <= 0) {
			return;
		}
		Rigid w;
		w.R = p.reported.R * T(p.own.R * C.R);
		w.p = p.reported.p - w.R * (p.own.R * C.p + p.own.p);
		// About the head, where it was measured.
		const double part = 1 - std::exp(-std::min(dt, 0.2) / FOLLOW_S);
		const V3 head = p.own.p, was = now.R * head + now.p, to = w.R * head + w.p;
		now.R = ToM3(Slerp(ToQuat(now.R), ToQuat(w.R), part));
		now.p = was + (to - was) * part - now.R * head;
	}

	static M3
	mean(const std::vector<M3> &all)
	{
		// Close to each other, so averaging quaternions is good enough.
		const Quat first = ToQuat(all[0]);
		double w = 0, x = 0, y = 0, z = 0;
		for (const M3 &R : all) {
			const Quat q = ToQuat(R);
			const double s = q.w * first.w + q.x * first.x + q.y * first.y + q.z * first.z < 0 ? -1 : 1;
			w += s * q.w;
			x += s * q.x;
			y += s * q.y;
			z += s * q.z;
		}
		const double n = std::sqrt(w * w + x * x + y * y + z * z);
		return n > 0 ? ToM3(Quat{w / n, x / n, y / n, z / n}) : all[0];
	}

	void
	miss(const Pair &p, const Rigid &w, const Rigid &c, double &m, double &deg) const
	{
		const Rigid guess = w * p.own * c;
		m = norm(guess.p - p.reported.p);
		deg = RotDeg(guess.R * T(p.reported.R));
	}

	void
	take()
	{
		while (!waiting.empty() && own.size() >= 2 && waiting.front().t <= own.back().t) {
			const Timed w = waiting.front();
			waiting.pop_front();
			size_t i = own.size() - 1;
			while (i > 0 && own[i - 1].t > w.t) {
				i--;
			}
			if (i == 0) {
				continue;
			}
			const Timed &a = own[i - 1], &b = own[i];
			const double dt = b.t - a.t;
			// Fast ones say more about the timing than about the space.
			if (dt <= 0 || dt > 0.06 || norm(b.p - a.p) / dt > 0.35 || QuatDeg(a.q, b.q) / dt > 40) {
				continue;
			}
			const double s = (w.t - a.t) / dt;
			Pair p;
			p.own = {ToM3(Slerp(a.q, b.q, s)), a.p + (b.p - a.p) * s};
			p.reported = {ToM3(w.q), w.p};
			add(p, w.t);
		}
	}

	void
	add(const Pair &p, double t)
	{
		if (valid) {
			double m, deg;
			miss(p, W, C, m, deg);
			if (m > 0.06 + 3 * error_m || deg > 3 + 3 * error_deg) {
				odd.push_back(p);
				if (odd.size() < 8) {
					return;
				}
				// The play area was set anew, or the headset found itself somewhere else.
				pairs.assign(odd.begin(), odd.end());
				odd.clear();
				jumps++;
				// How the head sits in the headset didn't change, so one pair is enough to go on.
				W.R = p.reported.R * T(p.own.R * C.R);
				W.p = p.reported.p - W.R * (p.own.R * C.p + p.own.p);
				now = W;
				last_t = t;
				return;
			}
			odd.clear();
			follow(p, t);
		}
		if (t - last_t < 0.1 && t > last_t) {
			return;
		}
		last_t = t;
		pairs.push_back(p);
		while (pairs.size() > MOST) {
			pairs.pop_front();
		}
		if (pairs.size() >= LEAST && (t >= next_solve || t < next_solve - 5)) {
			next_solve = t + 0.5;
			solve();
		}
	}

	void
	solve()
	{
		Rigid w, c = C;
		std::vector<M3> all(pairs.size());
		for (int round = 0; round < 6; round++) {
			for (size_t i = 0; i < pairs.size(); i++) {
				all[i] = pairs[i].reported.R * T(pairs[i].own.R * c.R);
			}
			w.R = mean(all);
			for (size_t i = 0; i < pairs.size(); i++) {
				all[i] = T(w.R * pairs[i].own.R) * pairs[i].reported.R;
			}
			c.R = mean(all);
		}

		// Reported position = W.R * own + W.p + (W.R * own turn) * C.p, linear in W.p and C.p. C.p stays near what it
		// was as long as nothing was turned enough to tell it from W.p.
		double A[6][7] = {};
		const double keep = 0.01 * (double)pairs.size();
		for (int j = 0; j < 3; j++) {
			A[3 + j][3 + j] = keep;
			A[3 + j][6] = keep * C.p[j];
		}
		for (const Pair &p : pairs) {
			const M3 H = w.R * p.own.R;
			const V3 r = p.reported.p - w.R * p.own.p;
			for (int row = 0; row < 3; row++) {
				double g[6] = {row == 0 ? 1. : 0., row == 1 ? 1. : 0., row == 2 ? 1. : 0., H.m[row][0], H.m[row][1],
				               H.m[row][2]};
				for (int a = 0; a < 6; a++) {
					for (int b = 0; b < 6; b++) {
						A[a][b] += g[a] * g[b];
					}
					A[a][6] += g[a] * r[row];
				}
			}
		}
		for (int i = 0; i < 6; i++) {
			int best = i;
			for (int j = i + 1; j < 6; j++) {
				if (std::fabs(A[j][i]) > std::fabs(A[best][i])) {
					best = j;
				}
			}
			std::swap(A[i], A[best]);
			if (std::fabs(A[i][i]) < 1e-9) {
				return;
			}
			for (int j = 0; j < 6; j++) {
				if (j != i) {
					const double k = A[j][i] / A[i][i];
					for (int l = i; l < 7; l++) {
						A[j][l] -= k * A[i][l];
					}
				}
			}
		}
		w.p = {A[0][6] / A[0][0], A[1][6] / A[1][1], A[2][6] / A[2][2]};
		c.p = {A[3][6] / A[3][3], A[4][6] / A[4][4], A[5][6] / A[5][5]};

		std::vector<double> ms, degs;
		for (const Pair &p : pairs) {
			double m, deg;
			miss(p, w, c, m, deg);
			ms.push_back(m);
			degs.push_back(deg);
		}
		std::nth_element(ms.begin(), ms.begin() + (std::ptrdiff_t)ms.size() / 2, ms.end());
		std::nth_element(degs.begin(), degs.begin() + (std::ptrdiff_t)degs.size() / 2, degs.end());
		error_m = ms[ms.size() / 2];
		error_deg = degs[degs.size() / 2];
		used = pairs.size();
		if (!std::isfinite(error_m + error_deg + norm(w.p) + norm(c.p))) {
			return;
		}
		if (error_m > 0.03 || error_deg > 2) {
			return; // Doesn't hold together, the last good one is better.
		}
		if (!valid) {
			W = now = w;
			C = c;
			valid = true;
			return;
		}
		// Part of the way, about the head, so that hands don't jump.
		const V3 head = pairs.back().own.p;
		const V3 was = W.R * head + W.p, to = w.R * head + w.p;
		W.R = ToM3(Slerp(ToQuat(W.R), ToQuat(w.R), 0.15));
		W.p = was + (to - was) * 0.15 - W.R * head;
		C.R = ToM3(Slerp(ToQuat(C.R), ToQuat(c.R), 0.15));
		C.p = C.p + (c.p - C.p) * 0.15;
	}
};

} // namespace lhwin
