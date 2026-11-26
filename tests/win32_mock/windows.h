#ifndef UARTLINK_TEST_WIN32_MOCK_WINDOWS_H
#define UARTLINK_TEST_WIN32_MOCK_WINDOWS_H

#include <stddef.h>
#include <stdint.h>

typedef uint32_t DWORD;
typedef int BOOL;
typedef void* HANDLE;
typedef const wchar_t* LPCWSTR;
typedef void* LPSECURITY_ATTRIBUTES;
typedef struct _DCB {
    DWORD DCBlength;
    DWORD BaudRate;
    unsigned char ByteSize;
    unsigned char Parity;
    unsigned char StopBits;
    BOOL fBinary;
    BOOL fParity;
    BOOL fOutxCtsFlow;
    BOOL fOutxDsrFlow;
    DWORD fDtrControl;
    BOOL fDsrSensitivity;
    BOOL fTXContinueOnXoff;
    BOOL fOutX;
    BOOL fInX;
    BOOL fErrorChar;
    BOOL fNull;
    DWORD fRtsControl;
    BOOL fAbortOnError;
} DCB;
typedef struct _COMMTIMEOUTS {
    DWORD ReadIntervalTimeout;
    DWORD ReadTotalTimeoutMultiplier;
    DWORD ReadTotalTimeoutConstant;
    DWORD WriteTotalTimeoutMultiplier;
    DWORD WriteTotalTimeoutConstant;
} COMMTIMEOUTS;

#define TRUE 1
#define FALSE 0
#define MAXDWORD UINT32_MAX
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define ERROR_SUCCESS 0U
#define ERROR_INVALID_HANDLE 6U
#define ERROR_OPERATION_ABORTED 995U
#define GENERIC_READ 0x80000000U
#define GENERIC_WRITE 0x40000000U
#define OPEN_EXISTING 3U
#define FILE_ATTRIBUTE_NORMAL 0x00000080U
#define NOPARITY 0U
#define ONESTOPBIT 0U
#define DTR_CONTROL_ENABLE 1U
#define RTS_CONTROL_ENABLE 1U
#define PURGE_TXABORT 0x0001U
#define PURGE_RXABORT 0x0002U
#define PURGE_TXCLEAR 0x0004U
#define PURGE_RXCLEAR 0x0008U

namespace Win32Mock {

DWORD GetLastError(void);
HANDLE CreateFileW(
    LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
BOOL SetupComm(HANDLE, DWORD, DWORD);
BOOL GetCommState(HANDLE, DCB*);
BOOL SetCommState(HANDLE, DCB*);
BOOL SetCommTimeouts(HANDLE, COMMTIMEOUTS*);
BOOL PurgeComm(HANDLE, DWORD);
BOOL CloseHandle(HANDLE);
BOOL ReadFile(HANDLE, void*, DWORD, DWORD*, void*);
BOOL WriteFile(HANDLE, const void*, DWORD, DWORD*, void*);

enum class Api { none, create, setup, get_state, set_state, set_timeouts, purge };

struct State {
    Api fail_api;
    DWORD error;
    int create_calls;
    int setup_calls;
    int get_state_calls;
    int set_state_calls;
    int timeout_calls;
    int purge_calls;
    int close_calls;
    int read_calls;
    int write_calls;
    DWORD purge_flags;
    DCB configured_dcb;
    COMMTIMEOUTS configured_timeouts;
    DWORD next_transfer;
    BOOL next_transfer_succeeds;
    DWORD transfer_error;
    wchar_t last_path[32];
};

State& state();
void reset();
void fail(Api api, DWORD error);
void nextTransfer(BOOL succeeds, DWORD count, DWORD error = ERROR_SUCCESS);

}  // namespace Win32Mock

// Route the adapter's calls to the fixture without exporting Win32 symbols
// that the test process and instrumentation runtime can also use.
namespace uartlink {
using Win32Mock::CloseHandle;
using Win32Mock::CreateFileW;
using Win32Mock::GetCommState;
using Win32Mock::GetLastError;
using Win32Mock::PurgeComm;
using Win32Mock::ReadFile;
using Win32Mock::SetCommState;
using Win32Mock::SetCommTimeouts;
using Win32Mock::SetupComm;
using Win32Mock::WriteFile;
}  // namespace uartlink

#endif
