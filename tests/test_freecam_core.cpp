#include "admin.h"
#include "config.h"
#include "detour.h"
#include "esp.h"
#include "memory_utils.h"
#include "resolver.h"

#include <Windows.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace {

int gDetourCalls = 0;
wt::hook::Detour64* gActiveDetour = nullptr;

using StubFn = int(__fastcall*)(int a, int b);

int __fastcall DetourStub(int a, int b) {
    ++gDetourCalls;
    auto orig = gActiveDetour->TrampolineAs<StubFn>();
    return orig(a + 10, b + 20);
}

bool TestPatternScanner() {
    const std::vector<uint8_t> buf = {
        0x90, 0x90,
        0x56, 0x48, 0x83, 0xEC, 0x60, 0x0F, 0x29, 0x7C, 0x24, 0x50,
        0x0F, 0x29, 0x74, 0x24, 0x40, 0xF3, 0x0F, 0x10, 0x71, 0x0C,
        0xC3
    };

    const uintptr_t hit = wt::mem::FindUniquePattern(
        buf.data(), buf.size(), wt::config::kSigInputUpdateSceneEs);
    if (hit != 2) {
        std::cerr << "Pattern unique hit failed: got " << hit << "\n";
        return false;
    }

    const uintptr_t miss = wt::mem::FindUniquePattern(
        buf.data(), buf.size(), "AA BB CC DD");
    if (miss != wt::config::kUnset) {
        std::cerr << "Pattern miss did not return kUnset\n";
        return false;
    }

    std::vector<uint8_t> dup = buf;
    dup.insert(dup.end(), buf.begin(), buf.end());
    const uintptr_t dupHit = wt::mem::FindUniquePattern(
        dup.data(), dup.size(), wt::config::kSigInputUpdateSceneEs);
    if (dupHit != wt::config::kUnset) {
        std::cerr << "Duplicate pattern did not return kUnset\n";
        return false;
    }

    return true;
}

bool TestRipDecode() {
    alignas(16) uint8_t code[16] = {
        0x48, 0x8B, 0x05, 0x03, 0xEF, 0xD1, 0x07,
        0x80, 0x3D, 0x6C, 0xE2, 0x71, 0x07, 0x01,
        0x90, 0x90
    };

    const uintptr_t addr0 = reinterpret_cast<uintptr_t>(&code[0]);
    const uintptr_t decoded0 = wt::mem::DecodeRipRelative(addr0, 3, 7);
    const uintptr_t expected0 = addr0 + 7 + 0x07D1EF03ULL;
    if (decoded0 != expected0) {
        std::cerr << "RIP decode mov failed\n";
        return false;
    }

    const uintptr_t addr1 = reinterpret_cast<uintptr_t>(&code[7]);
    const uintptr_t decoded1 = wt::mem::DecodeRipRelative(addr1, 2, 7);
    const uintptr_t expected1 = addr1 + 7 + 0x0771E26CULL;
    if (decoded1 != expected1) {
        std::cerr << "RIP decode cmp failed\n";
        return false;
    }

    return true;
}

bool TestPrologueShapeChecks() {
    if (!wt::resolve::VerifyScenePrologueShape(
            reinterpret_cast<uintptr_t>(wt::config::kSceneExpectedPrologue.data()))) {
        std::cerr << "Scene prologue verification failed\n";
        return false;
    }
    if (!wt::resolve::VerifyHangarPrologueShape(
            reinterpret_cast<uintptr_t>(wt::config::kHangarExpectedPrologue.data()))) {
        std::cerr << "Hangar prologue verification failed\n";
        return false;
    }
    return true;
}

