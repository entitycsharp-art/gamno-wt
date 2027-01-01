#include "admin.h"
#include "config.h"
#include "overlay.h"

#include <MinHook.h>
#include <Windows.h>

namespace {

[[noreturn]] void ExitWorkerCleanly(DWORD exitCode) noexcept {
    HMODULE verified = nullptr;
    if (GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&ExitWorkerCleanly),
            &verified) &&
        verified != nullptr) {
        FreeLibraryAndExitThread(verified, exitCode);
    }
    ExitThread(exitCode);
}

DWORD WINAPI MainWorkerThread(LPVOID) {
    if (MH_Initialize() != MH_OK) {
        ExitWorkerCleanly(1);
    }

    auto& eng = wt::admin::Engine::Instance();
    auto& ov = wt::overlay::Renderer::Instance();

    if (!eng.Initialize()) {
        MH_Uninitialize();
        ExitWorkerCleanly(2);
    }

    if (!ov.Initialize()) {
        eng.Shutdown();
        MH_Uninitialize();
        ExitWorkerCleanly(3);
    }

    bool unloadKeyWasDown = (GetAsyncKeyState(wt::config::kKeyUnload) & 0x8000) != 0;
    while (eng.IsInitialized() && !eng.IsUnloadRequested()) {
        const bool unloadDown =
            eng.IsGameWindowFocused() && ((GetAsyncKeyState(wt::config::kKeyUnload) & 0x8000) != 0);
        if (unloadDown && !unloadKeyWasDown) {
            break;
        }
        unloadKeyWasDown = unloadDown;
        Sleep(25);
    }

    ov.Shutdown();
    eng.Shutdown();
    MH_Uninitialize();
    ExitWorkerCleanly(0);
}

}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ulReasonForCall, LPVOID lpReserved) {
    if (ulReasonForCall == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        HANDLE thread = CreateThread(nullptr, 0, MainWorkerThread, hModule, 0, nullptr);
        if (thread) {
            CloseHandle(thread);
        } else {
            return FALSE;
        }
    } else if (ulReasonForCall == DLL_PROCESS_DETACH && lpReserved == nullptr) {
        wt::overlay::Renderer::Instance().Shutdown();
        wt::admin::Engine::Instance().Shutdown();
        MH_Uninitialize();
    }
    return TRUE;
}
