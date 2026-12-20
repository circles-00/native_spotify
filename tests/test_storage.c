#define _POSIX_C_SOURCE 200809L
#include "test_storage.h"
#include "platform.h"

#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#include <wchar.h>

static wchar_t directory[PLATFORM_PATH_CAPACITY];

bool test_storage_init(void) {
    wchar_t base[PLATFORM_PATH_CAPACITY];
    DWORD length = GetTempPathW(PLATFORM_PATH_CAPACITY, base);
    GUID id;
    wchar_t suffix[40];

    if (!length || length >= PLATFORM_PATH_CAPACITY || FAILED(CoCreateGuid(&id)) ||
        !StringFromGUID2(&id, suffix, 40)) {
        return false;
    }

    int size = swprintf(directory, PLATFORM_PATH_CAPACITY, L"%lsnative-spotify-tests-%ls", base, suffix);

    return size > 0 && size < PLATFORM_PATH_CAPACITY && CreateDirectoryW(directory, NULL);
}

// These tests link this implementation instead of the LocalAppData lookup in core.
bool platform_data_dir(char *out, size_t capacity) {
    return directory[0] && WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, directory, -1, out,
                                               (int)capacity, NULL, NULL) > 0;
}
#else
bool test_storage_init(void) {
    char path[] = "/tmp/native-spotify-tests-XXXXXX";

    if (!mkdtemp(path)) {
        return false;
    }

    return setenv("XDG_DATA_HOME", path, 1) == 0 && setenv("XDG_CACHE_HOME", path, 1) == 0;
}
#endif