bool TestDetourLifecycle() {
    const uint8_t stubCode[20] = {
        0x90, 0x90, 0x90, 0x90, 0x90,
        0x90, 0x90, 0x90, 0x90, 0x90,
        0x90, 0x90, 0x90, 0x90, 0x90,
        0x8D, 0x04, 0x11,
        0xC3,
        0x90
    };

    void* mem = VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!mem) {
        std::cerr << "VirtualAlloc failed\n";
        return false;
    }
    std::memcpy(mem, stubCode, sizeof(stubCode));
    FlushInstructionCache(GetCurrentProcess(), mem, sizeof(stubCode));

    const auto fn = reinterpret_cast<StubFn>(mem);
    if (fn(3, 4) != 7) {
        VirtualFree(mem, 0, MEM_RELEASE);
        std::cerr << "Original stub invocation failed\n";
        return false;
    }

    wt::hook::Detour64 detour;
    gActiveDetour = &detour;
    gDetourCalls = 0;

    if (!detour.Install(
            reinterpret_cast<uintptr_t>(mem),
            reinterpret_cast<void*>(&DetourStub),
            15,
            stubCode,
            15)) {
        VirtualFree(mem, 0, MEM_RELEASE);
        std::cerr << "Detour install failed\n";
        return false;
    }

    const int hookedRes = fn(3, 4);
    if (hookedRes != 37 || gDetourCalls != 1) {
        detour.Remove();
        VirtualFree(mem, 0, MEM_RELEASE);
        std::cerr << "Hooked stub returned " << hookedRes << " (calls=" << gDetourCalls << ")\n";
        return false;
    }

    if (!detour.Unhook()) {
        detour.ReleaseTrampoline();
        VirtualFree(mem, 0, MEM_RELEASE);
        std::cerr << "Detour unhook failed\n";
        return false;
    }

    if (std::memcmp(mem, stubCode, sizeof(stubCode)) != 0) {
        detour.ReleaseTrampoline();
        VirtualFree(mem, 0, MEM_RELEASE);
        std::cerr << "Prologue bytes were not restored cleanly\n";
        return false;
    }

    detour.ReleaseTrampoline();

    if (fn(3, 4) != 7 || gDetourCalls != 1) {
        VirtualFree(mem, 0, MEM_RELEASE);
        std::cerr << "Post-unhook stub invocation failed\n";
        return false;
    }

    VirtualFree(mem, 0, MEM_RELEASE);
    return true;
}

bool TestMathAndEspHelpers() {
    if (std::fabs(wt::admin::FovDegToWk(90.0f) - 1.0f) > 1e-4f) {
        std::cerr << "90 deg FOV wk != 1.0\n";
        return false;
    }
    if (wt::admin::ClampFovDeg(5.0f) != wt::config::kMinFovDeg ||
        wt::admin::ClampFovDeg(175.0f) != wt::config::kMaxFovDeg ||
        wt::admin::ClampFovDeg(NAN) != wt::config::kDefaultFovDeg) {
        std::cerr << "FOV clamp failed\n";
        return false;
    }
    if (wt::admin::ClampSpeed(-1.0f) != wt::config::kMinMoveSpeed ||
        wt::admin::ClampSpeed(99999.0f) != wt::config::kMaxMoveSpeed ||
        wt::admin::ClampSpeed(INFINITY) != wt::config::kDefaultNormalSpeedUncalibrated) {
        std::cerr << "Speed clamp failed\n";
        return false;
    }

    wt::esp::Mat4 vp{};
    vp.m = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.5f, 1.0f,
        0.0f, 0.0f, 0.0f, 0.0f
    };
    const auto pCenter = wt::esp::ProjectWorldToScreen({0.0f, 0.0f, 10.0f}, vp, 1920.0f, 1080.0f);
    if (!pCenter.inFront || !pCenter.onScreen ||
        std::fabs(pCenter.screen.x - 960.0f) > 0.1f ||
        std::fabs(pCenter.screen.y - 540.0f) > 0.1f) {
        std::cerr << "W2S center projection failed\n";
        return false;
    }
    const auto pBehind = wt::esp::ProjectWorldToScreen({0.0f, 0.0f, -10.0f}, vp, 1920.0f, 1080.0f);
    if (pBehind.inFront || pBehind.onScreen) {
        std::cerr << "W2S behind-camera rejection failed\n";
        return false;
    }

    if (wt::esp::ClassifyMissile(true, true, "aam", false, false, false, false, false, "us_aim9m") !=
        wt::esp::MissileCategory::AirToAir) {
        std::cerr << "AAM classification failed\n";
        return false;
    }
    if (wt::esp::ClassifyMissile(true, false, "agm_missile", false, true, false, true, false, "us_agm_65d") !=
        wt::esp::MissileCategory::AirToSurface) {
        std::cerr << "AGM classification failed\n";
        return false;
    }
    if (wt::esp::ClassifyMissile(false, false, "", false, false, false, false, false, "su_r_73") !=
        wt::esp::MissileCategory::AirToAir) {
        std::cerr << "Fallback AAM name classification failed\n";
        return false;
    }
    if (wt::esp::ClassifyMissile(false, false, "", false, false, true, true, false, "su_kh_38ml") !=
        wt::esp::MissileCategory::AirToSurface) {
        std::cerr << "Fallback AGS name classification failed\n";
        return false;
    }

    char nameBuf[48]{};
    wt::esp::FormatShortMissileName("us_aim9m", nameBuf, sizeof(nameBuf));
    if (std::string(nameBuf) != "AIM9M") {
        std::cerr << "Short missile name failed: " << nameBuf << "\n";
        return false;
    }

    char shellBuf[24]{};
    wt::esp::FormatShortShellTag("apds_fs_tungsten_tank", 125.0f, shellBuf, sizeof(shellBuf));
    if (std::string(shellBuf) != "125mm APFSDS") {
        std::cerr << "Short shell tag failed: " << shellBuf << "\n";
        return false;
    }

    if (!wt::esp::IsGuidedThreatIncoming({0.0f, 0.0f, 0.0f}, {900.0f, 0.0f, 20.0f}, {3000.0f, 0.0f, 60.0f})) {
        std::cerr << "Incoming ADATS beam-rider detection failed\n";
        return false;
    }
    if (wt::esp::IsGuidedThreatIncoming({0.0f, 0.0f, 0.0f}, {-900.0f, 0.0f, 0.0f}, {3000.0f, 0.0f, 0.0f})) {
        std::cerr << "Receding missile false-positive\n";
        return false;
    }
    if (wt::esp::IsGuidedThreatIncoming({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 900.0f}, {3000.0f, 0.0f, 0.0f})) {
        std::cerr << "Perpendicular missile false-positive\n";
        return false;
    }

    return true;
}

