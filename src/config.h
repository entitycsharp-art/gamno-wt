#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace wt::config {

inline constexpr uintptr_t kUnset = ~static_cast<uintptr_t>(0);

inline constexpr const char* kVerifiedBuildTag =
    "War Thunder live 2.63.0.54 (aces_dump_SCY.exe, MD5 9a68ef887b26add5160036526205a955)";

inline constexpr uintptr_t kRvaGameContext = 0x8057348;
inline constexpr uintptr_t kRvaMyUnit = 0x80593C0;
inline constexpr uintptr_t kRvaInHangar = 0x8041E7B;
inline constexpr uintptr_t kRvaEntityManager = 0x8184B18;
inline constexpr uintptr_t kRvaRocketListIndexPtr = 0x8030188;
inline constexpr uintptr_t kRvaBulletListIndexPtr = 0x802EEA0;
inline constexpr uintptr_t kRvaBulletPropsPosTable = 0x8044768;
inline constexpr uintptr_t kRvaBulletPropsNegTable = 0x80447D0;
inline constexpr uintptr_t kRvaViewMatrix = 0x80AEB48;
inline constexpr uintptr_t kRvaRenderCamPos = 0x80AEBF8;

inline constexpr uintptr_t kRvaInputUpdateSceneEs = 0x336530;
inline constexpr uintptr_t kRvaInputUpdateHangarEs = 0x336420;
inline constexpr uintptr_t kRvaCreateDebugFreeCamera = 0x9219F0;
inline constexpr uintptr_t kRvaMyUnitAnchor = 0x285120;
inline constexpr uintptr_t kRvaRocketQueryCaller = 0x113DAD0;
inline constexpr uintptr_t kRvaBulletQueryCaller = 0x94FF80;
inline constexpr uintptr_t kRvaBulletPropsAnchor = 0x65D3CF;
inline constexpr uintptr_t kRvaViewMatrixWriter = 0x1BFE5CD;
inline constexpr uintptr_t kRvaWinMouseUpdate = 0x59B55C0;

inline constexpr std::size_t kScenePrologueLen = 15;
inline constexpr std::size_t kHangarPrologueLen = 14;

inline constexpr std::array<uint8_t, kScenePrologueLen> kSceneExpectedPrologue = {
    0x56, 0x48, 0x83, 0xEC, 0x60, 0x0F, 0x29, 0x7C,
    0x24, 0x50, 0x0F, 0x29, 0x74, 0x24, 0x40
};

inline constexpr std::array<uint8_t, kHangarPrologueLen> kHangarExpectedPrologue = {
    0x48, 0x83, 0xEC, 0x48, 0x0F, 0x29, 0x74, 0x24,
    0x30, 0xF3, 0x0F, 0x10, 0x71, 0x0C
};

inline constexpr const char* kSigInputUpdateSceneEs =
    "56 48 83 EC 60 0F 29 7C 24 ? 0F 29 74 24 ? F3 0F 10 71";

inline constexpr const char* kSigInputUpdateHangarEs =
    "48 83 EC 48 0F 29 74 24 ? F3 0F 10 71 ? 48 8B 05";

inline constexpr const char* kSigCreateDebugFreeCamera =
    "41 57 41 56 56 57 55 53 48 81 EC 98 00 00 00 C7 05";

inline constexpr const char* kSigMyUnitAnchor =
    "41 57 41 56 41 55 41 54 56 57 53 48 83 EC 20 48 8B 05 ? ? ? ? 31 F6";

inline constexpr const char* kSigRocketQueryCaller =
    "48 83 EC 68 48 C7 44 24 30 00 00 00 00 F3 0F 11 4C 24 2C 48 89 4C 24 50 48 8D 44 24 2C 48 89 44 24 58";

inline constexpr const char* kSigBulletQueryCaller =
    "48 83 EC 58 48 C7 44 24 28 00 00 00 00 F3 0F 11 44 24 24 48 8D 44 24 28 48 89 44 24 38 48 8D 44 24 24";

inline constexpr const char* kSigBulletPropsAnchor =
    "8B 41 3C 85 C0 48 8D 0D ? ? ? ? 4C 8D 05 ? ? ? ? 4C 0F 48 C1 41 89 C2 41 81 E2 FF FF FF 7F";

