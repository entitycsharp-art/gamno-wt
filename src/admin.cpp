#include "admin.h"
#include "memory_utils.h"

#include <MinHook.h>
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace wt::admin {

namespace {

constexpr float kPi = 3.14159265358979323846f;

bool IsKeyDown(int vk) noexcept {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

bool IsPlausibleCoord(const Vec3& v) noexcept {
    constexpr float kMaxCoord = 250000.0f;
    return mem::IsFiniteFloat(v.x) && mem::IsFiniteFloat(v.y) && mem::IsFiniteFloat(v.z) &&
           std::fabs(v.x) < kMaxCoord && std::fabs(v.y) < kMaxCoord && std::fabs(v.z) < kMaxCoord;
}

}

float ClampFovDeg(float fovDeg) noexcept {
    if (!mem::IsFiniteFloat(fovDeg)) {
        return config::kDefaultFovDeg;
    }
    return std::clamp(fovDeg, config::kMinFovDeg, config::kMaxFovDeg);
}

float FovDegToWk(float fovDeg) noexcept {
    const float clamped = ClampFovDeg(fovDeg);
    const float halfRad = clamped * (kPi / 360.0f);
    const float t = std::tan(halfRad);
    if (!mem::IsFiniteFloat(t) || t <= 1e-4f) {
        return 1.0f;
    }
    return 1.0f / t;
}

float ClampSpeed(float speed) noexcept {
    if (!mem::IsFiniteFloat(speed)) {
        return config::kDefaultNormalSpeedUncalibrated;
    }
    return std::clamp(speed, config::kMinMoveSpeed, config::kMaxMoveSpeed);
}

Engine& Engine::Instance() noexcept {
    static Engine instance;
    return instance;
}

bool Engine::Initialize() noexcept {
    if (initialized_.load(std::memory_order_acquire)) {
        return true;
    }

    shuttingDown_.store(false, std::memory_order_release);
    cleanupCompleted_.store(false, std::memory_order_release);
    unloadRequested_.store(false, std::memory_order_release);
    toggleKeyWasDown_ = false;
    resetKeyWasDown_ = false;
    mouseHookInstalled_ = false;

    if (!resolve::ResolveAll(L"aces.exe", resolved_)) {
        if (!resolve::ResolveAll(nullptr, resolved_)) {
            return false;
        }
    }

    if (MH_CreateHook(
            reinterpret_cast<LPVOID>(resolved_.inputUpdateSceneEs),
            reinterpret_cast<LPVOID>(&Engine::HookInputUpdateScene),
            reinterpret_cast<LPVOID*>(&origSceneUpdate_)) != MH_OK) {
        return false;
    }

    if (MH_CreateHook(
            reinterpret_cast<LPVOID>(resolved_.inputUpdateHangarEs),
            reinterpret_cast<LPVOID>(&Engine::HookInputUpdateHangar),
            reinterpret_cast<LPVOID*>(&origHangarUpdate_)) != MH_OK) {
        MH_RemoveHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateSceneEs));
        return false;
    }

    if (resolved_.winMouseUpdate != config::kUnset) {
        if (MH_CreateHook(
                reinterpret_cast<LPVOID>(resolved_.winMouseUpdate),
                reinterpret_cast<LPVOID>(&Engine::HookWinMouseUpdate),
                reinterpret_cast<LPVOID*>(&origWinMouseUpdate_)) == MH_OK) {
            if (MH_EnableHook(reinterpret_cast<LPVOID>(resolved_.winMouseUpdate)) == MH_OK) {
                mouseHookInstalled_ = true;
            } else {
                MH_RemoveHook(reinterpret_cast<LPVOID>(resolved_.winMouseUpdate));
                origWinMouseUpdate_ = nullptr;
            }
        }
    }

    if (MH_EnableHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateSceneEs)) != MH_OK) {
        if (mouseHookInstalled_) {
            MH_DisableHook(reinterpret_cast<LPVOID>(resolved_.winMouseUpdate));
            MH_RemoveHook(reinterpret_cast<LPVOID>(resolved_.winMouseUpdate));
            mouseHookInstalled_ = false;
            origWinMouseUpdate_ = nullptr;
        }
        MH_RemoveHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateHangarEs));
        MH_RemoveHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateSceneEs));
        return false;
    }

    if (MH_EnableHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateHangarEs)) != MH_OK) {
        MH_DisableHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateSceneEs));
        if (mouseHookInstalled_) {
            MH_DisableHook(reinterpret_cast<LPVOID>(resolved_.winMouseUpdate));
            MH_RemoveHook(reinterpret_cast<LPVOID>(resolved_.winMouseUpdate));
            mouseHookInstalled_ = false;
            origWinMouseUpdate_ = nullptr;
        }
        MH_RemoveHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateHangarEs));
        MH_RemoveHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateSceneEs));
        return false;
    }

    initialized_.store(true, std::memory_order_release);
    return true;
}

