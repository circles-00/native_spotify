#include "platform.h"

#include <windows.h>
#include <shlobj.h>
#include <wchar.h>

bool platform_data_dir(char *out, size_t capacity) {
    PWSTR base = NULL;

    if (FAILED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, KF_FLAG_CREATE, NULL, &base))) {
        return false;
    }

    wchar_t path[PLATFORM_PATH_CAPACITY];
    int size = swprintf(path, PLATFORM_PATH_CAPACITY, L"%ls\\NativeSpotify", base);
    CoTaskMemFree(base);

    return size > 0 &&
           WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, -1, out, (int)capacity, NULL, NULL) > 0 &&
           platform_make_dir(out);
}
