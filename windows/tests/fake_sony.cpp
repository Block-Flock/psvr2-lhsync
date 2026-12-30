// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
/*!
 * @file
 * @brief  Stands in for Sony's driver: reads the headset the way that does, or the way PSVR2 Toolkit makes it. It has
 *         nothing of either in it.
 */
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace {
std::atomic<bool> stopping;
std::atomic<long long> received;
std::vector<std::thread> threads;
constexpr int ENDPOINTS[] = {0x83, 0x88, 0x89, 0x8b};
constexpr size_t BUFFER = 0x40000;
} // namespace

#ifdef FAKE_LIBUSB
struct Transfer
{
	void *dev_handle;
	uint8_t flags;
	unsigned char endpoint, type;
	unsigned int timeout;
	int status, length, actual_length;
	void(WINAPI *callback)(Transfer *);
	void *user_data;
	unsigned char *buffer;
};
extern "C" __declspec(dllimport) int WINAPI
libusb_submit_transfer(Transfer *t);

struct State
{
	std::mutex mutex;
	std::condition_variable cv;
	bool done = false;
	int status = 0, got = 0;
};

static void WINAPI
done(Transfer *t)
{
	State *s = (State *)t->user_data;
	{
		std::lock_guard<std::mutex> lock(s->mutex);
		s->done = true;
		s->status = t->status;
		s->got = t->actual_length;
		s->cv.notify_all();
	}
	delete t; // Toolkit frees it in here, too.
}

static void
read(int endpoint)
{
	std::vector<unsigned char> buffer(BUFFER);
	unsigned char setup[12] = {0x42, 0x09, 0x0b, 0, 0, 0, 4, 0, 1, 2, 3, 4};
	State control;
	libusb_submit_transfer(new Transfer{nullptr, 0, 0x8f, 0, 0, 0, 12, 0, done, &control, setup});
	while (!stopping) {
		State s;
		libusb_submit_transfer(
		    new Transfer{nullptr, 0, (unsigned char)endpoint, 2, 0, 0, (int)BUFFER, 0, done, &s, buffer.data()});
		std::unique_lock<std::mutex> lock(s.mutex);
		s.cv.wait(lock, [&] { return s.done; });
		if (s.status != 0) {
			break;
		}
		received += s.got;
	}
	std::unique_lock<std::mutex> lock(control.mutex);
	control.cv.wait(lock, [&] { return control.done; });
}
#else
extern "C" __declspec(dllimport) BOOL WINAPI
WinUsb_ReadPipe(void *, UCHAR, PUCHAR, ULONG, PULONG, LPOVERLAPPED);
extern "C" __declspec(dllimport) BOOL WINAPI
WinUsb_ControlTransfer(void *, ULONGLONG, PUCHAR, ULONG, PULONG, LPOVERLAPPED);

static void
read(int endpoint)
{
	std::vector<unsigned char> buffer(BUFFER);
	unsigned char data[4] = {1, 2, 3, 4};
	ULONG got = 0;
	WinUsb_ControlTransfer(nullptr, 0x00040000000b0942ull, data, 4, &got, nullptr);
	const HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	while (!stopping) {
		BOOL ok;
		if (endpoint == 0x83 || endpoint == 0x8b) {
			ok = WinUsb_ReadPipe(nullptr, (UCHAR)endpoint, buffer.data(), BUFFER, &got, nullptr);
		} else {
			OVERLAPPED ov = {};
			ov.hEvent = event;
			ok = WinUsb_ReadPipe(nullptr, (UCHAR)endpoint, buffer.data(), BUFFER, nullptr, &ov);
			if (!ok && GetLastError() == ERROR_IO_PENDING) {
				if (endpoint == 0x88) {
					ok = GetOverlappedResult(event, &ov, &got, TRUE);
				} else {
					while (!(ok = GetOverlappedResultEx(event, &ov, &got, 5, FALSE)) &&
					       (GetLastError() == WAIT_TIMEOUT || GetLastError() == ERROR_IO_INCOMPLETE)) {
					}
				}
			}
		}
		if (!ok) {
			break;
		}
		received += got;
	}
	CloseHandle(event);
}
#endif

extern "C" __declspec(dllexport) void
fake_start()
{
	for (int e : ENDPOINTS) {
		threads.emplace_back(read, e);
	}
}

extern "C" __declspec(dllexport) long long
fake_stop()
{
	stopping = true;
	for (std::thread &t : threads) {
		t.join();
	}
	threads.clear();
	return received;
}