void Engine::Shutdown() noexcept {
    if (!initialized_.exchange(false, std::memory_order_acq_rel)) {
        return;
    }

    shuttingDown_.store(true, std::memory_order_release);

    for (int i = 0; i < 100 && !cleanupCompleted_.load(std::memory_order_acquire); ++i) {
        Sleep(10);
    }

    if (mouseHookInstalled_ && resolved_.winMouseUpdate != config::kUnset) {
        MH_DisableHook(reinterpret_cast<LPVOID>(resolved_.winMouseUpdate));
    }
    if (resolved_.inputUpdateSceneEs != config::kUnset) {
        MH_DisableHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateSceneEs));
    }
    if (resolved_.inputUpdateHangarEs != config::kUnset) {
        MH_DisableHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateHangarEs));
    }

    for (int i = 0; i < 400 && inFlight_.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(5);
    }
    Sleep(50);

    origSceneUpdate_ = nullptr;
    origHangarUpdate_ = nullptr;
    origWinMouseUpdate_ = nullptr;

    if (mouseHookInstalled_ && resolved_.winMouseUpdate != config::kUnset) {
        MH_RemoveHook(reinterpret_cast<LPVOID>(resolved_.winMouseUpdate));
        mouseHookInstalled_ = false;
    }
    if (resolved_.inputUpdateSceneEs != config::kUnset) {
        MH_RemoveHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateSceneEs));
    }
    if (resolved_.inputUpdateHangarEs != config::kUnset) {
        MH_RemoveHook(reinterpret_cast<LPVOID>(resolved_.inputUpdateHangarEs));
    }
}

AdminSettings Engine::GetSettings() const noexcept {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return settings_;
}

void Engine::SetSettings(const AdminSettings& next) noexcept {
    std::lock_guard<std::mutex> lock(stateMutex_);
    settings_ = next;
    settings_.freeCamSpeed = ClampSpeed(settings_.freeCamSpeed);
    settings_.freeCamTurboMult = std::clamp(settings_.freeCamTurboMult, 1.0f, 20.0f);
    settings_.freeCamFovDeg = ClampFovDeg(settings_.freeCamFovDeg);
    settings_.esp.maxMissileDistM = std::clamp(settings_.esp.maxMissileDistM, 500.0f, 100000.0f);
    settings_.esp.maxShellDistM = std::clamp(settings_.esp.maxShellDistM, 100.0f, 25000.0f);
    settings_.esp.minShellCaliberMm = std::clamp(settings_.esp.minShellCaliberMm, 0.0f, 200.0f);
}

TelemetrySnapshot Engine::GetTelemetry() const noexcept {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return telemetry_;
}

esp::EspFrameSnapshot Engine::GetEspSnapshot() const {
    std::lock_guard<std::mutex> lock(espMutex_);
    return espSnapshot_;
}

void Engine::QueueResetFreeCamView() noexcept {
    reqResetCamView_.store(true, std::memory_order_release);
}

void Engine::QueueToggleFreeCam() noexcept {
    reqToggleFreeCam_.store(true, std::memory_order_release);
}

void __fastcall Engine::HookInputUpdateScene(const void* stageEvt) {
    Engine& self = Instance();
    self.inFlight_.fetch_add(1, std::memory_order_acq_rel);

    self.OnGameFrameTick();

    if (self.origSceneUpdate_) {
        self.origSceneUpdate_(stageEvt);
    }

    self.inFlight_.fetch_sub(1, std::memory_order_acq_rel);
}

void __fastcall Engine::HookInputUpdateHangar(const void* stageEvt) {
    Engine& self = Instance();
    self.inFlight_.fetch_add(1, std::memory_order_acq_rel);

    self.OnGameFrameTick();

    if (self.origHangarUpdate_) {
        self.origHangarUpdate_(stageEvt);
    }

    self.inFlight_.fetch_sub(1, std::memory_order_acq_rel);
}