inline constexpr const char* kSigViewMatrixWriter =
    "0F 10 55 00 0F 10 5D 10 0F 10 65 20 0F 10 6D 30 0F 11 2D ? ? ? ? 0F 11 25 ? ? ? ? 0F 11 1D ? ? ? ? 0F 11 15";

inline constexpr const char* kSigWinMouseUpdate =
    "56 57 55 53 48 83 EC 38 48 89 CE 80 3D ? ? ? ? 00 75 1B 80 BE 58 06 00 00 00 74 12";

inline constexpr std::size_t kHangarGameCtxMovOffset = 0x0E;
inline constexpr std::size_t kHangarFreeCamFieldMovOffset = 0x15;
inline constexpr std::size_t kMyUnitAnchorMovOffset = 0x0F;
inline constexpr std::size_t kCreateFreeCamInHangarScanLimit = 0x280;

inline constexpr std::size_t kRocketCallerQueryIdMovOffset = 0x4C;
inline constexpr std::size_t kRocketCallerEntMgrLeaOffset = 0x52;
inline constexpr std::size_t kBulletCallerQueryIdMovOffset = 0x47;
inline constexpr std::size_t kBulletCallerEntMgrLeaOffset = 0x4D;
inline constexpr std::size_t kBulletPropsNegLeaOffset = 0x05;
inline constexpr std::size_t kBulletPropsPosLeaOffset = 0x0C;
inline constexpr std::size_t kViewMatrixWriterMovups0Offset = 0x25;
inline constexpr std::size_t kViewMatrixToRenderCamPosDelta = 0xB0;

inline constexpr std::size_t kWinMouseFirstDeltaFlagOffset = 0x65E;

inline constexpr std::size_t kGameFreeCamOffset = 0x3E8;
inline constexpr std::size_t kGameFlightCamMgrOffset = 0x400;
inline constexpr std::size_t kGameCameraContOffset = 0x670;

inline constexpr std::size_t kFreeCamDriverOffset = 0x10;
inline constexpr std::size_t kFreeCamUseHumanFlagOffset = 0x18;
inline constexpr std::size_t kFreeCamBaseWkOffset = 0x1C;
inline constexpr std::size_t kFreeCamCurrentWkOffset = 0x20;
inline constexpr std::size_t kFreeCamTargetWkOffset = 0x24;

inline constexpr std::size_t kDriverMoveSpeedOffset = 0x14;
inline constexpr std::size_t kDriverTurboSpeedOffset = 0x18;
inline constexpr std::size_t kDriverMoveFlagsOffset = 0x34;
inline constexpr std::size_t kDriverCamPosOffset = 0x5C;
inline constexpr std::size_t kDriverRollOffset = 0xC4;
inline constexpr std::size_t kDriverRollVelOffset = 0xD0;

inline constexpr std::size_t kEcsArchetypesBaseOffset = 0x180;
inline constexpr std::size_t kEcsQueriesBaseOffset = 0x590;
inline constexpr std::size_t kEcsQueryEntrySize = 0x40;
inline constexpr std::size_t kEcsArchetypeSize = 0x20;
inline constexpr std::size_t kEcsChunkSize = 0x10;

inline constexpr std::size_t kUnitIdWordOffset = 0x08;
inline constexpr uint16_t kUnitIdMask = 0x7FFu;
inline constexpr std::size_t kUnitPositionOffset = 0xC70;
inline constexpr std::size_t kUnitTeamNumOffset = 0xF88;

inline constexpr std::size_t kRocketPropsIdOffset = 0x50;
inline constexpr std::size_t kRocketOwnerUnitRefOffset = 0x58;
inline constexpr std::size_t kRocketSimPosOffset = 0x294;
inline constexpr std::size_t kRocketPositionOffset = 0x310;
inline constexpr std::size_t kRocketVelocityOffset = 0x32C;
inline constexpr std::size_t kRocketOwnerTeamOffset = 0x540;
inline constexpr std::size_t kRocketGuidancePtrOffset = 0x718;
inline constexpr std::size_t kRocketPropsPtrOffset = 0x7B0;

inline constexpr std::size_t kGuidanceTargetStateOffset = 0x80;
inline constexpr std::size_t kGuidanceTargetIdOffset = 0x84;
inline constexpr uint32_t kGuidanceUnitTargetTag = 0xFFFF0000u;

