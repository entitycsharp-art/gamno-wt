#include "resolver.h"

#include <cstring>

namespace wt::resolve {

namespace {

uintptr_t FindInHangarFlagInCreateFreeCam(uintptr_t fnAddr, const mem::ModuleSpan& mod) noexcept {
    if (!mem::IsInsideSpan(fnAddr, config::kCreateFreeCamInHangarScanLimit, mod.text)) {
        return config::kUnset;
    }

    const auto* bytes = reinterpret_cast<const uint8_t*>(fnAddr);
    uintptr_t found = config::kUnset;
    for (std::size_t off = 0; off + 7 <= config::kCreateFreeCamInHangarScanLimit; ++off) {
        if (bytes[off] == 0x80 && bytes[off + 1] == 0x3D && bytes[off + 6] == 0x01) {
            const uintptr_t target = mem::DecodeRipRelative(fnAddr + off, 2, 7);
            if (target != config::kUnset && mem::IsInsideModule(target, 1, mod)) {
                if (found != config::kUnset) {
                    return config::kUnset;
                }
                found = target;
            }
        }
    }
    return found;
}

void ResolveAuxiliarySymbols(const mem::ModuleSpan& mod, ResolvedTargets& out) noexcept {
    const uintptr_t myUnitAnchorVa = mem::FindUniquePatternInSpan(mod.text, config::kSigMyUnitAnchor);
    if (myUnitAnchorVa != config::kUnset &&
        mem::IsInsideSpan(myUnitAnchorVa, config::kMyUnitAnchorMovOffset + 7, mod.text)) {
        const auto* movInst = reinterpret_cast<const uint8_t*>(myUnitAnchorVa + config::kMyUnitAnchorMovOffset);
        if (movInst[0] == 0x48 && movInst[1] == 0x8B && movInst[2] == 0x05) {
            const uintptr_t myUnitVa =
                mem::DecodeRipRelative(myUnitAnchorVa + config::kMyUnitAnchorMovOffset, 3, 7);
            if (myUnitVa != config::kUnset && mem::IsInsideModule(myUnitVa, sizeof(uintptr_t), mod)) {
                out.myUnitPtrAddr = myUnitVa;
            }
        }
    }

    const uintptr_t rocketCallerVa = mem::FindUniquePatternInSpan(mod.text, config::kSigRocketQueryCaller);
    if (rocketCallerVa != config::kUnset &&
        mem::IsInsideSpan(rocketCallerVa, config::kRocketCallerEntMgrLeaOffset + 7, mod.text)) {
        const auto* movId = reinterpret_cast<const uint8_t*>(rocketCallerVa + config::kRocketCallerQueryIdMovOffset);
        const auto* leaMgr = reinterpret_cast<const uint8_t*>(rocketCallerVa + config::kRocketCallerEntMgrLeaOffset);
        if (movId[0] == 0x8B && movId[1] == 0x15 &&
            leaMgr[0] == 0x48 && leaMgr[1] == 0x8D && leaMgr[2] == 0x0D) {
            const uintptr_t idVa =
                mem::DecodeRipRelative(rocketCallerVa + config::kRocketCallerQueryIdMovOffset, 2, 6);
            const uintptr_t mgrVa =
                mem::DecodeRipRelative(rocketCallerVa + config::kRocketCallerEntMgrLeaOffset, 3, 7);
            if (idVa != config::kUnset && mem::IsInsideModule(idVa, sizeof(uint32_t), mod)) {
                out.rocketListIndexAddr = idVa;
            }
            if (mgrVa != config::kUnset && mem::IsInsideModule(mgrVa, 0x600, mod)) {
                out.entityManagerAddr = mgrVa;
            }
        }
    }

    const uintptr_t bulletCallerVa = mem::FindUniquePatternInSpan(mod.text, config::kSigBulletQueryCaller);
    if (bulletCallerVa != config::kUnset &&
        mem::IsInsideSpan(bulletCallerVa, config::kBulletCallerEntMgrLeaOffset + 7, mod.text)) {
        const auto* movId = reinterpret_cast<const uint8_t*>(bulletCallerVa + config::kBulletCallerQueryIdMovOffset);
        const auto* leaMgr = reinterpret_cast<const uint8_t*>(bulletCallerVa + config::kBulletCallerEntMgrLeaOffset);
        if (movId[0] == 0x8B && movId[1] == 0x15 &&
            leaMgr[0] == 0x48 && leaMgr[1] == 0x8D && leaMgr[2] == 0x0D) {
            const uintptr_t idVa =
                mem::DecodeRipRelative(bulletCallerVa + config::kBulletCallerQueryIdMovOffset, 2, 6);
            const uintptr_t mgrVa =
                mem::DecodeRipRelative(bulletCallerVa + config::kBulletCallerEntMgrLeaOffset, 3, 7);
            if (idVa != config::kUnset && mem::IsInsideModule(idVa, sizeof(uint32_t), mod)) {
                out.bulletListIndexAddr = idVa;
            }
            if (out.entityManagerAddr == config::kUnset &&
                mgrVa != config::kUnset && mem::IsInsideModule(mgrVa, 0x600, mod)) {
                out.entityManagerAddr = mgrVa;
            }
        }
    }

    const uintptr_t bulletPropsVa = mem::FindUniquePatternInSpan(mod.text, config::kSigBulletPropsAnchor);
    if (bulletPropsVa != config::kUnset &&
        mem::IsInsideSpan(bulletPropsVa, config::kBulletPropsPosLeaOffset + 7, mod.text)) {
        const auto* leaNeg = reinterpret_cast<const uint8_t*>(bulletPropsVa + config::kBulletPropsNegLeaOffset);
        const auto* leaPos = reinterpret_cast<const uint8_t*>(bulletPropsVa + config::kBulletPropsPosLeaOffset);
        if (leaNeg[0] == 0x48 && leaNeg[1] == 0x8D && leaNeg[2] == 0x0D &&
            leaPos[0] == 0x4C && leaPos[1] == 0x8D && leaPos[2] == 0x05) {
            const uintptr_t negVa =
                mem::DecodeRipRelative(bulletPropsVa + config::kBulletPropsNegLeaOffset, 3, 7);
            const uintptr_t posVa =
                mem::DecodeRipRelative(bulletPropsVa + config::kBulletPropsPosLeaOffset, 3, 7);
            if (posVa != config::kUnset && negVa != config::kUnset &&
                mem::IsInsideModule(posVa, 0x68, mod) && mem::IsInsideModule(negVa, 0x68, mod)) {
                out.bulletPropsPosTableAddr = posVa;
                out.bulletPropsNegTableAddr = negVa;
            }
        }
    }

    const uintptr_t vmWriterVa = mem::FindUniquePatternInSpan(mod.text, config::kSigViewMatrixWriter);
    if (vmWriterVa != config::kUnset &&
        mem::IsInsideSpan(vmWriterVa, config::kViewMatrixWriterMovups0Offset + 7, mod.text)) {
        const auto* movups0 =
            reinterpret_cast<const uint8_t*>(vmWriterVa + config::kViewMatrixWriterMovups0Offset);
        if (movups0[0] == 0x0F && movups0[1] == 0x11 && movups0[2] == 0x15) {
            const uintptr_t vmVa =
                mem::DecodeRipRelative(vmWriterVa + config::kViewMatrixWriterMovups0Offset, 3, 7);
            if (vmVa != config::kUnset && mem::IsInsideModule(vmVa, 64, mod)) {
                out.viewMatrixAddr = vmVa;
                const uintptr_t camPosVa = vmVa + config::kViewMatrixToRenderCamPosDelta;
                if (mem::IsInsideModule(camPosVa, 12, mod)) {
                    out.renderCamPosAddr = camPosVa;
                }
            }
        }
    }

    const uintptr_t winMouseVa = mem::FindUniquePatternInSpan(mod.text, config::kSigWinMouseUpdate);
    if (winMouseVa != config::kUnset && mem::IsInsideSpan(winMouseVa, 32, mod.text)) {
        out.winMouseUpdate = winMouseVa;
    }

    if (out.gameContextPtrAddr == mod.base + config::kRvaGameContext) {
        if (out.myUnitPtrAddr == config::kUnset &&
            mem::IsInsideModule(mod.base + config::kRvaMyUnit, sizeof(uintptr_t), mod)) {
            out.myUnitPtrAddr = mod.base + config::kRvaMyUnit;
        }
        if (out.entityManagerAddr == config::kUnset &&
            mem::IsInsideModule(mod.base + config::kRvaEntityManager, 0x600, mod)) {
            out.entityManagerAddr = mod.base + config::kRvaEntityManager;
        }
        if (out.rocketListIndexAddr == config::kUnset &&
            mem::IsInsideModule(mod.base + config::kRvaRocketListIndexPtr, sizeof(uint32_t), mod)) {
            out.rocketListIndexAddr = mod.base + config::kRvaRocketListIndexPtr;
        }
        if (out.bulletListIndexAddr == config::kUnset &&
            mem::IsInsideModule(mod.base + config::kRvaBulletListIndexPtr, sizeof(uint32_t), mod)) {
            out.bulletListIndexAddr = mod.base + config::kRvaBulletListIndexPtr;
        }
        if (out.bulletPropsPosTableAddr == config::kUnset &&
            mem::IsInsideModule(mod.base + config::kRvaBulletPropsPosTable, 0x68, mod) &&
            mem::IsInsideModule(mod.base + config::kRvaBulletPropsNegTable, 0x68, mod)) {
            out.bulletPropsPosTableAddr = mod.base + config::kRvaBulletPropsPosTable;
            out.bulletPropsNegTableAddr = mod.base + config::kRvaBulletPropsNegTable;
        }
        if (out.viewMatrixAddr == config::kUnset &&
            mem::IsInsideModule(mod.base + config::kRvaViewMatrix, 64, mod)) {
            out.viewMatrixAddr = mod.base + config::kRvaViewMatrix;
            if (mem::IsInsideModule(mod.base + config::kRvaRenderCamPos, 12, mod)) {
                out.renderCamPosAddr = mod.base + config::kRvaRenderCamPos;
            }
        }
        if (out.winMouseUpdate == config::kUnset &&
            mem::IsInsideSpan(mod.base + config::kRvaWinMouseUpdate, 32, mod.text)) {
            out.winMouseUpdate = mod.base + config::kRvaWinMouseUpdate;
        }
    }
}

bool TryResolveByRvaFallback(const mem::ModuleSpan& mod, ResolvedTargets& out) noexcept {
    const uintptr_t sceneVa = mod.base + config::kRvaInputUpdateSceneEs;
    const uintptr_t hangarVa = mod.base + config::kRvaInputUpdateHangarEs;
    const uintptr_t createVa = mod.base + config::kRvaCreateDebugFreeCamera;
    const uintptr_t gameCtxVa = mod.base + config::kRvaGameContext;
    const uintptr_t inHangarVa = mod.base + config::kRvaInHangar;

    if (!mem::IsInsideSpan(sceneVa, config::kScenePrologueLen, mod.text) ||
        !mem::IsInsideSpan(hangarVa, config::kHangarPrologueLen, mod.text) ||
        !mem::IsInsideSpan(createVa, 16, mod.text) ||
        !mem::IsInsideModule(gameCtxVa, sizeof(uintptr_t), mod) ||
        !mem::IsInsideModule(inHangarVa, 1, mod)) {
        return false;
    }

    if (std::memcmp(
            reinterpret_cast<const void*>(sceneVa),
            config::kSceneExpectedPrologue.data(),
            config::kSceneExpectedPrologue.size()) != 0) {
        return false;
    }

    if (std::memcmp(
            reinterpret_cast<const void*>(hangarVa),
            config::kHangarExpectedPrologue.data(),
            config::kHangarExpectedPrologue.size()) != 0) {
        return false;
    }

    out.module = mod;
    out.inputUpdateSceneEs = sceneVa;
    out.inputUpdateHangarEs = hangarVa;
    out.createDebugFreeCamera = createVa;
    out.gameContextPtrAddr = gameCtxVa;
    out.inHangarFlagAddr = inHangarVa;
    out.freeCamOffset = config::kGameFreeCamOffset;
    out.resolvedByPattern = false;
    ResolveAuxiliarySymbols(mod, out);
    return true;
}

}

bool VerifyScenePrologueShape(uintptr_t addr) noexcept {
    if (!mem::IsValidUserPtr(addr)) {
        return false;
    }
    const auto* b = reinterpret_cast<const uint8_t*>(addr);
    return b[0] == 0x56 &&
           b[1] == 0x48 &&
           b[2] == 0x83 &&
           b[3] == 0xEC &&
           b[5] == 0x0F &&
           b[6] == 0x29 &&
           b[7] == 0x7C &&
           b[8] == 0x24 &&
           b[10] == 0x0F &&
           b[11] == 0x29 &&
           b[12] == 0x74 &&
           b[13] == 0x24;
}

bool VerifyHangarPrologueShape(uintptr_t addr) noexcept {
    if (!mem::IsValidUserPtr(addr)) {
        return false;
    }
    const auto* b = reinterpret_cast<const uint8_t*>(addr);
    return b[0] == 0x48 &&
           b[1] == 0x83 &&
           b[2] == 0xEC &&
           b[4] == 0x0F &&
           b[5] == 0x29 &&
           b[6] == 0x74 &&
           b[7] == 0x24 &&
           b[9] == 0xF3 &&
           b[10] == 0x0F &&
           b[11] == 0x10 &&
           b[12] == 0x71;
}

bool ResolveInSpan(const mem::ModuleSpan& mod, ResolvedTargets& out) noexcept {
    out = {};

    if (mod.base == 0 || mod.size == 0 || mod.text.base == 0 || mod.text.size == 0) {
        return false;
    }

    const uintptr_t sceneVa = mem::FindUniquePatternInSpan(mod.text, config::kSigInputUpdateSceneEs);
    const uintptr_t hangarVa = mem::FindUniquePatternInSpan(mod.text, config::kSigInputUpdateHangarEs);
    const uintptr_t createVa = mem::FindUniquePatternInSpan(mod.text, config::kSigCreateDebugFreeCamera);

    if (sceneVa != config::kUnset &&
        hangarVa != config::kUnset &&
        createVa != config::kUnset &&
        VerifyScenePrologueShape(sceneVa) &&
        VerifyHangarPrologueShape(hangarVa) &&
        mem::IsInsideSpan(hangarVa, config::kHangarFreeCamFieldMovOffset + 7, mod.text)) {
        const auto* movGameCtx = reinterpret_cast<const uint8_t*>(hangarVa + config::kHangarGameCtxMovOffset);
        const auto* movFreeCam = reinterpret_cast<const uint8_t*>(hangarVa + config::kHangarFreeCamFieldMovOffset);

        if (movGameCtx[0] == 0x48 && movGameCtx[1] == 0x8B && movGameCtx[2] == 0x05 &&
            movFreeCam[0] == 0x48 && movFreeCam[1] == 0x8B && movFreeCam[2] == 0x88) {
            const uintptr_t gameCtxVa = mem::DecodeRipRelative(hangarVa + config::kHangarGameCtxMovOffset, 3, 7);
            const uintptr_t inHangarVa = FindInHangarFlagInCreateFreeCam(createVa, mod);

            uint32_t fieldOffset = 0;
            std::memcpy(&fieldOffset, movFreeCam + 3, sizeof(fieldOffset));

            if (gameCtxVa != config::kUnset &&
                inHangarVa != config::kUnset &&
                mem::IsInsideModule(gameCtxVa, sizeof(uintptr_t), mod) &&
                mem::IsInsideModule(inHangarVa, 1, mod) &&
                fieldOffset >= 0x100 && fieldOffset <= 0x2000) {
                out.module = mod;
                out.inputUpdateSceneEs = sceneVa;
                out.inputUpdateHangarEs = hangarVa;
                out.createDebugFreeCamera = createVa;
                out.gameContextPtrAddr = gameCtxVa;
                out.inHangarFlagAddr = inHangarVa;
                out.freeCamOffset = static_cast<std::size_t>(fieldOffset);
                out.resolvedByPattern = true;
                ResolveAuxiliarySymbols(mod, out);
                return true;
            }
        }
    }

    return TryResolveByRvaFallback(mod, out);
}

bool ResolveAll(const wchar_t* moduleName, ResolvedTargets& out) noexcept {
    out = {};

    mem::ModuleSpan mod{};
    if (!mem::QueryModuleSpan(moduleName, mod)) {
        return false;
    }

    return ResolveInSpan(mod, out);
}

}