void __fastcall Engine::HookWinMouseUpdate(void* mouseObj) {
    Engine& self = Instance();
    self.inFlight_.fetch_add(1, std::memory_order_acq_rel);

    if (self.menuBlocksGameInput_.load(std::memory_order_acquire) &&
        !self.shuttingDown_.load(std::memory_order_acquire)) {
        const auto objAddr = reinterpret_cast<uintptr_t>(mouseObj);
        if (mem::IsValidUserPtr(objAddr)) {
            *reinterpret_cast<uint8_t*>(objAddr + config::kWinMouseFirstDeltaFlagOffset) = 0;
        }
        self.inFlight_.fetch_sub(1, std::memory_order_acq_rel);
        return;
    }

    if (self.origWinMouseUpdate_) {
        self.origWinMouseUpdate_(mouseObj);
    }

    self.inFlight_.fetch_sub(1, std::memory_order_acq_rel);
}

bool Engine::IsGameWindowFocused() const noexcept {
    HWND fg = GetForegroundWindow();
    if (!fg) {
        return false;
    }
    DWORD fgPid = 0;
    GetWindowThreadProcessId(fg, &fgPid);
    return fgPid == GetCurrentProcessId();
}

uintptr_t Engine::ReadGameContext() const noexcept {
    if (resolved_.gameContextPtrAddr == config::kUnset) {
        return 0;
    }
    const uintptr_t ctx = *reinterpret_cast<const uintptr_t*>(resolved_.gameContextPtrAddr);
    return mem::IsValidUserPtr(ctx) ? ctx : 0;
}

uintptr_t Engine::ReadMyUnit() const noexcept {
    if (resolved_.myUnitPtrAddr == config::kUnset) {
        return 0;
    }
    const uintptr_t unit = *reinterpret_cast<const uintptr_t*>(resolved_.myUnitPtrAddr);
    return mem::IsValidUserPtr(unit) ? unit : 0;
}

bool Engine::IsInHangar() const noexcept {
    if (resolved_.inHangarFlagAddr == config::kUnset) {
        return false;
    }
    return *reinterpret_cast<const uint8_t*>(resolved_.inHangarFlagAddr) == 1;
}

uintptr_t Engine::ReadFreeCamPtr(uintptr_t gameCtx) const noexcept {
    if (!mem::IsValidUserPtr(gameCtx)) {
        return 0;
    }
    const uintptr_t ptr = *reinterpret_cast<const uintptr_t*>(gameCtx + resolved_.freeCamOffset);
    return mem::IsValidUserPtr(ptr) ? ptr : 0;
}

bool Engine::CanEnableFreeCam(uintptr_t gameCtx) const noexcept {
    if (!mem::IsValidUserPtr(gameCtx)) {
        return false;
    }
    if (IsInHangar()) {
        return true;
    }
    const uintptr_t flightCamMgr =
        *reinterpret_cast<const uintptr_t*>(gameCtx + config::kGameFlightCamMgrOffset);
    return mem::IsValidUserPtr(flightCamMgr);
}

void Engine::EnableFreeCam(uintptr_t gameCtx, const AdminSettings& cfg) noexcept {
    if (!CanEnableFreeCam(gameCtx)) {
        return;
    }
    if (ReadFreeCamPtr(gameCtx) != 0) {
        return;
    }

    const auto createFn = reinterpret_cast<CreateFreeCamFn>(resolved_.createDebugFreeCamera);
    if (!createFn) {
        return;
    }

    createFn();

    const uintptr_t freeCam = ReadFreeCamPtr(gameCtx);
    if (!freeCam) {
        return;
    }

    *reinterpret_cast<uint8_t*>(freeCam + config::kFreeCamUseHumanFlagOffset) = 0;

    const uintptr_t driver = *reinterpret_cast<const uintptr_t*>(freeCam + config::kFreeCamDriverOffset);
    if (mem::IsValidUserPtr(driver)) {
        const float normalSpeed = ClampSpeed(cfg.freeCamSpeed);
        const float turboSpeed = ClampSpeed(normalSpeed * cfg.freeCamTurboMult);
        *reinterpret_cast<float*>(driver + config::kDriverMoveSpeedOffset) = normalSpeed;
        *reinterpret_cast<float*>(driver + config::kDriverTurboSpeedOffset) = turboSpeed;
        *reinterpret_cast<uint32_t*>(driver + config::kDriverMoveFlagsOffset) = 0;
        lastAppliedFreeCamSpeed_ = normalSpeed;
    }

    lastAppliedFreeCamFov_ = ClampFovDeg(cfg.freeCamFovDeg);
    const float wk = FovDegToWk(lastAppliedFreeCamFov_);
    *reinterpret_cast<float*>(freeCam + config::kFreeCamBaseWkOffset) = wk;
    *reinterpret_cast<float*>(freeCam + config::kFreeCamCurrentWkOffset) = wk;
    *reinterpret_cast<float*>(freeCam + config::kFreeCamTargetWkOffset) = wk;
}

