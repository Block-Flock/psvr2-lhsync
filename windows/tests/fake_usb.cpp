// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
/*!
 * @file
 * @brief  Stands in for winusb.dll or libusb-1.0.dll. What fake_feed gets is what a read of that endpoint returns.
 */
#include <windows.h>

#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace {
std::mutex mutex;
std::condition_variable changed;
std::map<int, std::deque<std::vector<unsigned char>>> queues;
bool closed;

//! Waits for a packet, -1 if there won't be any.
int
take(int endpoint, unsigned char *to, size_t size)
{
	std::unique_lock<std::mutex> lock(mutex);
	auto &q = queues[endpoint];
	changed.wait(lock, [&] { return closed || !q.empty(); });
	if (q.empty()) {
		return -1;
	}
	const size_t n = std::min(size, q.front().size());
	memcpy(to, q.front().data(), n);
	q.pop_front();
	return (int)n;
}
} // namespace

extern "C" __declspec(dllexport) void
fake_feed(int endpoint, const unsigned char *data, size_t size)
{
	std::lock_guard<std::mutex> lock(mutex);
	queues[endpoint].emplace_back(data, data + size);
	changed.notify_all();
}

extern "C" __declspec(dllexport) void
fake_close()
{
	std::lock_guard<std::mutex> lock(mutex);
	closed = true;
	changed.notify_all();
}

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
extern "C" __declspec(dllexport) int WINAPI
libusb_submit_transfer(Transfer *t)
{
	std::thread([t] {
		const int n = take(t->endpoint, t->buffer, (size_t)t->length);
		t->status = n < 0 ? 3 : 0;
		t->actual_length = n < 0 ? 0 : n;
		t->callback(t);
	}).detach();
	return 0;
}
#else
extern "C" __declspec(dllexport) BOOL WINAPI
WinUsb_ReadPipe(void *, UCHAR pipe, PUCHAR buffer, ULONG size, PULONG transferred, LPOVERLAPPED ov)
{
	if (ov == nullptr) {
		const int n = take(pipe, buffer, size);
		*transferred = n < 0 ? 0 : (ULONG)n;
		SetLastError(n < 0 ? ERROR_OPERATION_ABORTED : 0);
		return n >= 0;
	}
	// GetOverlappedResult waits for the event and then looks into the structure, as for a real one.
	ov->Internal = 0x103;
	ResetEvent(ov->hEvent);
	std::thread([=] {
		const int n = take(pipe, buffer, size);
		ov->InternalHigh = n < 0 ? 0 : (ULONG_PTR)n;
		MemoryBarrier();
		ov->Internal = n < 0 ? 0xC0000120 : 0;
		SetEvent(ov->hEvent);
	}).detach();
	SetLastError(ERROR_IO_PENDING);
	return FALSE;
}

extern "C" __declspec(dllexport) BOOL WINAPI
WinUsb_ControlTransfer(void *, ULONGLONG, PUCHAR, ULONG, PULONG, LPOVERLAPPED)
{
	return TRUE;
}
#endif
