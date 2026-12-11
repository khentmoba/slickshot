// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>

namespace {

// Report a Win32 failure without leaking its raw value as the process exit
// code (values like 2/3/5 collide with application exit-code semantics for
// shell callers). The Win32 error goes to stderr; the exit code is 1.
int failWithWin32Error(DWORD err)
{
    std::ostringstream oss;
    oss << "slickshot: Windows error " << err << std::endl;
    std::string msg = oss.str();
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE),
              msg.data(),
              static_cast<DWORD>(msg.size()),
              &written,
              NULL);
    return 1;
}

} // namespace

static void writeAll(HANDLE handle, const char* data, DWORD size)
{
    if (handle == NULL || handle == INVALID_HANDLE_VALUE) {
        return;
    }
    DWORD offset = 0;
    while (offset < size) {
        DWORD written = 0;
        if (!WriteFile(handle, data + offset, size - offset, &written, NULL) ||
            written == 0) {
            break;
        }
        offset += written;
    }
}

static void relayPipe(HANDLE readHandle,
                      HANDLE destHandle,
                      HANDLE processHandle)
{
    char buffer[4096];
    DWORD available = 0;
    while (true) {
        // Poll instead of blocking in ReadFile so a child that exits while
        // a grandchild keeps the pipe write end open cannot hang the
        // wrapper: relay whatever is available, and once the child has
        // exited and the pipe is drained, stop.
        if (!PeekNamedPipe(readHandle, NULL, 0, NULL, &available, NULL)) {
            break; // pipe broken or closed
        }
        if (available > 0) {
            DWORD n = 0;
            if (!ReadFile(readHandle,
                          buffer,
                          static_cast<DWORD>(sizeof(buffer)),
                          &n,
                          NULL) ||
                n == 0) {
                break;
            }
            writeAll(destHandle, buffer, n);
            continue;
        }
        if (processHandle != NULL &&
            WaitForSingleObject(processHandle, 0) == WAIT_OBJECT_0) {
            // The child may have written its last bytes between the peek
            // above and this check; re-peek before giving up.
            if (!PeekNamedPipe(readHandle, NULL, 0, NULL, &available, NULL) ||
                available == 0) {
                break; // child exited and pipe drained
            }
            continue; // relay the tail bytes, then re-check
        }
        // Idle pipe: back off instead of busy-polling every 10 ms for the
        // whole (potentially minutes-long) interactive capture. Sleep on
        // the process handle directly — it wakes the instant the child
        // exits; the pipe cannot gain data from the child while it is
        // still running without us noticing at the next wakeup.
        if (processHandle != NULL) {
            WaitForSingleObject(processHandle, 50);
        } else {
            Sleep(50);
        }
    }
}

// Quote a single argument per the CommandLineToArgvW rules so that spaces,
// quotes, and backslashes are preserved as literal data.
static void appendQuotedArg(std::wstring& cmdline, const std::wstring& arg)
{
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        cmdline.append(arg);
        return;
    }

    cmdline.push_back(L'"');
    for (auto it = arg.begin();; ++it) {
        unsigned backslashes = 0;
        while (it != arg.end() && *it == L'\\') {
            ++it;
            ++backslashes;
        }

        if (it == arg.end()) {
            cmdline.append(backslashes * 2, L'\\');
            break;
        } else if (*it == L'"') {
            cmdline.append(backslashes * 2 + 1, L'\\');
            cmdline.push_back(*it);
        } else {
            cmdline.append(backslashes, L'\\');
            cmdline.push_back(*it);
        }
    }
    cmdline.push_back(L'"');
}