bool TestResolveRealPeDump(const char* pePath) {
    std::ifstream file(pePath, std::ios::binary | std::ios::ate);
    if (!file) {
        std::cerr << "Failed to open PE dump: " << pePath << "\n";
        return false;
    }

    const std::streamsize fileSize = file.tellg();
    if (fileSize < static_cast<std::streamsize>(sizeof(IMAGE_DOS_HEADER))) {
        std::cerr << "PE dump too small\n";
        return false;
    }

    std::vector<uint8_t> raw(static_cast<std::size_t>(fileSize));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(raw.data()), fileSize)) {
        std::cerr << "Failed to read PE dump\n";
        return false;
    }

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(raw.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        std::cerr << "Invalid DOS signature\n";
        return false;
    }

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(raw.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        std::cerr << "Invalid NT64 headers\n";
        return false;
    }

    const std::size_t imageSize = nt->OptionalHeader.SizeOfImage;
    void* mapped = VirtualAlloc(nullptr, imageSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mapped) {
        std::cerr << "VirtualAlloc for mapped PE failed\n";
        return false;
    }

    std::memcpy(mapped, raw.data(), nt->OptionalHeader.SizeOfHeaders);
    const auto* sec = IMAGE_FIRST_SECTION(nt);
    wt::mem::ModuleSpan span{};
    span.base = reinterpret_cast<uintptr_t>(mapped);
    span.size = imageSize;

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const std::size_t copySize = sec[i].SizeOfRawData;
        if (copySize > 0 &&
            static_cast<std::size_t>(sec[i].PointerToRawData) + copySize <= raw.size() &&
            static_cast<std::size_t>(sec[i].VirtualAddress) + copySize <= imageSize) {
            std::memcpy(
                static_cast<uint8_t*>(mapped) + sec[i].VirtualAddress,
                raw.data() + sec[i].PointerToRawData,
                copySize);
        }
        if (std::memcmp(sec[i].Name, ".text", 5) == 0) {
            span.text.base = span.base + sec[i].VirtualAddress;
            span.text.size = sec[i].Misc.VirtualSize != 0 ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
        }
    }

    wt::resolve::ResolvedTargets out{};
    const bool ok = wt::resolve::ResolveInSpan(span, out);
    VirtualFree(mapped, 0, MEM_RELEASE);

    if (!ok || !out.resolvedByPattern) {
        std::cerr << "ResolveInSpan failed on real PE dump\n";
        return false;
    }

    const uintptr_t rvaScene = out.inputUpdateSceneEs - span.base;
    const uintptr_t rvaHangar = out.inputUpdateHangarEs - span.base;
    const uintptr_t rvaCreate = out.createDebugFreeCamera - span.base;
    const uintptr_t rvaWinMouse = out.winMouseUpdate - span.base;
    const uintptr_t rvaGameCtx = out.gameContextPtrAddr - span.base;
    const uintptr_t rvaInHangar = out.inHangarFlagAddr - span.base;
    const uintptr_t rvaMyUnit = out.myUnitPtrAddr - span.base;
    const uintptr_t rvaEntMgr = out.entityManagerAddr - span.base;
    const uintptr_t rvaRocketIdx = out.rocketListIndexAddr - span.base;
    const uintptr_t rvaBulletIdx = out.bulletListIndexAddr - span.base;
    const uintptr_t rvaBpPos = out.bulletPropsPosTableAddr - span.base;
    const uintptr_t rvaBpNeg = out.bulletPropsNegTableAddr - span.base;
    const uintptr_t rvaViewMat = out.viewMatrixAddr - span.base;
    const uintptr_t rvaCamPos = out.renderCamPosAddr - span.base;

    if (rvaScene != wt::config::kRvaInputUpdateSceneEs ||
        rvaHangar != wt::config::kRvaInputUpdateHangarEs ||
        rvaCreate != wt::config::kRvaCreateDebugFreeCamera ||
        rvaWinMouse != wt::config::kRvaWinMouseUpdate ||
        rvaGameCtx != wt::config::kRvaGameContext ||
        rvaInHangar != wt::config::kRvaInHangar ||
        rvaMyUnit != wt::config::kRvaMyUnit ||
        rvaEntMgr != wt::config::kRvaEntityManager ||
        rvaRocketIdx != wt::config::kRvaRocketListIndexPtr ||
        rvaBulletIdx != wt::config::kRvaBulletListIndexPtr ||
        rvaBpPos != wt::config::kRvaBulletPropsPosTable ||
        rvaBpNeg != wt::config::kRvaBulletPropsNegTable ||
        rvaViewMat != wt::config::kRvaViewMatrix ||
        rvaCamPos != wt::config::kRvaRenderCamPos ||
        out.freeCamOffset != wt::config::kGameFreeCamOffset) {
        std::cerr << std::hex
                  << "RVA mismatch: scene=0x" << rvaScene
                  << " hangar=0x" << rvaHangar
                  << " create=0x" << rvaCreate
                  << " winMouse=0x" << rvaWinMouse
                  << " gameCtx=0x" << rvaGameCtx
                  << " myUnit=0x" << rvaMyUnit
                  << " inHangar=0x" << rvaInHangar
                  << " entMgr=0x" << rvaEntMgr
                  << " rocketIdx=0x" << rvaRocketIdx
                  << " bulletIdx=0x" << rvaBulletIdx
                  << " bpPos=0x" << rvaBpPos
                  << " bpNeg=0x" << rvaBpNeg
                  << " viewMat=0x" << rvaViewMat
                  << " camPos=0x" << rvaCamPos
                  << " freeCamOff=0x" << out.freeCamOffset << "\n";
        return false;
    }

    std::cout << std::hex
              << "REAL PE RESOLVER VERIFIED (2.63.0.54): scene=0x" << rvaScene
              << " hangar=0x" << rvaHangar
              << " create=0x" << rvaCreate
              << " winMouse=0x" << rvaWinMouse
              << " gameCtx=0x" << rvaGameCtx
              << " myUnit=0x" << rvaMyUnit
              << " inHangar=0x" << rvaInHangar
              << " entMgr=0x" << rvaEntMgr
              << " rocketIdx=0x" << rvaRocketIdx
              << " bulletIdx=0x" << rvaBulletIdx
              << " bpPos=0x" << rvaBpPos
              << " bpNeg=0x" << rvaBpNeg
              << " viewMat=0x" << rvaViewMat
              << " camPos=0x" << rvaCamPos
              << " freeCamOff=0x" << out.freeCamOffset << "\n";
    return true;
}

}

int main(int argc, char** argv) {
    if (!TestPatternScanner()) return 1;
    if (!TestRipDecode()) return 2;
    if (!TestPrologueShapeChecks()) return 3;
    if (!TestDetourLifecycle()) return 4;
    if (!TestMathAndEspHelpers()) return 5;
    if (argc >= 2 && !TestResolveRealPeDump(argv[1])) return 6;
    std::cout << "ALL TESTS PASSED\n";
    return 0;
}
