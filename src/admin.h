#pragma once

#include "config.h"
#include "esp.h"
#include "resolver.h"

#include <atomic>
#include <cstdint>
#include <mutex>

namespace wt::admin {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct AdminSettings {
    bool freeCamRequested = false;
    float freeCamSpeed = config::kDefaultNormalSpeedUncalibrated;
    float freeCamTurboMult = config::kTurboMultiplierUncalibrated;
    float freeCamFovDeg = config::kDefaultFovDeg;
    esp::EspSettings esp{};
};

struct TelemetrySnapshot {
    bool hasGameContext = false;
    bool inHangar = false;
    bool hasMyUnit = false;
    bool freeCamActive = false;
    bool resolvedByPattern = false;
    bool hasEspMissiles = false;
    bool hasEspShells = false;
    bool hasViewMatrix = false;
    bool hasMouseHook = false;

    Vec3 freeCamPos{};
    float liveFreeCamSpeed = config::kDefaultNormalSpeedUncalibrated;
};

float ClampFovDeg(float fovDeg) noexcept;
float FovDegToWk(float fovDeg) noexcept;
float ClampSpeed(float speed) noexcept;

class Engine {
public:
    static Engine& Instance() noexcept;

    bool Initialize() noexcept;
    void Shutdown() noexcept;
    bool IsInitialized() const noexcept { return initialized_.load(std::memory_order_acquire); }

    void RequestUnload() noexcept { unloadRequested_.store(true, std::memory_order_release); }
    bool IsUnloadRequested() const noexcept { return unloadRequested_.load(std::memory_order_acquire); }

    void SetMenuInputBlocked(bool blocked) noexcept { menuBlocksGameInput_.store(blocked, std::memory_order_release); }
    bool IsMenuInputBlocked() const noexcept { return menuBlocksGameInput_.load(std::memory_order_acquire); }
    bool IsGameWindowFocused() const noexcept;

    AdminSettings GetSettings() const noexcept;
    void SetSettings(const AdminSettings& next) noexcept;
    TelemetrySnapshot GetTelemetry() const noexcept;
    esp::EspFrameSnapshot GetEspSnapshot() const;

    void QueueResetFreeCamView() noexcept;
    void QueueToggleFreeCam() noexcept;

private:
    Engine() = default;
    ~Engine() = default;

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    using InputUpdateFn = void(__fastcall*)(const void* stageEvt);
    using CreateFreeCamFn = void(__fastcall*)();
    using FreeCamDtorFn = void(__fastcall*)(void* self, int deletingFlag);
    using WinMouseUpdateFn = void(__fastcall*)(void* mouseObj);

    static void __fastcall HookInputUpdateScene(const void* stageEvt);
    static void __fastcall HookInputUpdateHangar(const void* stageEvt);
    static void __fastcall HookWinMouseUpdate(void* mouseObj);

    void OnGameFrameTick() noexcept;
    uintptr_t ReadGameContext() const noexcept;
    uintptr_t ReadMyUnit() const noexcept;
    bool IsInHangar() const noexcept;
    uintptr_t ReadFreeCamPtr(uintptr_t gameCtx) const noexcept;
    bool CanEnableFreeCam(uintptr_t gameCtx) const noexcept;

    void EnableFreeCam(uintptr_t gameCtx, const AdminSettings& cfg) noexcept;
    void DisableFreeCam(uintptr_t gameCtx) noexcept;
    void UpdateActiveFreeCam(uintptr_t freeCam, const AdminSettings& cfg) noexcept;
    void ProcessQueuedActions(uintptr_t gameCtx, const AdminSettings& cfg) noexcept;
    void PublishTelemetry(uintptr_t gameCtx, uintptr_t myUnit, uintptr_t freeCam) noexcept;

    resolve::ResolvedTargets resolved_{};
    InputUpdateFn origSceneUpdate_ = nullptr;
    InputUpdateFn origHangarUpdate_ = nullptr;
    WinMouseUpdateFn origWinMouseUpdate_ = nullptr;
    bool mouseHookInstalled_ = false;

    std::atomic<bool> initialized_{false};
    std::atomic<bool> shuttingDown_{false};
    std::atomic<bool> cleanupCompleted_{false};
    std::atomic<bool> unloadRequested_{false};
    std::atomic<bool> menuBlocksGameInput_{false};
    std::atomic<int32_t> inFlight_{0};

    mutable std::mutex stateMutex_;
    AdminSettings settings_{};
    TelemetrySnapshot telemetry_{};

    mutable std::mutex espMutex_;
    esp::EspFrameSnapshot espSnapshot_{};
    esp::EspFrameSnapshot espScratch_{};

    std::atomic<bool> reqResetCamView_{false};
    std::atomic<bool> reqToggleFreeCam_{false};

    bool toggleKeyWasDown_ = false;
    bool resetKeyWasDown_ = false;
    float lastAppliedFreeCamSpeed_ = config::kDefaultNormalSpeedUncalibrated;
    float lastAppliedFreeCamFov_ = config::kDefaultFovDeg;
};

}
