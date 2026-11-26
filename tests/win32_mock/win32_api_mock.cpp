#include "windows.h"

#include <cwchar>
#include <cstring>

namespace Win32Mock {
namespace {
State mock_state = {};
}

State& state() { return mock_state; }

void reset() {
    mock_state = {};
    mock_state.next_transfer_succeeds = TRUE;
}

void fail(Api api, DWORD error) {
    mock_state.fail_api = api;
    mock_state.error = error;
}

void nextTransfer(BOOL succeeds, DWORD count, DWORD error) {
    mock_state.next_transfer_succeeds = succeeds;
    mock_state.next_transfer = count;
    mock_state.transfer_error = error;
}

DWORD GetLastError(void) { return state().error; }

HANDLE CreateFileW(
    LPCWSTR path,
    DWORD,
    DWORD,
    LPSECURITY_ATTRIBUTES,
    DWORD,
    DWORD,
    HANDLE) {
    State& s = state();
    ++s.create_calls;
    std::wcsncpy(s.last_path, path, (sizeof(s.last_path) / sizeof(s.last_path[0])) - 1U);
    if (s.fail_api == Api::create) return INVALID_HANDLE_VALUE;
    return reinterpret_cast<HANDLE>(static_cast<intptr_t>(1));
}

BOOL SetupComm(HANDLE, DWORD, DWORD) {
    State& s = state();
    ++s.setup_calls;
    return s.fail_api == Api::setup ? FALSE : TRUE;
}

BOOL GetCommState(HANDLE, DCB* settings) {
    State& s = state();
    ++s.get_state_calls;
    if (s.fail_api == Api::get_state) return FALSE;
    settings->BaudRate = 9600U;
    return TRUE;
}

BOOL SetCommState(HANDLE, DCB* settings) {
    State& s = state();
    ++s.set_state_calls;
    s.configured_dcb = *settings;
    return s.fail_api == Api::set_state ? FALSE : TRUE;
}

BOOL SetCommTimeouts(HANDLE, COMMTIMEOUTS* timeouts) {
    State& s = state();
    ++s.timeout_calls;
    s.configured_timeouts = *timeouts;
    return s.fail_api == Api::set_timeouts ? FALSE : TRUE;
}

BOOL PurgeComm(HANDLE, DWORD flags) {
    State& s = state();
    ++s.purge_calls;
    s.purge_flags = flags;
    return s.fail_api == Api::purge ? FALSE : TRUE;
}

BOOL CloseHandle(HANDLE) {
    ++state().close_calls;
    return TRUE;
}

BOOL ReadFile(HANDLE, void*, DWORD, DWORD* transferred, void*) {
    State& s = state();
    ++s.read_calls;
    if (!s.next_transfer_succeeds) {
        s.error = s.transfer_error;
        return FALSE;
    }
    *transferred = s.next_transfer;
    return TRUE;
}

BOOL WriteFile(HANDLE, const void*, DWORD, DWORD* transferred, void*) {
    State& s = state();
    ++s.write_calls;
    if (!s.next_transfer_succeeds) {
        s.error = s.transfer_error;
        return FALSE;
    }
    *transferred = s.next_transfer;
    return TRUE;
}

}  // namespace Win32Mock
