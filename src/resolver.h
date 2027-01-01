#pragma once

#include "config.h"
#include "memory_utils.h"

#include <cstddef>
#include <cstdint>

namespace wt::resolve {

struct ResolvedTargets {
    mem::ModuleSpan module{};
    uintptr_t inputUpdateSceneEs = config::kUnset;
    uintptr_t inputUpdateHangarEs = config::kUnset;
    uintptr_t createDebugFreeCamera = config::kUnset;
    uintptr_t winMouseUpdate = config::kUnset;
    uintptr_t gameContextPtrAddr = config::kUnset;
    uintptr_t myUnitPtrAddr = config::kUnset;
    uintptr_t inHangarFlagAddr = config::kUnset;
    uintptr_t entityManagerAddr = config::kUnset;
    uintptr_t rocketListIndexAddr = config::kUnset;
    uintptr_t bulletListIndexAddr = config::kUnset;
    uintptr_t bulletPropsPosTableAddr = config::kUnset;
    uintptr_t bulletPropsNegTableAddr = config::kUnset;
    uintptr_t viewMatrixAddr = config::kUnset;
    uintptr_t renderCamPosAddr = config::kUnset;
    std::size_t freeCamOffset = config::kGameFreeCamOffset;
    bool resolvedByPattern = false;
};

bool ResolveInSpan(const mem::ModuleSpan& mod, ResolvedTargets& out) noexcept;
bool ResolveAll(const wchar_t* moduleName, ResolvedTargets& out) noexcept;
bool VerifyScenePrologueShape(uintptr_t addr) noexcept;
bool VerifyHangarPrologueShape(uintptr_t addr) noexcept;

}
