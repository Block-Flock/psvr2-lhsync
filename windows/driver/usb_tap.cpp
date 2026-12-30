// Copyright 2026, Block-Flock and contributors
// SPDX-License-Identifier: BSL-1.0
#include "usb_tap.hpp"

#include "psvr2/psvr2_lighthouse_os.hpp"

#include <winusb.h>

#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace lhwin::tap {
namespace {

// Sony's driver, and what PSVR2 Toolkit renames it to when it takes its place.
const wchar_t *const MODULES[] = {L"driver_playstation_vr2.dll", L"driver_playstation_vr2_orig.dll",
                                  L"driver_playstation_vr2_orig.dll.dll"};

/*
 * The start of libusb's struct libusb_transfer, which is part of its public, stable interface.
 */
struct Transfer
{
	void *dev_handle;
	uint8_t flags;
	unsigned char endpoint;
	unsigned char type;
	unsigned int timeout;
	int status;
	int length;
	int actual_length;
	void(WINAPI *callback)(Transfer *);
	void *user_data;
	unsigned char *buffer;
};
constexpr unsigned char TRANSFER_CONTROL = 0;
constexpr int TRANSFER_COMPLETED = 0;

struct Wrapped
{
	void(WINAPI *callback)(Transfer *);
	void *user_data;
};

struct Pending
{
	uint8_t endpoint;
	uint8_t *buffer;
	ULONG size;
};

struct Patch
{
	void **slot;
	void *original;
	void *replacement;
};

std::atomic<bool> active{false}, stopping{false};
std::thread watcher;
OnPacket on_packet;
Log log_line;

std::mutex pending_mutex;
std::map<const OVERLAPPED *, Pending> pending;

std::mutex patch_mutex;
std::vector<Patch> patches;
std::string source_text;

std::mutex command_mutex;
std::set<std::string> commands;

decltype(&WinUsb_ReadPipe) real_read_pipe;
decltype(&WinUsb_ControlTransfer) real_control;
decltype(&GetOverlappedResult) real_result;
decltype(&GetOverlappedResultEx) real_result_ex;
int(WINAPI *real_submit)(Transfer *);

void
deliver(uint8_t endpoint, const void *data, size_t size)
{
	if (active && size > 0) {
		on_packet(endpoint, (const uint8_t *)data, size, lhos::monotonic_s());
	}
}

//! What Sony's driver tells the headset to do, each only once. Answers aren't kept, they have serial numbers.
void
note_command(const uint8_t *setup, const uint8_t *data, size_t size)
{
	if (!active || (setup[0] & 0x80) != 0) {
		return;
	}
	// Sent about ten times a second with a counter in it. It would push out all others.
	if (data != nullptr && size >= 4 && data[0] == 0x0a && data[1] == 0 && data[2] == 1 && data[3] == 0) {
		data = nullptr;
	}
	std::string line = "command:";
	char hex[8];
	for (int i = 0; i < 8; i++) {
		snprintf(hex, sizeof(hex), " %02x", setup[i]);
		line += hex;
	}
	line += " |";
	for (size_t i = 0; data != nullptr && i < size && i < 24; i++) {
		snprintf(hex, sizeof(hex), " %02x", data[i]);
		line += hex;
	}
	{
		std::lock_guard<std::mutex> lock(command_mutex);
		if (commands.size() >= 80 || !commands.insert(line).second) {
			return;
		}
	}
	log_line(line);
}

BOOL WINAPI
read_pipe(WINUSB_INTERFACE_HANDLE handle, UCHAR pipe, PUCHAR buffer, ULONG size, PULONG transferred, LPOVERLAPPED ov)
{
	if (ov != nullptr) {
		std::lock_guard<std::mutex> lock(pending_mutex);
		pending[ov] = {pipe, buffer, size};
	}
	const BOOL ok = real_read_pipe(handle, pipe, buffer, size, transferred, ov);
	const DWORD error = GetLastError();
	if (ok && transferred != nullptr) {
		deliver(pipe, buffer, *transferred <= size ? *transferred : size);
	}
	if (ov != nullptr && ((ok && transferred != nullptr) || (!ok && error != ERROR_IO_PENDING))) {
		std::lock_guard<std::mutex> lock(pending_mutex);
		pending.erase(ov);
	}
	SetLastError(error);
	return ok;
}

void
finished(const OVERLAPPED *ov, BOOL ok, DWORD error, const DWORD *transferred)
{
	if (!ok && (error == ERROR_IO_INCOMPLETE || error == WAIT_TIMEOUT || error == WAIT_IO_COMPLETION)) {
		return;
	}
	Pending p;
	{
		std::lock_guard<std::mutex> lock(pending_mutex);
		const auto it = pending.find(ov);
		if (it == pending.end()) {
			return; // Not one of the headset's.
		}
		p = it->second;
		pending.erase(it);
	}
	if (ok && transferred != nullptr) {
		deliver(p.endpoint, p.buffer, *transferred <= p.size ? *transferred : p.size);
	}
}

BOOL WINAPI
overlapped_result(HANDLE file, LPOVERLAPPED ov, LPDWORD transferred, BOOL wait)
{
	const BOOL ok = real_result(file, ov, transferred, wait);
	const DWORD error = GetLastError();
	finished(ov, ok, error, transferred);
	SetLastError(error);
	return ok;
}

BOOL WINAPI
overlapped_result_ex(HANDLE file, LPOVERLAPPED ov, LPDWORD transferred, DWORD ms, BOOL alertable)
{
	const BOOL ok = real_result_ex(file, ov, transferred, ms, alertable);
	const DWORD error = GetLastError();
	finished(ov, ok, error, transferred);
	SetLastError(error);
	return ok;
}

BOOL WINAPI
control(WINUSB_INTERFACE_HANDLE handle, WINUSB_SETUP_PACKET setup, PUCHAR buffer, ULONG size, PULONG transferred,
        LPOVERLAPPED ov)
{
	uint8_t raw[8];
	static_assert(sizeof(setup) == sizeof(raw));
	memcpy(raw, &setup, sizeof(raw));
	note_command(raw, buffer, size);
	return real_control(handle, setup, buffer, size, transferred, ov);
}

void WINAPI
transfer_done(Transfer *t)
{
	Wrapped *w = (Wrapped *)t->user_data;
	const Wrapped was = *w;
	delete w;
	t->callback = was.callback;
	t->user_data = was.user_data;
	// Before the driver's own, which frees it.
	if (t->status == TRANSFER_COMPLETED && t->actual_length > 0 && t->actual_length <= t->length) {
		deliver(t->endpoint, t->buffer, (size_t)t->actual_length);
	}
	was.callback(t);
}

int WINAPI
submit(Transfer *t)
{
	if (!active || t == nullptr || t->callback == nullptr || t->buffer == nullptr) {
		return real_submit(t);
	}
	if (t->type == TRANSFER_CONTROL) {
		if (t->length >= 8) {
			note_command(t->buffer, t->buffer + 8, (size_t)t->length - 8);
		}
		return real_submit(t);
	}
	if ((t->endpoint & 0x80) == 0) {
		return real_submit(t);
	}
	Wrapped *w = new Wrapped{t->callback, t->user_data};
	t->callback = transfer_done;
	t->user_data = w;
	const int result = real_submit(t);
	if (result != 0) { // It never started, so the callback won't come.
		t->callback = w->callback;
		t->user_data = w->user_data;
		delete w;
	}
	return result;
}

struct Wanted
{
	const char *dll, *name;
	void *replacement;
	void **real;
	const char *what; //!< Set for those that data comes through.
};

const Wanted WANTED[] = {
    {"winusb.dll", "WinUsb_ReadPipe", (void *)&read_pipe, (void **)&real_read_pipe, "WinUSB"},
    {"winusb.dll", "WinUsb_ControlTransfer", (void *)&control, (void **)&real_control, nullptr},
    {"kernel32.dll", "GetOverlappedResult", (void *)&overlapped_result, (void **)&real_result, nullptr},
    {"kernel32.dll", "GetOverlappedResultEx", (void *)&overlapped_result_ex, (void **)&real_result_ex, nullptr},
    {"libusb-1.0.dll", "libusb_submit_transfer", (void *)&submit, (void **)&real_submit, "libusb (PSVR2 Toolkit)"},
};

bool
write_slot(void **slot, void *value)
{
	DWORD old;
	if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old)) {
		return false;
	}
	InterlockedExchangePointer(slot, value);
	VirtualProtect(slot, sizeof(*slot), old, &old);
	return true;
}

