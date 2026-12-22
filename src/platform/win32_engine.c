#include "platform.h"

#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static bool wide_path(const char *text, wchar_t *out, int capacity) {
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, out, capacity) > 0;
}

bool platform_make_dir(const char *path) {
    wchar_t partial[PLATFORM_PATH_CAPACITY];

    if (!wide_path(path, partial, PLATFORM_PATH_CAPACITY)) {
        return false;
    }

    for (wchar_t *p = partial + 3; *p; ++p) {
        if (*p != L'\\') {
            continue;
        }

        *p = 0;
        CreateDirectoryW(partial, NULL);
        *p = L'\\';
    }

    if (!CreateDirectoryW(partial, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        return false;
    }

    DWORD attributes = GetFileAttributesW(partial);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool platform_file_exists(const char *path) {
    wchar_t name[PLATFORM_PATH_CAPACITY];

    if (!wide_path(path, name, PLATFORM_PATH_CAPACITY)) {
        return false;
    }

    DWORD attributes = GetFileAttributesW(name);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool platform_read_file(const char *path, char *out, size_t capacity) {
    wchar_t name[PLATFORM_PATH_CAPACITY];

    if (!wide_path(path, name, PLATFORM_PATH_CAPACITY)) {
        return false;
    }

    // FILE_SHARE_DELETE lets an atomic replace happen while the file is read.
    HANDLE file = CreateFileW(name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0,
                              NULL);

    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD size = 0;
    BOOL ok = ReadFile(file, out, (DWORD)(capacity - 1), &size, NULL);
    CloseHandle(file);

    if (!ok) {
        return false;
    }

    out[size] = 0;
    return true;
}

bool platform_read_bytes(const char *path, void **data, size_t *size, size_t limit) {
    if (!data || !size) {
        return false;
    }

    *data = NULL;
    *size = 0;
    wchar_t name[PLATFORM_PATH_CAPACITY];

    if (!wide_path(path, name, PLATFORM_PATH_CAPACITY)) {
        return false;
    }

    // FILE_SHARE_DELETE lets an atomic replace happen while the file is read.
    HANDLE file = CreateFileW(name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0,
                              NULL);

    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER file_size;
    bool ok = GetFileSizeEx(file, &file_size) && file_size.QuadPart > 0 &&
              (unsigned long long)file_size.QuadPart <= (unsigned long long)limit;
    size_t length = ok ? (size_t)file_size.QuadPart : 0;
    unsigned char *buffer = ok ? malloc(length) : NULL;
    size_t offset = 0;
    ok = ok && buffer;

    while (ok && offset < length) {
        size_t remaining = length - offset;
        DWORD requested = remaining > MAXDWORD ? MAXDWORD : (DWORD)remaining;
        DWORD received = 0;

        if (!ReadFile(file, buffer + offset, requested, &received, NULL) || !received) {
            ok = false;
            break;
        }

        offset += received;
    }

    ok = CloseHandle(file) && ok;

    if (!ok) {
        free(buffer);
        return false;
    }

    *data = buffer;
    *size = length;
    return true;
}

// A handle that does not share deletion can briefly deny the replace, so try again.
static bool replace_file(const wchar_t *temporary, const wchar_t *name) {
    for (unsigned attempt = 0;; ++attempt) {
        if (MoveFileExW(temporary, name, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }

        DWORD error = GetLastError();

        if (attempt == 9 || (error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION)) {
            return false;
        }

        Sleep(1);
    }
}

// Writes bytes to a temporary file beside the target and replaces the original
// with it, so readers see either the old or the new content.
bool platform_write_bytes(const char *path, const void *data, size_t size) {
    static volatile LONG sequence;
    wchar_t name[PLATFORM_PATH_CAPACITY];
    wchar_t temporary[PLATFORM_PATH_CAPACITY];

    if ((!data && size) || !wide_path(path, name, PLATFORM_PATH_CAPACITY)) {
        return false;
    }

    // The process id and a counter keep concurrent writers on separate files.
    int length = swprintf(temporary, PLATFORM_PATH_CAPACITY, L"%ls.%lu.%ld.tmp", name,
                          (unsigned long)GetCurrentProcessId(), (long)InterlockedIncrement(&sequence));

    if (length <= 0 || length >= PLATFORM_PATH_CAPACITY) {
        return false;
    }

    HANDLE file = CreateFileW(temporary, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD written = 0;
    BOOL ok = size <= MAXDWORD && WriteFile(file, data, (DWORD)size, &written, NULL) && written == size;

    if (ok) {
        ok = FlushFileBuffers(file);
    }

    ok = CloseHandle(file) && ok;

    if (ok) {
        ok = replace_file(temporary, name);
    }

    if (!ok) {
        DeleteFileW(temporary);
    }

    return ok;
}

bool platform_write_file(const char *path, const char *text) {
    return platform_write_bytes(path, text, strlen(text));
}

bool platform_download(const char *url, const char *path, size_t limit) {
    wchar_t address[2048];
    wchar_t host[256];
    wchar_t resource[2048];
    wchar_t name[PLATFORM_PATH_CAPACITY];

    if (!wide_path(url, address, 2048) || !wide_path(path, name, PLATFORM_PATH_CAPACITY)) {
        return false;
    }

    URL_COMPONENTS parts = {0};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = resource;
    parts.dwUrlPathLength = 2048;

    if (!WinHttpCrackUrl(address, 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) {
        return false;
    }

    HINTERNET session = WinHttpOpen(L"NativeController/" NATIVE_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);

    if (!session) {
        return false;
    }

    WinHttpSetTimeouts(session, 10000, 10000, 30000, 30000);
    HINTERNET connection = WinHttpConnect(session, host, parts.nPort, 0);
    HINTERNET request = connection
                            ? WinHttpOpenRequest(connection, L"GET", resource, NULL, WINHTTP_NO_REFERER,
                                                 WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                            : NULL;
    HANDLE file = INVALID_HANDLE_VALUE;
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    DWORD status = 0;
    DWORD size = sizeof(status);
    size_t written = 0;
    bool ok =
        request && WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect)) &&
        WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(request, NULL) &&
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) &&
        status == 200;

    if (ok) {
        file = CreateFileW(name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        ok = file != INVALID_HANDLE_VALUE;
    }

    char buffer[65536];

    while (ok) {
        DWORD received = 0;

        if (!WinHttpReadData(request, buffer, sizeof(buffer), &received)) {
            ok = false;
            break;
        }

        if (!received) {
            break;
        }

        DWORD stored = 0;
        ok = received <= limit - written && WriteFile(file, buffer, received, &stored, NULL) &&
             stored == received;
        written += received;
    }

    if (file != INVALID_HANDLE_VALUE) {
        ok = CloseHandle(file) && ok;
    }

    ok = ok && written > 0;

    if (!ok) {
        DeleteFileW(name);
    }

    if (request) {
        WinHttpCloseHandle(request);
    }
    if (connection) {
        WinHttpCloseHandle(connection);
    }

    WinHttpCloseHandle(session);
    return ok;
}

static bool quote_argument(wchar_t *out, size_t capacity, size_t *length, const wchar_t *argument) {
    size_t used = *length;

    if (used + 1 >= capacity) {
        return false;
    }

    if (used) {
        out[used++] = L' ';
    }

    out[used++] = L'"';

    for (const wchar_t *p = argument;; ++p) {
        size_t backslashes = 0;

        while (*p == L'\\') {
            ++backslashes;
            ++p;
        }

        size_t repeat = !*p || *p == L'"' ? backslashes * 2 + (*p == L'"') : backslashes;

        if (used + repeat + 3 >= capacity) {
            return false;
        }

        for (size_t i = 0; i < repeat; ++i) {
            out[used++] = L'\\';
        }

        if (!*p) {
            break;
        }

        out[used++] = *p;
    }

    out[used++] = L'"';
    out[used] = 0;
    *length = used;
    return true;
}

static HANDLE spawn(const wchar_t *path, const wchar_t *command, HANDLE job) {
    SECURITY_ATTRIBUTES inherit = {sizeof(inherit), NULL, TRUE};
    HANDLE quiet = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               &inherit, OPEN_EXISTING, 0, NULL);

    if (quiet == INVALID_HANDLE_VALUE) {
        return NULL;
    }

    STARTUPINFOEXW startup = {0};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = quiet;
    startup.StartupInfo.hStdOutput = quiet;
    startup.StartupInfo.hStdError = quiet;
    SIZE_T attributes_size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &attributes_size);
    startup.lpAttributeList = malloc(attributes_size);
    bool initialized = startup.lpAttributeList &&
                       InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &attributes_size);
    PROCESS_INFORMATION child = {0};
    wchar_t *mutable_command = _wcsdup(command);

    bool ok = initialized && mutable_command &&
              UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &quiet,
                                        sizeof(quiet), NULL, NULL) &&
              CreateProcessW(path, mutable_command, NULL, NULL, TRUE,
                             EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL,
                             &startup.StartupInfo, &child);

    if (initialized) {
        DeleteProcThreadAttributeList(startup.lpAttributeList);
    }

    free(startup.lpAttributeList);
    free(mutable_command);
    CloseHandle(quiet);

    if (!ok) {
        return NULL;
    }

    if ((job && !AssignProcessToJobObject(job, child.hProcess)) || ResumeThread(child.hThread) == (DWORD)-1) {
        TerminateProcess(child.hProcess, 1);
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
        return NULL;
    }

    CloseHandle(child.hThread);
    return child.hProcess;
}

bool platform_extract(const char *archive, const char *directory) {
    wchar_t tool[MAX_PATH];
    wchar_t source[PLATFORM_PATH_CAPACITY];
    wchar_t target[PLATFORM_PATH_CAPACITY];
    UINT length = GetSystemDirectoryW(tool, MAX_PATH);

    if (!length || length + 9 >= MAX_PATH || !wide_path(archive, source, PLATFORM_PATH_CAPACITY) ||
        !wide_path(directory, target, PLATFORM_PATH_CAPACITY)) {
        return false;
    }

    wcscat(tool, L"\\tar.exe");
    wchar_t command[4 * PLATFORM_PATH_CAPACITY];
    size_t used = 0;
    const wchar_t *arguments[] = {tool, L"-xf", source, L"-C", target};

    for (unsigned i = 0; i < sizeof(arguments) / sizeof(arguments[0]); ++i) {
        if (!quote_argument(command, sizeof(command) / sizeof(command[0]), &used, arguments[i])) {
            return false;
        }
    }

    HANDLE child = spawn(tool, command, NULL);

    if (!child) {
        return false;
    }

    DWORD code = 1;
    bool ok =
        WaitForSingleObject(child, 120000) == WAIT_OBJECT_0 && GetExitCodeProcess(child, &code) && code == 0;

    if (!ok) {
        TerminateProcess(child, 1);
    }

    CloseHandle(child);
    return ok;
}

struct PlatformProcess {
    HANDLE child;
    HANDLE job;
    HANDLE watcher;
    volatile LONG stopping;
    ProcessExit exited_callback;
    void *context;
};

static DWORD WINAPI watch_process(void *argument) {
    PlatformProcess *process = argument;
    DWORD code = 1;

    WaitForSingleObject(process->child, INFINITE);
    GetExitCodeProcess(process->child, &code);

    if (!InterlockedCompareExchange(&process->stopping, 0, 0)) {
        process->exited_callback((int)code, process->context);
    }

    return 0;
}

PlatformProcess *platform_process_start(const char *path, const char *const *arguments, ProcessExit exited,
                                        void *context) {
    wchar_t executable[PLATFORM_PATH_CAPACITY];
    wchar_t command[8192];
    wchar_t argument[2048];
    size_t used = 0;

    if (!wide_path(path, executable, PLATFORM_PATH_CAPACITY)) {
        return NULL;
    }

    for (unsigned i = 0; arguments[i]; ++i) {
        if (!wide_path(arguments[i], argument, 2048) ||
            !quote_argument(command, sizeof(command) / sizeof(command[0]), &used, argument)) {
            SecureZeroMemory(command, sizeof(command));
            SecureZeroMemory(argument, sizeof(argument));
            return NULL;
        }
    }

    SecureZeroMemory(argument, sizeof(argument));
    PlatformProcess *process = calloc(1, sizeof(*process));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;

    if (process) {
        process->exited_callback = exited;
        process->context = context;
        process->job = CreateJobObjectW(NULL, NULL);
    }

    bool ok =
        process && process->job &&
        SetInformationJobObject(process->job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

    if (ok) {
        process->child = spawn(executable, command, process->job);
        ok = process->child != NULL;
    }

    SecureZeroMemory(command, sizeof(command));

    if (ok) {
        process->watcher = CreateThread(NULL, 0, watch_process, process, 0, NULL);
        ok = process->watcher != NULL;
    }

    if (!ok) {
        if (process && process->child) {
            TerminateJobObject(process->job, 1);
            CloseHandle(process->child);
        }
        if (process && process->job) {
            CloseHandle(process->job);
        }

        free(process);
        return NULL;
    }

    return process;
}

void platform_process_stop(PlatformProcess *process) {
    if (!process) {
        return;
    }

    InterlockedExchange(&process->stopping, 1);
    TerminateJobObject(process->job, 0);
    WaitForSingleObject(process->watcher, INFINITE);
    CloseHandle(process->watcher);
    CloseHandle(process->child);
    CloseHandle(process->job);
    free(process);
}
