#include "esp.h"
#include "memory_utils.h"

#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace wt::esp {

namespace {

bool SafeCopyBytes(uintptr_t addr, void* dst, std::size_t size) noexcept {
    if (!mem::IsValidUserPtr(addr) || !dst || size == 0) {
        return false;
    }
    __try {
        std::memcpy(dst, reinterpret_cast<const void*>(addr), size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template <typename T>
bool SafeRead(uintptr_t addr, T& out) noexcept {
    return SafeCopyBytes(addr, &out, sizeof(T));
}

bool SafeReadCString(uintptr_t ptr, char* out, std::size_t outSize) noexcept {
    if (!out || outSize == 0) {
        return false;
    }
    out[0] = '\0';
    if (!mem::IsValidUserPtr(ptr)) {
        return false;
    }
    __try {
        const auto* src = reinterpret_cast<const char*>(ptr);
        std::size_t i = 0;
        while (i + 1 < outSize) {
            const char c = src[i];
            if (c == '\0') {
                break;
            }
            if (static_cast<unsigned char>(c) < 0x20u || static_cast<unsigned char>(c) > 0x7Eu) {
                out[0] = '\0';
                return false;
            }
            out[i] = c;
            ++i;
        }
        out[i] = '\0';
        return i > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = '\0';
        return false;
    }
}

bool ContainsAsciiICase(const char* haystack, const char* needle) noexcept {
    if (!haystack || !needle || haystack[0] == '\0' || needle[0] == '\0') {
        return false;
    }
    const std::size_t nLen = std::strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        std::size_t i = 0;
        while (i < nLen && p[i] != '\0') {
            const auto a = static_cast<unsigned char>(p[i]);
            const auto b = static_cast<unsigned char>(needle[i]);
            if (std::tolower(a) != std::tolower(b)) {
                break;
            }
            ++i;
        }
        if (i == nLen) {
            return true;
        }
    }
    return false;
}

bool MatchesAnyTokenICase(const char* text, const char* const* tokens, std::size_t count) noexcept {
    if (!text || text[0] == '\0') {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (ContainsAsciiICase(text, tokens[i])) {
            return true;
        }
    }
    return false;
}

float Vec3Distance(const Vec3& a, const Vec3& b) noexcept {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    return mem::IsFiniteFloat(d2) && d2 >= 0.0f ? std::sqrt(d2) : 0.0f;
}

float Vec3Length(const Vec3& v) noexcept {
    const float l2 = v.x * v.x + v.y * v.y + v.z * v.z;
    return mem::IsFiniteFloat(l2) && l2 >= 0.0f ? std::sqrt(l2) : 0.0f;
}

uintptr_t LookupBulletPropsById(
    const resolve::ResolvedTargets& targets,
    int32_t propsId) noexcept {
    if (propsId == -1 ||
        targets.bulletPropsPosTableAddr == config::kUnset ||
        targets.bulletPropsNegTableAddr == config::kUnset) {
        return 0;
    }

    const uintptr_t tableAddr =
        propsId < 0 ? targets.bulletPropsNegTableAddr : targets.bulletPropsPosTableAddr;
    const uint32_t masked = static_cast<uint32_t>(propsId) & 0x7FFFFFFFu;
    const uint32_t bucketIdx = masked >> 27;
    if (bucketIdx >= 12u) {
        return 0;
    }

    uint32_t totalCount = 0;
    if (!SafeRead(tableAddr + 0x60, totalCount) || masked >= totalCount) {
        return 0;
    }

    const uint32_t elemIdx = static_cast<uint32_t>(propsId) & 0x7FFFFFFu;
    const uint32_t bucketCap = 128u << bucketIdx;
    if (elemIdx >= bucketCap) {
        return 0;
    }

    uintptr_t bucketPtr = 0;
    if (!SafeRead(tableAddr + static_cast<uintptr_t>(bucketIdx) * 8u, bucketPtr) ||
        !mem::IsValidUserPtr(bucketPtr)) {
        return 0;
    }

    uintptr_t propsPtr = 0;
    if (!SafeRead(bucketPtr + static_cast<uintptr_t>(elemIdx) * 8u, propsPtr) ||
        !mem::IsValidUserPtr(propsPtr)) {
        return 0;
    }
    return propsPtr;
}

template <typename Fn>
void WalkTwoComponentEcsQuery(
    uintptr_t entityMgrAddr,
    uintptr_t queryIdAddr,
    Fn&& onChunk) noexcept {
    if (entityMgrAddr == config::kUnset || queryIdAddr == config::kUnset) {
        return;
    }

    uint32_t queryId = 0xFFFFFFFFu;
    if (!SafeRead(queryIdAddr, queryId) || queryId == 0xFFFFFFFFu) {
        return;
    }

    uintptr_t queriesBase = 0;
    uintptr_t archetypesBase = 0;
    if (!SafeRead(entityMgrAddr + config::kEcsQueriesBaseOffset, queriesBase) ||
        !SafeRead(entityMgrAddr + config::kEcsArchetypesBaseOffset, archetypesBase) ||
        !mem::IsValidUserPtr(queriesBase) ||
        !mem::IsValidUserPtr(archetypesBase)) {
        return;
    }

    const uintptr_t qEntry =
        queriesBase + (static_cast<uintptr_t>(queryId & 0xFFFFFFu) << 6);

    uint8_t rwCount = 0;
    uint8_t roCount = 0;
    uint16_t archCount = 0;
    if (!SafeRead(qEntry + 0, rwCount) ||
        !SafeRead(qEntry + 1, roCount) ||
        !SafeRead(qEntry + 2, archCount)) {
        return;
    }

    const uint32_t compCount = static_cast<uint32_t>(rwCount) + static_cast<uint32_t>(roCount);
    if (archCount == 0 || archCount > config::kMaxEcsArchetypesPerQuery ||
        compCount < 2u || compCount > 64u) {
        return;
    }

    uintptr_t archIndicesAddr = qEntry + 4;
    if (archCount > 9u) {
        if (!SafeRead(qEntry + 8, archIndicesAddr) || !mem::IsValidUserPtr(archIndicesAddr)) {
            return;
        }
    }

    const uint32_t totalOffsets = compCount * static_cast<uint32_t>(archCount);
    uintptr_t compOffsetsAddr = qEntry + 24;
    if (totalOffsets > 16u) {
        if (!SafeRead(qEntry + 24, compOffsetsAddr) || !mem::IsValidUserPtr(compOffsetsAddr)) {
            return;
        }
    }

    for (uint32_t a = 0; a < archCount; ++a) {
        uint16_t archIdx = 0;
        if (!SafeRead(archIndicesAddr + static_cast<uintptr_t>(a) * 2u, archIdx)) {
            break;
        }

        const uintptr_t arch =
            archetypesBase + static_cast<uintptr_t>(archIdx) * config::kEcsArchetypeSize;

        uint32_t totalEnts = 0;
        if (!SafeRead(arch + 16, totalEnts) || totalEnts == 0) {
            continue;
        }

        uint16_t off0 = 0xFFFFu;
        uint16_t off1 = 0xFFFFu;
        const uintptr_t offRow = compOffsetsAddr + static_cast<uintptr_t>(a * compCount) * 2u;
        if (!SafeRead(offRow, off0) || !SafeRead(offRow + 2, off1) ||
            off0 == 0xFFFFu || off1 == 0xFFFFu) {
            continue;
        }

        uint8_t multiChunk = 0;
        if (!SafeRead(arch + 15, multiChunk)) {
            continue;
        }

        uint32_t chunkCount = 1u;
        uintptr_t chunkBase = arch;
        if (multiChunk != 0) {
            uint16_t cnt16 = 0;
            if (!SafeRead(arch + 8, cnt16) || !SafeRead(arch, chunkBase) ||
                !mem::IsValidUserPtr(chunkBase)) {
                continue;
            }
            chunkCount = std::min<uint32_t>(cnt16, static_cast<uint32_t>(config::kMaxEcsChunksPerArchetype));
        }

        for (uint32_t c = 0; c < chunkCount; ++c) {
            const uintptr_t chunk = chunkBase + static_cast<uintptr_t>(c) * config::kEcsChunkSize;
            uint32_t entCount = 0;
            uint8_t shift = 0;
            uintptr_t chunkData = 0;
            if (!SafeRead(chunk + 8, entCount) || entCount == 0) {
                continue;
            }
            if (!SafeRead(chunk + 12, shift) || shift > 20u ||
                !SafeRead(chunk, chunkData) || !mem::IsValidUserPtr(chunkData)) {
                continue;
            }

            const uint32_t clampedEnts =
                std::min<uint32_t>(entCount, static_cast<uint32_t>(config::kMaxEcsEntitiesPerChunk));
            const uintptr_t comp0Base = chunkData + (static_cast<uintptr_t>(off0) << shift);
            const uintptr_t comp1Base = chunkData + (static_cast<uintptr_t>(off1) << shift);
            if (!mem::IsValidUserPtr(comp0Base) || !mem::IsValidUserPtr(comp1Base)) {
                continue;
            }

            if (!onChunk(comp0Base, comp1Base, clampedEnts)) {
                return;
            }
        }
    }
}

void ReadMissileName(
    uintptr_t rocketProps,
    uintptr_t bulletProps,
    char* rawOut,
    std::size_t rawOutSize) noexcept {
    rawOut[0] = '\0';
    if (mem::IsValidUserPtr(rocketProps)) {
        uintptr_t bnPtr = 0;
        if (SafeRead(rocketProps + config::kRocketPropsBulletNameOffset, bnPtr) &&
            SafeReadCString(bnPtr, rawOut, rawOutSize)) {
            return;
        }
        uint32_t altLen = 0;
        uintptr_t altPtr = 0;
        if (SafeRead(rocketProps + config::kRocketPropsAltNameLenOffset, altLen) &&
            altLen != 0 &&
            SafeRead(rocketProps + config::kRocketPropsAltNamePtrOffset, altPtr) &&
            SafeReadCString(altPtr, rawOut, rawOutSize)) {
            return;
        }
        uintptr_t pathPtr = 0;
        if (SafeRead(rocketProps + config::kRocketPropsPathNameOffset, pathPtr) &&
            SafeReadCString(pathPtr, rawOut, rawOutSize)) {
            return;
        }
    }
    if (mem::IsValidUserPtr(bulletProps)) {
        uintptr_t namePtr = 0;
        if (SafeRead(bulletProps + config::kBulletPropsNameOffset, namePtr)) {
            SafeReadCString(namePtr, rawOut, rawOutSize);
        }
    }
}

}

bool IsPlausibleVec3(const Vec3& v) noexcept {
    constexpr float kMaxCoord = 300000.0f;
    return mem::IsFiniteFloat(v.x) && mem::IsFiniteFloat(v.y) && mem::IsFiniteFloat(v.z) &&
           std::fabs(v.x) < kMaxCoord && std::fabs(v.y) < kMaxCoord && std::fabs(v.z) < kMaxCoord;
}

bool IsMatrixValid(const Mat4& mat) noexcept {
    bool anyNonZero = false;
    for (float v : mat.m) {
        if (!mem::IsFiniteFloat(v)) {
            return false;
        }
        if (std::fabs(v) > 1e-7f) {
            anyNonZero = true;
        }
    }
    return anyNonZero;
}

ProjectResult ProjectWorldToScreen(
    const Vec3& world,
    const Mat4& viewProj,
    float viewportW,
    float viewportH) noexcept {
    ProjectResult res{};
    if (viewportW <= 1.0f || viewportH <= 1.0f || !IsPlausibleVec3(world)) {
        return res;
    }

    const auto& m = viewProj.m;
    const float clipX = world.x * m[0] + world.y * m[4] + world.z * m[8] + m[12];
    const float clipY = world.x * m[1] + world.y * m[5] + world.z * m[9] + m[13];
    const float clipZ = world.x * m[2] + world.y * m[6] + world.z * m[10] + m[14];
    const float clipW = world.x * m[3] + world.y * m[7] + world.z * m[11] + m[15];

    if (!mem::IsFiniteFloat(clipX) || !mem::IsFiniteFloat(clipY) ||
        !mem::IsFiniteFloat(clipZ) || !mem::IsFiniteFloat(clipW)) {
        return res;
    }

    const float absW = std::fabs(clipW);
    const float invW = absW > 1e-5f ? (1.0f / absW) : 1.0f;
    const float rawNdcX = clipX * invW;
    const float rawNdcY = clipY * invW;
    float dirX = clipW >= 0.0f ? rawNdcX : -rawNdcX;
    float dirY = clipW >= 0.0f ? -rawNdcY : rawNdcY;
    const float dirLen = std::sqrt(dirX * dirX + dirY * dirY);
    if (mem::IsFiniteFloat(dirLen) && dirLen > 1e-4f) {
        res.edgeDir.x = dirX / dirLen;
        res.edgeDir.y = dirY / dirLen;
    } else {
        res.edgeDir.x = 0.0f;
        res.edgeDir.y = -1.0f;
    }

    if (clipW <= 0.001f || clipZ < 0.0f || clipZ > clipW) {
        res.inFront = false;
        res.onScreen = false;
        return res;
    }

    const float ndcX = clipX / clipW;
    const float ndcY = clipY / clipW;
    if (!mem::IsFiniteFloat(ndcX) || !mem::IsFiniteFloat(ndcY)) {
        return res;
    }

    res.inFront = true;
    res.screen.x = (ndcX * 0.5f + 0.5f) * viewportW;
    res.screen.y = (0.5f - ndcY * 0.5f) * viewportH;
    res.onScreen = (ndcX >= -1.05f && ndcX <= 1.05f && ndcY >= -1.05f && ndcY <= 1.05f);
    return res;
}

MissileCategory ClassifyMissile(
    bool bulletPropsValid,
    bool isAamFlag,
    const char* bulletType,
    bool aiAirOnly,
    bool aiGroundOnly,
    bool operated,
    bool hasLaser,
    bool isBeamRider,
    const char* missileName) noexcept {
    if (bulletPropsValid) {
        if (isAamFlag) {
            return MissileCategory::AirToAir;
        }
        if (bulletType && bulletType[0] != '\0') {
            if (ContainsAsciiICase(bulletType, "aam") ||
                ContainsAsciiICase(bulletType, "sam")) {
                return MissileCategory::AirToAir;
            }
            if (ContainsAsciiICase(bulletType, "agm") ||
                ContainsAsciiICase(bulletType, "atgm") ||
                ContainsAsciiICase(bulletType, "rocket") ||
                ContainsAsciiICase(bulletType, "bomb")) {
                return MissileCategory::AirToSurface;
            }
        }
    }

    if (aiAirOnly && !aiGroundOnly) {
        return MissileCategory::AirToAir;
    }
    if (aiGroundOnly && !aiAirOnly) {
        return MissileCategory::AirToSurface;
    }

    static constexpr const char* kAamTokens[] = {
        "aam", "aim_", "aim-", "aim7", "aim9", "aim54", "aim120",
        "r_3", "r_13", "r_23", "r_24", "r_27", "r_40", "r_60", "r_73", "r_77",
        "r-3", "r-13", "r-23", "r-24", "r-27", "r-40", "r-60", "r-73", "r-77",
        "pl_5", "pl_7", "pl_8", "pl_11", "pl_12", "ty_90",
        "magic", "mica", "r530", "r550", "super_530", "matra",
        "python", "derby", "shafrir", "sparrow", "skyflash", "asraam",
        "sraam", "firestreak", "red_top", "rb24", "rb71", "rb74", "rb99",
        "fakour", "phoenix", "sidewinder", "amraam", "iris_t",
        "stinger", "igla", "mistral", "strela", "9m3", "57e6", "vt1", "roland", "mim"
    };

    static constexpr const char* kAgsTokens[] = {
        "agm", "atgm", "kh_", "kh-", "maverick", "hellfire", "vikhr",
        "ataka", "shturm", "tow", "hot_", "hj_", "pars", "spike",
        "brimstone", "grom", "bullpup", "nord", "as_20", "as_30",
        "s_8", "s_13", "s_24", "s_25", "hydra", "ffar", "zuni",
        "mighty_mouse", "hvar", "rp_3", "sneb", "tiny_tim", "crv7", "apkws"
    };

    if (MatchesAnyTokenICase(missileName, kAamTokens, sizeof(kAamTokens) / sizeof(kAamTokens[0]))) {
        return MissileCategory::AirToAir;
    }
    if (MatchesAnyTokenICase(missileName, kAgsTokens, sizeof(kAgsTokens) / sizeof(kAgsTokens[0]))) {
        return MissileCategory::AirToSurface;
    }

    if (operated || hasLaser || isBeamRider) {
        return MissileCategory::AirToSurface;
    }

    return MissileCategory::AirToSurface;
}

bool IsGuidedThreatIncoming(
    const Vec3& missilePos,
    const Vec3& missileVel,
    const Vec3& targetPos) noexcept {
    if (!IsPlausibleVec3(missilePos) || !IsPlausibleVec3(missileVel) || !IsPlausibleVec3(targetPos)) {
        return false;
    }

    const float rx = targetPos.x - missilePos.x;
    const float ry = targetPos.y - missilePos.y;
    const float rz = targetPos.z - missilePos.z;
    const float distSq = rx * rx + ry * ry + rz * rz;
    if (!mem::IsFiniteFloat(distSq) || distSq < 25.0f || distSq > 18000.0f * 18000.0f) {
        return false;
    }

    const float speedSq =
        missileVel.x * missileVel.x +
        missileVel.y * missileVel.y +
        missileVel.z * missileVel.z;
    if (!mem::IsFiniteFloat(speedSq) || speedSq < 40.0f * 40.0f) {
        return false;
    }

    const float dotRv = rx * missileVel.x + ry * missileVel.y + rz * missileVel.z;
    if (!mem::IsFiniteFloat(dotRv) || dotRv <= 0.0f) {
        return false;
    }

    const float dist = std::sqrt(distSq);
    const float speed = std::sqrt(speedSq);
    const float cosAngle = dotRv / (dist * speed);
    if (!mem::IsFiniteFloat(cosAngle) || cosAngle < 0.965f) {
        return false;
    }

    const float tCpa = dotRv / speedSq;
    if (!mem::IsFiniteFloat(tCpa) || tCpa <= 0.0f || tCpa > 18.0f) {
        return false;
    }

    const float mx = rx - missileVel.x * tCpa;
    const float my = ry - missileVel.y * tCpa;
    const float mz = rz - missileVel.z * tCpa;
    const float missDistSq = mx * mx + my * my + mz * mz;
    const float maxMiss = std::max(140.0f, dist * 0.10f);
    return mem::IsFiniteFloat(missDistSq) && missDistSq <= maxMiss * maxMiss;
}

void FormatShortMissileName(const char* raw, char* out, std::size_t outSize) noexcept {
    if (!out || outSize == 0) {
        return;
    }
    out[0] = '\0';
    if (!raw || raw[0] == '\0') {
        std::snprintf(out, outSize, "MISSILE");
        return;
    }

    const char* start = raw;
    for (const char* p = raw; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            start = p + 1;
        }
    }

    static constexpr const char* kCountryPrefixes[] = {
        "us_", "su_", "ussr_", "de_", "germ_", "uk_", "jp_", "cn_", "fr_", "it_", "sw_", "il_"
    };
    for (const char* pref : kCountryPrefixes) {
        const std::size_t len = std::strlen(pref);
        if (std::strlen(start) > len) {
            bool match = true;
            for (std::size_t i = 0; i < len; ++i) {
                if (std::tolower(static_cast<unsigned char>(start[i])) !=
                    static_cast<unsigned char>(pref[i])) {
                    match = false;
                    break;
                }
            }
            if (match) {
                start += len;
                break;
            }
        }
    }

    std::size_t w = 0;
    for (const char* p = start; *p != '\0' && w + 1 < outSize; ++p) {
        if (*p == '.') {
            break;
        }
        char c = *p;
        if (c == '_') {
            c = '-';
        }
        out[w++] = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    out[w] = '\0';
    if (w == 0) {
        std::snprintf(out, outSize, "MISSILE");
    }
}

void FormatShortShellTag(const char* bulletType, float caliberMm, char* out, std::size_t outSize) noexcept {
    if (!out || outSize == 0) {
        return;
    }
    const char* kind = "";
    if (bulletType && bulletType[0] != '\0') {
        if (ContainsAsciiICase(bulletType, "apds_fs") || ContainsAsciiICase(bulletType, "apfsds")) {
            kind = "APFSDS";
        } else if (ContainsAsciiICase(bulletType, "apds")) {
            kind = "APDS";
        } else if (ContainsAsciiICase(bulletType, "heat_fs") || ContainsAsciiICase(bulletType, "heat")) {
            kind = "HEAT";
        } else if (ContainsAsciiICase(bulletType, "hesh")) {
            kind = "HESH";
        } else if (ContainsAsciiICase(bulletType, "aphe")) {
            kind = "APHE";
        } else if (ContainsAsciiICase(bulletType, "apcr")) {
            kind = "APCR";
        } else if (ContainsAsciiICase(bulletType, "he_vt") || ContainsAsciiICase(bulletType, "he_frag_radio")) {
            kind = "HE-VT";
        } else if (ContainsAsciiICase(bulletType, "he")) {
            kind = "HE";
        } else if (ContainsAsciiICase(bulletType, "smoke")) {
            kind = "SMK";
        } else if (ContainsAsciiICase(bulletType, "ap")) {
            kind = "AP";
        }
    }

    if (caliberMm >= 1.0f && caliberMm <= 1000.0f) {
        if (kind[0] != '\0') {
            std::snprintf(out, outSize, "%.0fmm %s", caliberMm, kind);
        } else {
            std::snprintf(out, outSize, "%.0fmm", caliberMm);
        }
    } else if (kind[0] != '\0') {
        std::snprintf(out, outSize, "%s", kind);
    } else {
        std::snprintf(out, outSize, "SHELL");
    }
}

void CollectSnapshot(
    const resolve::ResolvedTargets& targets,
    uintptr_t myUnit,
    const EspSettings& cfg,
    EspFrameSnapshot& outSnap) noexcept {
    outSnap.hasMatrix = false;
    outSnap.hasMyUnit = false;
    outSnap.myUnitId = 0xFFFFu;
    outSnap.myTeam = -1;
    outSnap.aamCount = 0;
    outSnap.agsCount = 0;
    outSnap.lockedOnMeCount = 0;
    outSnap.nearestLockedDistM = 0.0f;
    outSnap.shellCount = 0;
    outSnap.missiles.clear();
    outSnap.shells.clear();

    if (!cfg.enabled) {
        return;
    }

    if (targets.viewMatrixAddr != config::kUnset) {
        Mat4 mat{};
        if (SafeRead(targets.viewMatrixAddr, mat) && IsMatrixValid(mat)) {
            outSnap.viewProj = mat;
            outSnap.hasMatrix = true;
        }
    }
    if (targets.renderCamPosAddr != config::kUnset) {
        Vec3 cam{};
        if (SafeRead(targets.renderCamPosAddr, cam) && IsPlausibleVec3(cam)) {
            outSnap.camPos = cam;
        }
    }

    Vec3 myPos{};
    bool hasMyPos = false;
    if (mem::IsValidUserPtr(myUnit)) {
        outSnap.hasMyUnit = true;
        uint16_t rawId = 0;
        if (SafeRead(myUnit + config::kUnitIdWordOffset, rawId)) {
            outSnap.myUnitId = static_cast<uint16_t>(rawId & config::kUnitIdMask);
        }
        int8_t team = -1;
        if (SafeRead(myUnit + config::kUnitTeamNumOffset, team)) {
            outSnap.myTeam = team;
        }
        if (SafeRead(myUnit + config::kUnitPositionOffset, myPos) && IsPlausibleVec3(myPos)) {
            hasMyPos = true;
            if (!IsPlausibleVec3(outSnap.camPos) ||
                (outSnap.camPos.x == 0.0f && outSnap.camPos.y == 0.0f && outSnap.camPos.z == 0.0f)) {
                outSnap.camPos = myPos;
            }
        }
    }

    const Vec3 refOrigin = hasMyPos ? myPos : outSnap.camPos;

    if (cfg.showAirToAir || cfg.showAirToSurface || cfg.showLockWarning) {
        WalkTwoComponentEcsQuery(
            targets.entityManagerAddr,
            targets.rocketListIndexAddr,
            [&](uintptr_t comp0Base, uintptr_t comp1Base, uint32_t count) -> bool {
                for (uint32_t i = 0; i < count; ++i) {
                    if (outSnap.missiles.size() >= config::kMaxEspMissiles) {
                        return false;
                    }
                    uint8_t active = 0;
                    if (!SafeRead(comp1Base + i, active) || active != 1u) {
                        continue;
                    }
                    uintptr_t rocket = 0;
                    if (!SafeRead(comp0Base + static_cast<uintptr_t>(i) * 8u, rocket) ||
                        !mem::IsValidUserPtr(rocket)) {
                        continue;
                    }

                    Vec3 pos{};
                    if (!SafeRead(rocket + config::kRocketPositionOffset, pos) || !IsPlausibleVec3(pos) ||
                        (pos.x == 0.0f && pos.y == 0.0f && pos.z == 0.0f)) {
                        if (!SafeRead(rocket + config::kRocketSimPosOffset, pos) || !IsPlausibleVec3(pos)) {
                            continue;
                        }
                    }

                    Vec3 vel{};
                    if (!SafeRead(rocket + config::kRocketVelocityOffset, vel) || !IsPlausibleVec3(vel)) {
                        vel = {};
                    }

                    const float distM = Vec3Distance(pos, refOrigin);
                    if (distM > cfg.maxMissileDistM) {
                        continue;
                    }

                    uintptr_t ownerRaw = 0;
                    SafeRead(rocket + config::kRocketOwnerUnitRefOffset, ownerRaw);
                    const uintptr_t ownerUnit = ownerRaw & ~static_cast<uintptr_t>(1);
                    const bool isOwn = (myUnit != 0 && ownerUnit == myUnit);

                    bool isFriendly = isOwn;
                    if (!isFriendly && outSnap.myTeam >= 0) {
                        int8_t ownerTeam = -1;
                        if (mem::IsValidUserPtr(ownerUnit) &&
                            SafeRead(ownerUnit + config::kUnitTeamNumOffset, ownerTeam) &&
                            ownerTeam >= 0) {
                            isFriendly = (ownerTeam == outSnap.myTeam);
                        } else if (SafeRead(rocket + config::kRocketOwnerTeamOffset, ownerTeam) &&
                                   ownerTeam >= 0) {
                            isFriendly = (ownerTeam == outSnap.myTeam);
                        }
                    }

                    uintptr_t guidance = 0;
                    SafeRead(rocket + config::kRocketGuidancePtrOffset, guidance);
                    const bool hasGuidance = mem::IsValidUserPtr(guidance);

                    bool targetingMe = false;
                    if (hasGuidance && outSnap.hasMyUnit && outSnap.myUnitId != 0xFFFFu) {
                        uint32_t targetState = 0;
                        uint32_t targetId = 0xFFFFFFFFu;
                        if (SafeRead(guidance + config::kGuidanceTargetStateOffset, targetState) &&
                            SafeRead(guidance + config::kGuidanceTargetIdOffset, targetId) &&
                            targetState != 0u &&
                            targetId != 0xFFFFFFFFu &&
                            targetId >= config::kGuidanceUnitTargetTag) {
                            if (static_cast<uint16_t>(targetId & 0xFFFFu) == outSnap.myUnitId) {
                                targetingMe = true;
                            }
                        }
                    }

                    int32_t propsId = -1;
                    SafeRead(rocket + config::kRocketPropsIdOffset, propsId);
                    const uintptr_t bulletProps = LookupBulletPropsById(targets, propsId);

                    bool isAamFlag = false;
                    char bulletType[64]{};
                    if (mem::IsValidUserPtr(bulletProps)) {
                        uint8_t aamByte = 0;
                        if (SafeRead(bulletProps + config::kBulletPropsIsAamOffset, aamByte)) {
                            isAamFlag = (aamByte != 0);
                        }
                        uintptr_t btPtr = 0;
                        if (SafeRead(bulletProps + config::kBulletPropsTypeOffset, btPtr)) {
                            SafeReadCString(btPtr, bulletType, sizeof(bulletType));
                        }
                    }

                    uintptr_t rocketProps = 0;
                    SafeRead(rocket + config::kRocketPropsPtrOffset, rocketProps);

                    bool aiAirOnly = false;
                    bool aiGroundOnly = false;
                    bool operated = false;
                    bool hasLaser = false;
                    bool isBeamRider = false;
                    bool isGuidedProp = false;
                    if (mem::IsValidUserPtr(rocketProps)) {
                        uint8_t b = 0;
                        if (SafeRead(rocketProps + config::kRocketPropsAiAirOnlyOffset, b)) aiAirOnly = b != 0;
                        if (SafeRead(rocketProps + config::kRocketPropsAiGroundOnlyOffset, b)) aiGroundOnly = b != 0;
                        if (SafeRead(rocketProps + config::kRocketPropsOperatedOffset, b)) operated = b != 0;
                        if (SafeRead(rocketProps + config::kRocketPropsHasLaserOffset, b)) hasLaser = b != 0;
                        if (SafeRead(rocketProps + config::kRocketPropsIsBeamRiderOffset, b)) isBeamRider = b != 0;
                        if (SafeRead(rocketProps + config::kRocketPropsIsGuidedOffset, b)) isGuidedProp = b != 0;
                    }

                    const bool isGuided = hasGuidance || isGuidedProp || operated || isBeamRider || hasLaser;
                    const bool incomingThreat =
                        !targetingMe &&
                        !isFriendly &&
                        isGuided &&
                        hasMyPos &&
                        IsGuidedThreatIncoming(pos, vel, myPos);
                    const bool threatToMe = targetingMe || incomingThreat;

                    if (isFriendly && !cfg.showFriendlyMissiles && !threatToMe) {
                        continue;
                    }

                    char rawName[96]{};
                    ReadMissileName(rocketProps, bulletProps, rawName, sizeof(rawName));

                    const MissileCategory cat = ClassifyMissile(
                        mem::IsValidUserPtr(bulletProps),
                        isAamFlag,
                        bulletType,
                        aiAirOnly,
                        aiGroundOnly,
                        operated,
                        hasLaser,
                        isBeamRider,
                        rawName);

                    if (cat == MissileCategory::AirToAir) {
                        ++outSnap.aamCount;
                    } else {
                        ++outSnap.agsCount;
                    }

                    if (threatToMe) {
                        ++outSnap.lockedOnMeCount;
                        if (outSnap.nearestLockedDistM == 0.0f || distM < outSnap.nearestLockedDistM) {
                            outSnap.nearestLockedDistM = distM;
                        }
                    }

                    const bool visibleByCat =
                        (cat == MissileCategory::AirToAir && cfg.showAirToAir) ||
                        (cat == MissileCategory::AirToSurface && cfg.showAirToSurface) ||
                        (threatToMe && cfg.showLockWarning);
                    if (!visibleByCat) {
                        continue;
                    }

                    MissileEntry entry{};
                    entry.pos = pos;
                    entry.vel = vel;
                    entry.speedMs = Vec3Length(vel);
                    entry.distM = distM;
                    entry.category = cat;
                    entry.guided = isGuided;
                    entry.targetingMe = targetingMe;
                    entry.incomingThreat = incomingThreat;
                    entry.isFriendly = isFriendly;
                    entry.isOwn = isOwn;
                    FormatShortMissileName(rawName, entry.name, sizeof(entry.name));
                    outSnap.missiles.push_back(entry);
                }
                return true;
            });
    }

    if (cfg.showShells) {
        WalkTwoComponentEcsQuery(
            targets.entityManagerAddr,
            targets.bulletListIndexAddr,
            [&](uintptr_t comp0Base, uintptr_t comp1Base, uint32_t count) -> bool {
                for (uint32_t i = 0; i < count; ++i) {
                    if (outSnap.shells.size() >= config::kMaxEspShells) {
                        return false;
                    }
                    uint8_t active = 0;
                    if (!SafeRead(comp1Base + i, active) || active != 1u) {
                        continue;
                    }

                    const uintptr_t elem = comp0Base + static_cast<uintptr_t>(i) * config::kBulletStructStride;
                    uint8_t flags = 0;
                    if (!SafeRead(elem + config::kBulletFlagsOffset, flags) ||
                        (flags & config::kBulletFlagExpired) != 0) {
                        continue;
                    }

                    Vec3 pos{};
                    Vec3 vel{};
                    if (!SafeRead(elem + config::kBulletPositionOffset, pos) || !IsPlausibleVec3(pos)) {
                        continue;
                    }
                    if (!SafeRead(elem + config::kBulletVelocityOffset, vel) || !IsPlausibleVec3(vel)) {
                        vel = {};
                    }

                    const float distM = Vec3Distance(pos, refOrigin);
                    if (distM > cfg.maxShellDistM) {
                        continue;
                    }

                    uintptr_t ownerRaw = 0;
                    SafeRead(elem + config::kBulletOwnerUnitRefOffset, ownerRaw);
                    const uintptr_t ownerUnit = ownerRaw & ~static_cast<uintptr_t>(1);
                    const bool isOwn = (myUnit != 0 && ownerUnit == myUnit);
                    bool isFriendly = isOwn;
                    if (!isFriendly && outSnap.myTeam >= 0 && mem::IsValidUserPtr(ownerUnit)) {
                        int8_t ownerTeam = -1;
                        if (SafeRead(ownerUnit + config::kUnitTeamNumOffset, ownerTeam) && ownerTeam >= 0) {
                            isFriendly = (ownerTeam == outSnap.myTeam);
                        }
                    }

                    if (isFriendly && !cfg.showFriendlyShells) {
                        continue;
                    }

                    uintptr_t bulletProps = 0;
                    SafeRead(elem + config::kBulletPropsPtrOffset, bulletProps);
                    if (!mem::IsValidUserPtr(bulletProps)) {
                        int32_t propsId = -1;
                        if (SafeRead(elem + config::kBulletPropsIdOffset, propsId)) {
                            bulletProps = LookupBulletPropsById(targets, propsId);
                        }
                    }

                    float caliberMm = 0.0f;
                    char bulletType[64]{};
                    if (mem::IsValidUserPtr(bulletProps)) {
                        float calMeters = 0.0f;
                        if (SafeRead(bulletProps + config::kBulletPropsCaliberOffset, calMeters) &&
                            mem::IsFiniteFloat(calMeters) && calMeters > 0.0f && calMeters < 2.0f) {
                            caliberMm = calMeters * 1000.0f;
                        }
                        uintptr_t btPtr = 0;
                        if (SafeRead(bulletProps + config::kBulletPropsTypeOffset, btPtr)) {
                            SafeReadCString(btPtr, bulletType, sizeof(bulletType));
                        }
                    }

                    if (caliberMm < cfg.minShellCaliberMm) {
                        continue;
                    }

                    ShellEntry entry{};
                    entry.pos = pos;
                    entry.vel = vel;
                    entry.speedMs = Vec3Length(vel);
                    entry.distM = distM;
                    entry.caliberMm = caliberMm;
                    entry.isFriendly = isFriendly;
                    entry.isOwn = isOwn;
                    FormatShortShellTag(bulletType, caliberMm, entry.tag, sizeof(entry.tag));
                    outSnap.shells.push_back(entry);
                    ++outSnap.shellCount;
                }
                return true;
            });
    }
}

}