void Engine::DisableFreeCam(uintptr_t gameCtx) noexcept {
    const uintptr_t freeCam = ReadFreeCamPtr(gameCtx);
    if (!freeCam) {
        return;
    }

    const uintptr_t driver = *reinterpret_cast<const uintptr_t*>(freeCam + config::kFreeCamDriverOffset);
    if (mem::IsValidUserPtr(driver)) {
        *reinterpret_cast<uint32_t*>(driver + config::kDriverMoveFlagsOffset) = 0;
    }

    const uintptr_t vtable = *reinterpret_cast<const uintptr_t*>(freeCam);
    if (!mem::IsValidUserPtr(vtable) || !mem::IsInsideModule(vtable, sizeof(uintptr_t), resolved_.module)) {
        return;
    }

    const uintptr_t dtorAddr = *reinterpret_cast<const uintptr_t*>(vtable);
    if (!mem::IsValidUserPtr(dtorAddr) || !mem::IsInsideSpan(dtorAddr, 1, resolved_.module.text)) {
        return;
    }

    *reinterpret_cast<uintptr_t*>(gameCtx + resolved_.freeCamOffset) = 0;
    const auto dtor = reinterpret_cast<FreeCamDtorFn>(dtorAddr);
    dtor(reinterpret_cast<void*>(freeCam), 1);
}