// Launch flameshot.exe (located next to this wrapper) with argv[1..],
// forwarding each argument as literal data. flameshot.exe is passed via
// lpApplicationName so no command interpreter is involved and shell
// metacharacters have no effect. When wait is true, the child's stdout is
// captured and relayed. Returns child's process exit code. If wait==false,
// returns 0 (child running).
int CallFlameshot(int argc, wchar_t* argv[], bool wait)
{
    // Full path to flameshot.exe, in the same directory as this executable.
    // Grow the buffer until the whole path fits so installing under a long
    // (>MAX_PATH) directory does not fail with GetLastError() as exit code.
    std::wstring pathstring;
    for (DWORD capacity = MAX_PATH;; capacity *= 2) {
        std::vector<wchar_t> buffer(capacity);
        DWORD len = GetModuleFileNameW(NULL, buffer.data(), capacity);
        if (len == 0) {
            return failWithWin32Error(GetLastError());
        }
        if (len < capacity) {
            pathstring.assign(buffer.data(), len);
            break;
        }
        if (capacity >= 32768) {
            return failWithWin32Error(ERROR_BUFFER_OVERFLOW);
        }
        // Truncated: retry with a larger buffer. GetModuleFileNameW sets
        // ERROR_INSUFFICIENT_BUFFER when the buffer is too small.
    }
    size_t lastBackslash = pathstring.find_last_of(L'\\');
    std::wstring directory = (lastBackslash != std::wstring::npos)
                               ? pathstring.substr(0, lastBackslash + 1)
                               : L"";
    std::wstring exePath = directory + L"flameshot.exe";

    // Build the command line with each argument individually quoted.
    std::wstring cmdline;
    appendQuotedArg(cmdline, exePath);
    for (int i = 1; i < argc; ++i) {
        cmdline.push_back(L' ');
        appendQuotedArg(cmdline, argv[i]);
    }
    std::vector<wchar_t> mutableCmd(cmdline.begin(), cmdline.end());
    mutableCmd.push_back(L'\0');

    HANDLE outRead = NULL, outWrite = NULL;
    HANDLE errRead = NULL, errWrite = NULL;
    STARTUPINFOW si{};
    si.cb = sizeof(si);

    if (wait) {
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;
        if (!CreatePipe(&outRead, &outWrite, &sa, 0)) {
            return failWithWin32Error(GetLastError());
        }
        SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);

        if (!CreatePipe(&errRead, &errWrite, &sa, 0)) {
            const DWORD err = GetLastError();
            CloseHandle(outRead);
            CloseHandle(outWrite);
            return failWithWin32Error(err);
        }
        SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);

        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = outWrite;
        si.hStdError = errWrite;
    }

    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(
      exePath.c_str(),
      mutableCmd.data(),
      NULL,
      NULL,
      wait ? TRUE : FALSE, // only inherit handles when we created pipes
      0,
      NULL,
      NULL,
      &si,
      &pi);

    if (outWrite) {
        CloseHandle(outWrite);
        outWrite = NULL;
    }
    if (errWrite) {
        CloseHandle(errWrite);
        errWrite = NULL;
    }

    if (!ok) {
        const DWORD err = GetLastError();
        if (outRead) {
            CloseHandle(outRead);
        }
        if (errRead) {
            CloseHandle(errRead);
        }
        return failWithWin32Error(err);
    }

    int exitCode = 0;

    if (wait) {
        // Relay child's stdout and stderr separately as raw bytes so binary
        // outputs (such as --raw PNGs) are not altered by text-mode CR/LF
        // translation or mixed with diagnostic messages.
        SetConsoleOutputCP(CP_UTF8);
        SetConsoleCP(CP_UTF8);
        const HANDLE stdOut = GetStdHandle(STD_OUTPUT_HANDLE);
        const HANDLE stdErr = GetStdHandle(STD_ERROR_HANDLE);

        std::thread errThread(relayPipe, errRead, stdErr, pi.hProcess);
        relayPipe(outRead, stdOut, pi.hProcess);
        errThread.join();

        CloseHandle(outRead);
        CloseHandle(errRead);
        outRead = NULL;
        errRead = NULL;

        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD code = 0;
        if (GetExitCodeProcess(pi.hProcess, &code)) {
            exitCode = static_cast<int>(code);
        } else {
            // The child's exit code is unknown; don't leak the raw Win32
            // error as our exit code — report it on stderr and return 1.
            // Close the process handles first so this path doesn't leak
            // them on the way out.
            const DWORD err = GetLastError();
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            return failWithWin32Error(err);
        }
    } else {
        // Not waiting: Exit code can't be known
        exitCode = 0;
    }

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    return exitCode;
}

// Console 'wrapper' for flameshot on windows
int wmain(int argc, wchar_t* argv[])
{
    // if no args, do not wait for stdout => return 0.
    // If args exist, wait and return flameshot's exit code.
    if (argc == 1) {
        std::cout << "Starting flameshot in daemon mode" << std::endl;
        int code = CallFlameshot(argc, argv, false);
        std::cout.flush();
        return code;
    } else {
        int code = CallFlameshot(argc, argv, true);
        std::cout.flush();
        return code;
    }
}