//! Points the functions in WANTED that a module imports to ours. Returns through what it reads USB.
std::string
hook_module(HMODULE module)
{
	uint8_t *const base = (uint8_t *)module;
	const auto *dos = (const IMAGE_DOS_HEADER *)base;
	const auto *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
	const IMAGE_DATA_DIRECTORY &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
	std::string through;
	if (dir.VirtualAddress == 0) {
		return through;
	}
	for (auto *import = (const IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); import->Name != 0; import++) {
		const char *dll = (const char *)(base + import->Name);
		if (import->OriginalFirstThunk == 0) {
			continue;
		}
		auto *names = (const IMAGE_THUNK_DATA *)(base + import->OriginalFirstThunk);
		auto *slots = (IMAGE_THUNK_DATA *)(base + import->FirstThunk);
		for (; names->u1.AddressOfData != 0; names++, slots++) {
			if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) {
				continue;
			}
			const char *name = (const char *)((const IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name;
			for (const Wanted &w : WANTED) {
				void **slot = (void **)&slots->u1.Function;
				if (_stricmp(dll, w.dll) != 0 || strcmp(name, w.name) != 0 || *slot == w.replacement) {
					continue;
				}
				void *original = *slot;
				if (*w.real == nullptr) {
					*w.real = original;
				}
				if (write_slot(slot, w.replacement)) {
					patches.push_back({slot, original, w.replacement});
					if (w.what != nullptr) {
						through += (through.empty() ? "" : " and ") + std::string(w.what);
					}
				}
			}
		}
	}
	return through;
}

void
watch()
{
	std::set<HMODULE> done;
	const double from = lhos::monotonic_s();
	while (!stopping) {
		for (const wchar_t *name : MODULES) {
			HMODULE module = GetModuleHandleW(name);
			if (module == nullptr || !done.insert(module).second) {
				continue;
			}
			std::lock_guard<std::mutex> lock(patch_mutex);
			const std::string through = hook_module(module);
			char narrow[64];
			snprintf(narrow, sizeof(narrow), "%ls", name);
			if (through.empty()) {
				log_line(std::string("usb: ") + narrow + " is loaded, but doesn't read USB in a way I know");
			} else {
				source_text = std::string(narrow) + " through " + through;
				log_line("usb: listening to " + source_text);
			}
		}
		// Quick at the start, as the headset sends its calibration only once.
		Sleep(lhos::monotonic_s() - from < 60 ? 1 : 500);
	}
}

} // namespace

void
start(OnPacket packet, Log log)
{
	if (active.exchange(true)) {
		return;
	}
	on_packet = std::move(packet);
	log_line = std::move(log);
	stopping = false;
	watcher = std::thread(watch);
}

void
stop()
{
	if (!active) {
		return;
	}
	stopping = true;
	if (watcher.joinable()) {
		watcher.join();
	}
	{
		std::lock_guard<std::mutex> lock(patch_mutex);
		for (const Patch &p : patches) {
			MEMORY_BASIC_INFORMATION info;
			// The driver may be unloaded already, or somebody else hooked it after us.
			if (VirtualQuery(p.slot, &info, sizeof(info)) != 0 && info.State == MEM_COMMIT &&
			    (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0 && *p.slot == p.replacement) {
				write_slot(p.slot, p.original);
			}
		}
		patches.clear();
	}
	active = false;
}

std::string
source()
{
	std::lock_guard<std::mutex> lock(patch_mutex);
	return source_text;
}

int
unfinished()
{
	std::lock_guard<std::mutex> lock(pending_mutex);
	return (int)pending.size();
}

} // namespace lhwin::tap