void Engine::UpdateActiveFreeCam(uintptr_t freeCam, const AdminSettings& cfg) noexcept {
    const uintptr_t driver = *reinterpret_cast<const uintptr_t*>(freeCam + config::kFreeCamDriverOffset);
    if (!mem::IsValidUserPtr(driver)) {
        return;
    }

    *reinterpret_cast<uint8_t*>(freeCam + config::kFreeCamUseHumanFlagOffset) = 0;

    if (std::fabs(cfg.freeCamSpeed - lastAppliedFreeCamSpeed_) > 0.01f) {
        const float nextSpd = ClampSpeed(cfg.freeCamSpeed);
        *reinterpret_cast<float*>(driver + config::kDriverMoveSpeedOffset) = nextSpd;
        lastAppliedFreeCamSpeed_ = nextSpd;
    }

    const float liveSpeed = ClampSpeed(*reinterpret_cast<const float*>(driver + config::kDriverMoveSpeedOffset));
    *reinterpret_cast<float*>(driver + config::kDriverMoveSpeedOffset) = liveSpeed;
    *reinterpret_cast<float*>(driver + config::kDriverTurboSpeedOffset) =
        ClampSpeed(liveSpeed * cfg.freeCamTurboMult);
    lastAppliedFreeCamSpeed_ = liveSpeed;

    if (std::fabs(cfg.freeCamFovDeg - lastAppliedFreeCamFov_) > 0.05f) {
        lastAppliedFreeCamFov_ = ClampFovDeg(cfg.freeCamFovDeg);
        *reinterpret_cast<float*>(freeCam + config::kFreeCamTargetWkOffset) = FovDegToWk(lastAppliedFreeCamFov_);
    }

    const bool inputAllowed = IsGameWindowFocused() && !menuBlocksGameInput_.load(std::memory_order_acquire);
    if (!inputAllowed) {
        *reinterpret_cast<uint32_t*>(driver + config::kDriverMoveFlagsOffset) = 0;
        return;
    }

    uint32_t flags = 0;
    if (IsKeyDown(config::kKeyForward)) {
        flags |= config::kMoveForward;
    }
    if (IsKeyDown(config::kKeyBackward)) {
        flags |= config::kMoveBackward;
    }
    if (IsKeyDown(config::kKeyLeft)) {
        flags |= config::kMoveLeft;
    }
    if (IsKeyDown(config::kKeyRight)) {
        flags |= config::kMoveRight;
    }
    if (IsKeyDown(config::kKeyWorldUp)) {
        flags |= config::kMoveWorldUp;
    }
    if (IsKeyDown(config::kKeyWorldDown)) {
        flags |= config::kMoveWorldDown;
    }
    if (IsKeyDown(config::kKeyLocalUp)) {
        flags |= config::kMoveLocalUp;
    }
    if (IsKeyDown(config::kKeyLocalDown)) {
        flags |= config::kMoveLocalDown;
    }
    if (IsKeyDown(config::kKeyTurbo)) {
        flags |= config::kMoveTurbo;
    }
    if (IsKeyDown(config::kKeyRollLeft)) {
        flags |= config::kMoveRollLeft;
    }
    if (IsKeyDown(config::kKeyRollRight)) {
        flags |= config::kMoveRollRight;
    }
    *reinterpret_cast<uint32_t*>(driver + config::kDriverMoveFlagsOffset) = flags;

    bool fovChanged = false;
    if (IsKeyDown(config::kKeyFovZoomIn)) {
        lastAppliedFreeCamFov_ = ClampFovDeg(lastAppliedFreeCamFov_ - config::kFovStepDegPerTickUncalibrated);
        fovChanged = true;
    }
    if (IsKeyDown(config::kKeyFovZoomOut)) {
        lastAppliedFreeCamFov_ = ClampFovDeg(lastAppliedFreeCamFov_ + config::kFovStepDegPerTickUncalibrated);
        fovChanged = true;
    }

    const bool resetDown = IsKeyDown(config::kKeyResetView);
    if (resetDown && !resetKeyWasDown_) {
        lastAppliedFreeCamFov_ = config::kDefaultFovDeg;
        *reinterpret_cast<float*>(driver + config::kDriverRollOffset) = 0.0f;
        *reinterpret_cast<float*>(driver + config::kDriverRollVelOffset) = 0.0f;
        fovChanged = true;
    }
    resetKeyWasDown_ = resetDown;

    if (fovChanged) {
        *reinterpret_cast<float*>(freeCam + config::kFreeCamTargetWkOffset) = FovDegToWk(lastAppliedFreeCamFov_);
        std::lock_guard<std::mutex> lock(stateMutex_);
        settings_.freeCamFovDeg = lastAppliedFreeCamFov_;
    }
}

void Engine::ProcessQueuedActions(uintptr_t gameCtx, const AdminSettings& cfg) noexcept {
    if (reqToggleFreeCam_.exchange(false, std::memory_order_acq_rel) && gameCtx != 0) {
        if (ReadFreeCamPtr(gameCtx) != 0) {
            DisableFreeCam(gameCtx);
        } else {
            EnableFreeCam(gameCtx, cfg);
        }
    }

    if (reqResetCamView_.exchange(false, std::memory_order_acq_rel) && gameCtx != 0) {
        const uintptr_t freeCam = ReadFreeCamPtr(gameCtx);
        if (freeCam != 0) {
            const uintptr_t driver = *reinterpret_cast<const uintptr_t*>(freeCam + config::kFreeCamDriverOffset);
            if (mem::IsValidUserPtr(driver)) {
                *reinterpret_cast<float*>(driver + config::kDriverRollOffset) = 0.0f;
                *reinterpret_cast<float*>(driver + config::kDriverRollVelOffset) = 0.0f;
            }
            lastAppliedFreeCamFov_ = config::kDefaultFovDeg;
            *reinterpret_cast<float*>(freeCam + config::kFreeCamTargetWkOffset) = FovDegToWk(lastAppliedFreeCamFov_);
            std::lock_guard<std::mutex> lock(stateMutex_);
            settings_.freeCamFovDeg = lastAppliedFreeCamFov_;
        }
    }
}

