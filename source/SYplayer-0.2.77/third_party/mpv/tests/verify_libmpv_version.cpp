#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mpv/client.h>
#include <iostream>
#include <string>

static_assert(MPV_CLIENT_API_VERSION == MPV_MAKE_VERSION(2, 6),
              "Unexpected mpv client API header version");

using CreateFn = mpv_handle* (*)(void);
using SetOptionFn = int (*)(mpv_handle*, const char*, const char*);
using InitializeFn = int (*)(mpv_handle*);
using GetPropertyStringFn = char* (*)(mpv_handle*, const char*);
using FreeFn = void (*)(void*);
using TerminateDestroyFn = void (*)(mpv_handle*);

template <typename T>
T resolve(HMODULE module, const char* name) {
    return reinterpret_cast<T>(GetProcAddress(module, name));
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) {
        std::wcerr << L"Usage: verify_libmpv_version.exe <full-path-to-libmpv-2.dll>\n";
        return 2;
    }
    HMODULE module = LoadLibraryExW(argv[1], nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) {
        std::wcerr << L"LoadLibraryExW failed: " << GetLastError() << L"\n";
        return 3;
    }
    const auto create = resolve<CreateFn>(module, "mpv_create");
    const auto setOption = resolve<SetOptionFn>(module, "mpv_set_option_string");
    const auto initialize = resolve<InitializeFn>(module, "mpv_initialize");
    const auto getVersion = resolve<GetPropertyStringFn>(module, "mpv_get_property_string");
    const auto freeValue = resolve<FreeFn>(module, "mpv_free");
    const auto terminateDestroy = resolve<TerminateDestroyFn>(module, "mpv_terminate_destroy");
    if (!create || !setOption || !initialize || !getVersion || !freeValue || !terminateDestroy) {
        std::cerr << "Required libmpv API export missing\n";
        FreeLibrary(module);
        return 4;
    }
    mpv_handle* handle = create();
    if (!handle) {
        std::cerr << "mpv_create failed\n";
        FreeLibrary(module);
        return 5;
    }
    // Probe in an isolated no-audio/no-video instance without user configuration.
    setOption(handle, "config", "no");
    setOption(handle, "vo", "null");
    setOption(handle, "ao", "null");
    setOption(handle, "terminal", "no");
    const int initResult = initialize(handle);
    if (initResult < 0) {
        std::cerr << "mpv_initialize failed: " << initResult << "\n";
        terminateDestroy(handle);
        FreeLibrary(module);
        return 6;
    }
    char* version = getVersion(handle, "mpv-version");
    if (!version) {
        std::cerr << "mpv-version property unavailable\n";
        terminateDestroy(handle);
        FreeLibrary(module);
        return 7;
    }
    const std::string actual(version);
    std::cout << "MPV_RUNTIME_VERSION=" << actual << "\n";
    freeValue(version);
    terminateDestroy(handle);
    if (actual.find("0.42.0") == std::string::npos) {
        std::cerr << "DLL version does not identify mpv 0.42.0\n";
        FreeLibrary(module);
        return 8;
    }
    FreeLibrary(module);
    std::cout << "LIBMPV_0_42_0_RUNTIME=PASS\n";
    return 0;
}