inline constexpr std::size_t kRocketPropsAltNamePtrOffset = 0x10;
inline constexpr std::size_t kRocketPropsAltNameLenOffset = 0x20;
inline constexpr std::size_t kRocketPropsPathNameOffset = 0x50;
inline constexpr std::size_t kRocketPropsBulletNameOffset = 0x58;
inline constexpr std::size_t kRocketPropsOperatedOffset = 0x84;
inline constexpr std::size_t kRocketPropsIsBeamRiderOffset = 0x11C;
inline constexpr std::size_t kRocketPropsHasLaserOffset = 0x190;
inline constexpr std::size_t kRocketPropsAiGroundOnlyOffset = 0x5F4;
inline constexpr std::size_t kRocketPropsAiAirOnlyOffset = 0x5F5;
inline constexpr std::size_t kRocketPropsIsGuidedOffset = 0x7D4;

inline constexpr std::size_t kBulletStructStride = 0x408;
inline constexpr std::size_t kBulletPropsIdOffset = 0x10;
inline constexpr std::size_t kBulletOwnerUnitRefOffset = 0x18;
inline constexpr std::size_t kBulletFlagsOffset = 0x15A;
inline constexpr uint8_t kBulletFlagExpired = 0x04u;
inline constexpr std::size_t kBulletPositionOffset = 0x168;
inline constexpr std::size_t kBulletVelocityOffset = 0x174;
inline constexpr std::size_t kBulletPropsPtrOffset = 0x1D8;

inline constexpr std::size_t kBulletPropsNameOffset = 0x08;
inline constexpr std::size_t kBulletPropsTypeOffset = 0x10;
inline constexpr std::size_t kBulletPropsCaliberOffset = 0x1C;
inline constexpr std::size_t kBulletPropsSpeedOffset = 0x20;
inline constexpr std::size_t kBulletPropsIsAamOffset = 0x7C;

inline constexpr std::size_t kMaxEspMissiles = 256;
inline constexpr std::size_t kMaxEspShells = 512;
inline constexpr std::size_t kMaxEcsArchetypesPerQuery = 512;
inline constexpr std::size_t kMaxEcsChunksPerArchetype = 512;
inline constexpr std::size_t kMaxEcsEntitiesPerChunk = 8192;

inline constexpr uint32_t kMoveForward = 0x001u;
inline constexpr uint32_t kMoveBackward = 0x002u;
inline constexpr uint32_t kMoveLeft = 0x004u;
inline constexpr uint32_t kMoveRight = 0x008u;
inline constexpr uint32_t kMoveWorldUp = 0x010u;
inline constexpr uint32_t kMoveWorldDown = 0x020u;
inline constexpr uint32_t kMoveLocalUp = 0x040u;
inline constexpr uint32_t kMoveLocalDown = 0x080u;
inline constexpr uint32_t kMoveTurbo = 0x100u;
inline constexpr uint32_t kMoveRollLeft = 0x200u;
inline constexpr uint32_t kMoveRollRight = 0x400u;

inline constexpr int kKeyToggleMenu = 0x2D;
inline constexpr int kKeyToggleFreecam = 'T';
inline constexpr int kKeyUnload = 0x23;
inline constexpr int kKeyForward = 'W';
inline constexpr int kKeyBackward = 'S';
inline constexpr int kKeyLeft = 'A';
inline constexpr int kKeyRight = 'D';
inline constexpr int kKeyWorldUp = 0x20;
inline constexpr int kKeyWorldDown = 0xA2;
inline constexpr int kKeyLocalUp = 'E';
inline constexpr int kKeyLocalDown = 'Q';
inline constexpr int kKeyTurbo = 0xA0;
inline constexpr int kKeyRollLeft = 0xDB;
inline constexpr int kKeyRollRight = 0xDD;
inline constexpr int kKeyResetView = 'R';
inline constexpr int kKeyFovZoomIn = 0x21;
inline constexpr int kKeyFovZoomOut = 0x22;

inline constexpr float kDefaultNormalSpeedUncalibrated = 25.0f;
inline constexpr float kTurboMultiplierUncalibrated = 5.0f;
inline constexpr float kMinMoveSpeed = 0.01f;
inline constexpr float kMaxMoveSpeed = 10000.0f;
inline constexpr float kMinFovDeg = 10.0f;
inline constexpr float kMaxFovDeg = 120.0f;
inline constexpr float kDefaultFovDeg = 90.0f;
inline constexpr float kFovStepDegPerTickUncalibrated = 0.8f;

}
