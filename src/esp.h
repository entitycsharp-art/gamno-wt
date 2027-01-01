#pragma once

#include "config.h"
#include "resolver.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace wt::esp {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Mat4 {
    std::array<float, 16> m{};
};

enum class MissileCategory : uint8_t {
    AirToAir = 0,
    AirToSurface = 1
};

struct MissileEntry {
    Vec3 pos{};
    Vec3 vel{};
    float speedMs = 0.0f;
    float distM = 0.0f;
    MissileCategory category = MissileCategory::AirToSurface;
    bool guided = false;
    bool targetingMe = false;
    bool incomingThreat = false;
    bool isFriendly = false;
    bool isOwn = false;
    char name[48]{};
};

struct ShellEntry {
    Vec3 pos{};
    Vec3 vel{};
    float speedMs = 0.0f;
    float distM = 0.0f;
    float caliberMm = 0.0f;
    bool isFriendly = false;
    bool isOwn = false;
    char tag[24]{};
};

struct EspSettings {
    bool enabled = true;
    bool showAirToAir = true;
    bool showAirToSurface = true;
    bool showLockWarning = true;
    bool showLockOffscreenArrows = true;
    bool showMissileTrails = true;
    bool showFriendlyMissiles = true;
    float maxMissileDistM = 25000.0f;

    bool showShells = true;
    bool showShellTrails = true;
    bool showShellLabels = true;
    bool showFriendlyShells = true;
    float minShellCaliberMm = 0.0f;
    float maxShellDistM = 4000.0f;
};

struct EspFrameSnapshot {
    bool hasMatrix = false;
    Mat4 viewProj{};
    Vec3 camPos{};
    bool hasMyUnit = false;
    uint16_t myUnitId = 0xFFFFu;
    int8_t myTeam = -1;
    uint32_t aamCount = 0;
    uint32_t agsCount = 0;
    uint32_t lockedOnMeCount = 0;
    float nearestLockedDistM = 0.0f;
    uint32_t shellCount = 0;
    std::vector<MissileEntry> missiles;
    std::vector<ShellEntry> shells;
};

struct ProjectResult {
    bool inFront = false;
    bool onScreen = false;
    Vec2 screen{};
    Vec2 edgeDir{};
};

bool IsPlausibleVec3(const Vec3& v) noexcept;
bool IsMatrixValid(const Mat4& mat) noexcept;
ProjectResult ProjectWorldToScreen(
    const Vec3& world,
    const Mat4& viewProj,
    float viewportW,
    float viewportH) noexcept;

MissileCategory ClassifyMissile(
    bool bulletPropsValid,
    bool isAamFlag,
    const char* bulletType,
    bool aiAirOnly,
    bool aiGroundOnly,
    bool operated,
    bool hasLaser,
    bool isBeamRider,
    const char* missileName) noexcept;

bool IsGuidedThreatIncoming(
    const Vec3& missilePos,
    const Vec3& missileVel,
    const Vec3& targetPos) noexcept;

void FormatShortMissileName(const char* raw, char* out, std::size_t outSize) noexcept;
void FormatShortShellTag(const char* bulletType, float caliberMm, char* out, std::size_t outSize) noexcept;

void CollectSnapshot(
    const resolve::ResolvedTargets& targets,
    uintptr_t myUnit,
    const EspSettings& cfg,
    EspFrameSnapshot& outSnap) noexcept;

}