void Engine::PublishTelemetry(uintptr_t gameCtx, uintptr_t myUnit, uintptr_t freeCam) noexcept {
    TelemetrySnapshot snap{};
    snap.hasGameContext = gameCtx != 0;
    snap.inHangar = IsInHangar();
    snap.hasMyUnit = myUnit != 0;
    snap.freeCamActive = freeCam != 0;
    snap.resolvedByPattern = resolved_.resolvedByPattern;
    snap.hasEspMissiles =
        resolved_.entityManagerAddr != config::kUnset && resolved_.rocketListIndexAddr != config::kUnset;
    snap.hasEspShells =
        resolved_.entityManagerAddr != config::kUnset && resolved_.bulletListIndexAddr != config::kUnset;
    snap.hasViewMatrix = resolved_.viewMatrixAddr != config::kUnset;
    snap.hasMouseHook = mouseHookInstalled_;

    if (freeCam != 0) {
        const uintptr_t driver = *reinterpret_cast<const uintptr_t*>(freeCam + config::kFreeCamDriverOffset);
        if (mem::IsValidUserPtr(driver)) {
            Vec3 camPos{};
            std::memcpy(&camPos, reinterpret_cast<const void*>(driver + config::kDriverCamPosOffset), sizeof(camPos));
            if (IsPlausibleCoord(camPos)) {
                snap.freeCamPos = camPos;
            }
            const float spd = *reinterpret_cast<const float*>(driver + config::kDriverMoveSpeedOffset);
            snap.liveFreeCamSpeed = ClampSpeed(spd);
        }
    }

    std::lock_guard<std::mutex> lock(stateMutex_);
    telemetry_ = snap;
    settings_.freeCamRequested = snap.freeCamActive;
    if (snap.freeCamActive) {
        settings_.freeCamSpeed = snap.liveFreeCamSpeed;
    }
}

void Engine::OnGameFrameTick() noexcept {
    const uintptr_t gameCtx = ReadGameContext();
    const uintptr_t myUnit = ReadMyUnit();

    if (shuttingDown_.load(std::memory_order_acquire)) {
        if (gameCtx != 0) {
            DisableFreeCam(gameCtx);
        }
        {
            std::lock_guard<std::mutex> lock(espMutex_);
            espSnapshot_ = {};
        }
        cleanupCompleted_.store(true, std::memory_order_release);
        return;
    }

    if (gameCtx == 0) {
        toggleKeyWasDown_ = false;
        resetKeyWasDown_ = false;
        {
            std::lock_guard<std::mutex> lock(espMutex_);
            espSnapshot_ = {};
        }
        PublishTelemetry(0, 0, 0);
        return;
    }

    const AdminSettings cfg = GetSettings();

    const bool inputAllowed = IsGameWindowFocused() && !menuBlocksGameInput_.load(std::memory_order_acquire);
    const bool toggleDown = inputAllowed && IsKeyDown(config::kKeyToggleFreecam);
    if (toggleDown && !toggleKeyWasDown_) {
        if (ReadFreeCamPtr(gameCtx) != 0) {
            DisableFreeCam(gameCtx);
        } else {
            EnableFreeCam(gameCtx, cfg);
        }
    }
    toggleKeyWasDown_ = toggleDown;

    ProcessQueuedActions(gameCtx, cfg);

    const uintptr_t freeCam = ReadFreeCamPtr(gameCtx);
    if (freeCam != 0) {
        UpdateActiveFreeCam(freeCam, cfg);
    } else {
        resetKeyWasDown_ = false;
    }

    if (!IsInHangar() && cfg.esp.enabled) {
        esp::CollectSnapshot(resolved_, myUnit, cfg.esp, espScratch_);
        std::lock_guard<std::mutex> lock(espMutex_);
        espSnapshot_.hasMatrix = espScratch_.hasMatrix;
        espSnapshot_.viewProj = espScratch_.viewProj;
        espSnapshot_.camPos = espScratch_.camPos;
        espSnapshot_.hasMyUnit = espScratch_.hasMyUnit;
        espSnapshot_.myUnitId = espScratch_.myUnitId;
        espSnapshot_.myTeam = espScratch_.myTeam;
        espSnapshot_.aamCount = espScratch_.aamCount;
        espSnapshot_.agsCount = espScratch_.agsCount;
        espSnapshot_.lockedOnMeCount = espScratch_.lockedOnMeCount;
        espSnapshot_.nearestLockedDistM = espScratch_.nearestLockedDistM;
        espSnapshot_.shellCount = espScratch_.shellCount;
        espSnapshot_.missiles = espScratch_.missiles;
        espSnapshot_.shells = espScratch_.shells;
    } else {
        std::lock_guard<std::mutex> lock(espMutex_);
        espSnapshot_ = {};
    }

    PublishTelemetry(gameCtx, myUnit, freeCam);
}

}
