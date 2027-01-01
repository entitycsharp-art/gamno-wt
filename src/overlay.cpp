#include "overlay.h"
#include "admin.h"
#include "config.h"
#include "esp.h"
#include "ui_widgets.h"

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"

#include <MinHook.h>
#include <Windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace wt::overlay {

namespace {

enum class GraphicsApi {
    None,
    Dx11,
    Dx12
};

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using ResizeBuffersFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using ExecuteCommandListsFn = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
using ClipCursorFn = BOOL(WINAPI*)(const RECT*);
using SetCursorPosFn = BOOL(WINAPI*)(int, int);

struct Dx12FrameContext {
    ID3D12CommandAllocator* allocator = nullptr;
    ID3D12Resource* backBuffer = nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle{};
};

struct Dx12SrvAllocator {
    ID3D12DescriptorHeap* heap = nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE cpuStart{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpuStart{};
    UINT increment = 0;
    std::vector<UINT> freeIndices;
    std::mutex mutex;

    bool Init(ID3D12Device* dev, UINT capacity) {
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        desc.NumDescriptors = capacity;
        desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(dev->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap)))) {
            return false;
        }
        cpuStart = heap->GetCPUDescriptorHandleForHeapStart();
        gpuStart = heap->GetGPUDescriptorHandleForHeapStart();
        increment = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        freeIndices.clear();
        freeIndices.reserve(capacity);
        for (UINT i = capacity; i > 0; --i) {
            freeIndices.push_back(i - 1);
        }
        return true;
    }

    void Reset() {
        std::lock_guard<std::mutex> lock(mutex);
        freeIndices.clear();
        if (heap) {
            heap->Release();
            heap = nullptr;
        }
    }

    static void AllocCallback(
        ImGui_ImplDX12_InitInfo* info,
        D3D12_CPU_DESCRIPTOR_HANDLE* outCpu,
        D3D12_GPU_DESCRIPTOR_HANDLE* outGpu) {
        auto* self = static_cast<Dx12SrvAllocator*>(info->UserData);
        std::lock_guard<std::mutex> lock(self->mutex);
        if (self->freeIndices.empty()) {
            outCpu->ptr = 0;
            outGpu->ptr = 0;
            return;
        }
        const UINT idx = self->freeIndices.back();
        self->freeIndices.pop_back();
        outCpu->ptr = self->cpuStart.ptr + static_cast<SIZE_T>(idx) * self->increment;
        outGpu->ptr = self->gpuStart.ptr + static_cast<UINT64>(idx) * self->increment;
    }

    static void FreeCallback(
        ImGui_ImplDX12_InitInfo* info,
        D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle,
        D3D12_GPU_DESCRIPTOR_HANDLE) {
        auto* self = static_cast<Dx12SrvAllocator*>(info->UserData);
        if (!self || self->increment == 0 || cpuHandle.ptr < self->cpuStart.ptr) {
            return;
        }
        const UINT idx = static_cast<UINT>((cpuHandle.ptr - self->cpuStart.ptr) / self->increment);
        std::lock_guard<std::mutex> lock(self->mutex);
        self->freeIndices.push_back(idx);
    }
};

struct State {
    std::mutex renderMutex;
    std::mutex clipMutex;
    std::atomic<bool> shuttingDown{false};
    std::atomic<int32_t> inFlight{0};
    std::atomic<bool> menuOpen{true};

    void* presentTarget = nullptr;
    void* resizeTarget = nullptr;
    void* presentAltTarget = nullptr;
    void* resizeAltTarget = nullptr;
    void* execListsTarget = nullptr;
    void* clipCursorTarget = nullptr;
    void* setCursorPosTarget = nullptr;

    PresentFn origPresent = nullptr;
    ResizeBuffersFn origResizeBuffers = nullptr;
    PresentFn origPresentAlt = nullptr;
    ResizeBuffersFn origResizeBuffersAlt = nullptr;
    ExecuteCommandListsFn origExecuteCommandLists = nullptr;
    ClipCursorFn origClipCursor = nullptr;
    SetCursorPosFn origSetCursorPos = nullptr;

    RECT savedClipRect{};
    bool hasSavedClipRect = false;

    GraphicsApi api = GraphicsApi::None;
    bool imguiReady = false;
    HWND gameHwnd = nullptr;
    WNDPROC origWndProc = nullptr;
    ui::Fonts fonts{};

    ID3D11Device* dx11Device = nullptr;
    ID3D11DeviceContext* dx11Context = nullptr;
    ID3D11RenderTargetView* dx11Rtv = nullptr;

    ID3D12Device* dx12Device = nullptr;
    std::atomic<ID3D12CommandQueue*> dx12Queue{nullptr};
    ID3D12DescriptorHeap* dx12RtvHeap = nullptr;
    ID3D12GraphicsCommandList* dx12CmdList = nullptr;
    Dx12SrvAllocator dx12SrvAlloc{};
    std::vector<Dx12FrameContext> dx12Frames;

    int activeTab = 0;
};

State gState;

void CallOriginalClipCursor(const RECT* rect) noexcept {
    if (!gState.shuttingDown.load(std::memory_order_acquire) && gState.origClipCursor) {
        gState.origClipCursor(rect);
    } else {
        ClipCursor(rect);
    }
}

void ApplyMenuCursorState(bool open) noexcept {
    admin::Engine::Instance().SetMenuInputBlocked(open);
    if (open) {
        RECT currentClip{};
        if (GetClipCursor(&currentClip)) {
            const int clipW = currentClip.right - currentClip.left;
            const int clipH = currentClip.bottom - currentClip.top;
            const int screenW = GetSystemMetrics(SM_CXVIRTUALSCREEN);
            const int screenH = GetSystemMetrics(SM_CYVIRTUALSCREEN);
            if (clipW > 0 && clipH > 0 && (clipW < screenW || clipH < screenH)) {
                std::lock_guard<std::mutex> lock(gState.clipMutex);
                if (!gState.hasSavedClipRect) {
                    gState.savedClipRect = currentClip;
                    gState.hasSavedClipRect = true;
                }
            }
        }
        CallOriginalClipCursor(nullptr);
        ReleaseCapture();
    } else {
        RECT restoreRect{};
        bool shouldRestore = false;
        {
            std::lock_guard<std::mutex> lock(gState.clipMutex);
            if (gState.hasSavedClipRect) {
                restoreRect = gState.savedClipRect;
                shouldRestore = true;
            }
        }
        CallOriginalClipCursor(shouldRestore ? &restoreRect : nullptr);
    }
}

BOOL WINAPI HookClipCursor(const RECT* lpRect) {
    gState.inFlight.fetch_add(1, std::memory_order_acq_rel);

    const bool menuOpen =
        gState.menuOpen.load(std::memory_order_acquire) &&
        !gState.shuttingDown.load(std::memory_order_acquire);

    {
        std::lock_guard<std::mutex> lock(gState.clipMutex);
        if (lpRect != nullptr) {
            gState.savedClipRect = *lpRect;
            gState.hasSavedClipRect = true;
        } else if (!menuOpen) {
            gState.hasSavedClipRect = false;
        }
    }

    const BOOL res = menuOpen
                         ? (gState.origClipCursor ? gState.origClipCursor(nullptr) : TRUE)
                         : (gState.origClipCursor ? gState.origClipCursor(lpRect) : TRUE);
    gState.inFlight.fetch_sub(1, std::memory_order_acq_rel);
    return res;
}

BOOL WINAPI HookSetCursorPos(int x, int y) {
    gState.inFlight.fetch_add(1, std::memory_order_acq_rel);

    if (gState.menuOpen.load(std::memory_order_acquire) &&
        !gState.shuttingDown.load(std::memory_order_acquire)) {
        gState.inFlight.fetch_sub(1, std::memory_order_acq_rel);
        return TRUE;
    }

    const BOOL res = gState.origSetCursorPos ? gState.origSetCursorPos(x, y) : TRUE;
    gState.inFlight.fetch_sub(1, std::memory_order_acq_rel);
    return res;
}

void ReleaseDx11Rtv() noexcept {
    if (gState.dx11Rtv) {
        gState.dx11Rtv->Release();
        gState.dx11Rtv = nullptr;
    }
}

bool EnsureDx11Rtv(IDXGISwapChain* swapChain) noexcept {
    if (gState.dx11Rtv) {
        return true;
    }
    ID3D11Texture2D* backBuf = nullptr;
    if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuf))) || !backBuf) {
        return false;
    }
    const HRESULT hr = gState.dx11Device->CreateRenderTargetView(backBuf, nullptr, &gState.dx11Rtv);
    backBuf->Release();
    return SUCCEEDED(hr);
}

void ReleaseDx12Buffers() noexcept {
    for (auto& f : gState.dx12Frames) {
        if (f.backBuffer) {
            f.backBuffer->Release();
            f.backBuffer = nullptr;
        }
        if (f.allocator) {
            f.allocator->Release();
            f.allocator = nullptr;
        }
    }
    gState.dx12Frames.clear();
    if (gState.dx12CmdList) {
        gState.dx12CmdList->Release();
        gState.dx12CmdList = nullptr;
    }
    if (gState.dx12RtvHeap) {
        gState.dx12RtvHeap->Release();
        gState.dx12RtvHeap = nullptr;
    }
}

bool EnsureDx12Buffers(IDXGISwapChain3* swapChain) noexcept {
    if (!gState.dx12Frames.empty() && gState.dx12CmdList && gState.dx12RtvHeap) {
        return true;
    }
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swapChain->GetDesc(&desc)) || desc.BufferCount == 0 || desc.BufferCount > 8) {
        return false;
    }

    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
    rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = desc.BufferCount;
    rtvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(gState.dx12Device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&gState.dx12RtvHeap)))) {
        return false;
    }

    const UINT rtvStep = gState.dx12Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    D3D12_CPU_DESCRIPTOR_HANDLE rtvStart = gState.dx12RtvHeap->GetCPUDescriptorHandleForHeapStart();

    gState.dx12Frames.resize(desc.BufferCount);
    for (UINT i = 0; i < desc.BufferCount; ++i) {
        auto& frame = gState.dx12Frames[i];
        if (FAILED(gState.dx12Device->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&frame.allocator)))) {
            ReleaseDx12Buffers();
            return false;
        }
        if (FAILED(swapChain->GetBuffer(i, IID_PPV_ARGS(&frame.backBuffer)))) {
            ReleaseDx12Buffers();
            return false;
        }
        frame.rtvHandle.ptr = rtvStart.ptr + static_cast<SIZE_T>(i) * rtvStep;
        gState.dx12Device->CreateRenderTargetView(frame.backBuffer, nullptr, frame.rtvHandle);
    }

    if (FAILED(gState.dx12Device->CreateCommandList(
            0,
            D3D12_COMMAND_LIST_TYPE_DIRECT,
            gState.dx12Frames[0].allocator,
            nullptr,
            IID_PPV_ARGS(&gState.dx12CmdList)))) {
        ReleaseDx12Buffers();
        return false;
    }
    gState.dx12CmdList->Close();
    return true;
}

void RestoreWndProc() noexcept {
    if (gState.gameHwnd && gState.origWndProc) {
        SetWindowLongPtrW(gState.gameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(gState.origWndProc));
        gState.origWndProc = nullptr;
    }
}

void TeardownImGui() noexcept {
    RestoreWndProc();
    if (gState.imguiReady) {
        if (gState.api == GraphicsApi::Dx11) {
            ImGui_ImplDX11_Shutdown();
        } else if (gState.api == GraphicsApi::Dx12) {
            ImGui_ImplDX12_Shutdown();
        }
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        gState.imguiReady = false;
    }

    ReleaseDx11Rtv();
    if (gState.dx11Context) {
        gState.dx11Context->Release();
        gState.dx11Context = nullptr;
    }
    if (gState.dx11Device) {
        gState.dx11Device->Release();
        gState.dx11Device = nullptr;
    }

    ReleaseDx12Buffers();
    gState.dx12SrvAlloc.Reset();
    if (gState.dx12Device) {
        gState.dx12Device->Release();
        gState.dx12Device = nullptr;
    }
    gState.api = GraphicsApi::None;
}

LRESULT CALLBACK HookWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    gState.inFlight.fetch_add(1, std::memory_order_acq_rel);

    if (gState.shuttingDown.load(std::memory_order_acquire)) {
        const WNDPROC orig = gState.origWndProc;
        gState.inFlight.fetch_sub(1, std::memory_order_acq_rel);
        return orig ? CallWindowProcW(orig, hWnd, msg, wParam, lParam) : DefWindowProcW(hWnd, msg, wParam, lParam);
    }

    if (msg == WM_KEYDOWN && wParam == static_cast<WPARAM>(config::kKeyToggleMenu)) {
        if ((lParam & (1 << 30)) == 0) {
            const bool next = !gState.menuOpen.load(std::memory_order_acquire);
            gState.menuOpen.store(next, std::memory_order_release);
            ApplyMenuCursorState(next);
        }
        gState.inFlight.fetch_sub(1, std::memory_order_acq_rel);
        return 0;
    }

    const bool open = gState.menuOpen.load(std::memory_order_acquire);
    if (open && gState.imguiReady) {
        ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);
        if (msg == WM_SETCURSOR) {
            gState.inFlight.fetch_sub(1, std::memory_order_acq_rel);
            return TRUE;
        }
        const bool isMouse =
            (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) ||
            msg == WM_INPUT ||
            msg == WM_NCMOUSEMOVE;
        const bool isKey =
            msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_CHAR ||
            msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP;
        if (isMouse || (isKey && wParam != static_cast<WPARAM>(config::kKeyUnload))) {
            gState.inFlight.fetch_sub(1, std::memory_order_acq_rel);
            return 0;
        }
    }

    const WNDPROC orig = gState.origWndProc;
    gState.inFlight.fetch_sub(1, std::memory_order_acq_rel);
    return orig ? CallWindowProcW(orig, hWnd, msg, wParam, lParam) : DefWindowProcW(hWnd, msg, wParam, lParam);
}

bool InitializeRendererFromSwapChain(IDXGISwapChain* swapChain) noexcept {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swapChain->GetDesc(&desc)) || !desc.OutputWindow) {
        return false;
    }

    ID3D11Device* dev11 = nullptr;
    if (SUCCEEDED(swapChain->GetDevice(IID_PPV_ARGS(&dev11))) && dev11) {
        ID3D11DeviceContext* ctx11 = nullptr;
        dev11->GetImmediateContext(&ctx11);
        if (!ctx11) {
            dev11->Release();
            return false;
        }
        gState.dx11Device = dev11;
        gState.dx11Context = ctx11;
        gState.api = GraphicsApi::Dx11;

        if (!EnsureDx11Rtv(swapChain)) {
            TeardownImGui();
            return false;
        }

        ImGui::CreateContext();
        ui::ApplyHorizonTheme(gState.fonts);
        ImGui_ImplWin32_Init(desc.OutputWindow);
        ImGui_ImplDX11_Init(gState.dx11Device, gState.dx11Context);
        gState.imguiReady = true;
        gState.gameHwnd = desc.OutputWindow;
        gState.origWndProc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(gState.gameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HookWndProc)));
        ApplyMenuCursorState(gState.menuOpen.load(std::memory_order_acquire));
        return true;
    }

    ID3D12Device* dev12 = nullptr;
    if (SUCCEEDED(swapChain->GetDevice(IID_PPV_ARGS(&dev12))) && dev12) {
        ID3D12CommandQueue* queue = gState.dx12Queue.load(std::memory_order_acquire);
        if (!queue) {
            dev12->Release();
            return false;
        }
        IDXGISwapChain3* sc3 = nullptr;
        if (FAILED(swapChain->QueryInterface(IID_PPV_ARGS(&sc3))) || !sc3) {
            dev12->Release();
            return false;
        }

        gState.dx12Device = dev12;
        gState.api = GraphicsApi::Dx12;

        if (!gState.dx12SrvAlloc.Init(dev12, 64) || !EnsureDx12Buffers(sc3)) {
            sc3->Release();
            TeardownImGui();
            return false;
        }

        ImGui::CreateContext();
        ui::ApplyHorizonTheme(gState.fonts);
        ImGui_ImplWin32_Init(desc.OutputWindow);

        ImGui_ImplDX12_InitInfo initInfo{};
        initInfo.Device = gState.dx12Device;
        initInfo.CommandQueue = queue;
        initInfo.NumFramesInFlight = static_cast<int>(gState.dx12Frames.size());
        initInfo.RTVFormat = desc.BufferDesc.Format;
        initInfo.DSVFormat = DXGI_FORMAT_UNKNOWN;
        initInfo.SrvDescriptorHeap = gState.dx12SrvAlloc.heap;
        initInfo.SrvDescriptorAllocFn = &Dx12SrvAllocator::AllocCallback;
        initInfo.SrvDescriptorFreeFn = &Dx12SrvAllocator::FreeCallback;
        initInfo.UserData = &gState.dx12SrvAlloc;

        if (!ImGui_ImplDX12_Init(&initInfo)) {
            sc3->Release();
            TeardownImGui();
            return false;
        }

        sc3->Release();
        gState.imguiReady = true;
        gState.gameHwnd = desc.OutputWindow;
        gState.origWndProc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(gState.gameHwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HookWndProc)));
        ApplyMenuCursorState(gState.menuOpen.load(std::memory_order_acquire));
        return true;
    }

    return false;
}

void FormatDistance(float meters, char* buf, std::size_t bufSize) noexcept {
    if (meters >= 1000.0f) {
        std::snprintf(buf, bufSize, "%.1fkm", meters * 0.001f);
    } else {
        std::snprintf(buf, bufSize, "%.0fm", meters);
    }
}

void DrawOutlinedText(
    ImDrawList* dl,
    ImFont* font,
    float fontSize,
    const ImVec2& pos,
    ImU32 col,
    const char* text) noexcept {
    constexpr ImU32 kShadow = IM_COL32(8, 10, 14, 215);
    dl->AddText(font, fontSize, ImVec2(pos.x + 1.0f, pos.y + 1.0f), kShadow, text);
    dl->AddText(font, fontSize, pos, col, text);
}

void DrawDiamond(ImDrawList* dl, const ImVec2& c, float r, ImU32 col, float thickness) noexcept {
    const ImVec2 pts[4] = {
        ImVec2(c.x, c.y - r),
        ImVec2(c.x + r, c.y),
        ImVec2(c.x, c.y + r),
        ImVec2(c.x - r, c.y)
    };
    dl->AddPolyline(pts, 4, col, ImDrawFlags_Closed, thickness);
}

void DrawEspOverlay(const admin::AdminSettings& cfg, const esp::EspFrameSnapshot& snap) noexcept {
    if (!cfg.esp.enabled || !snap.hasMatrix) {
        return;
    }

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    if (display.x <= 1.0f || display.y <= 1.0f) {
        return;
    }

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) {
        return;
    }

    ImFont* mono = gState.fonts.mono ? gState.fonts.mono : ImGui::GetFont();
    ImFont* displayFont = gState.fonts.display ? gState.fonts.display : ImGui::GetFont();

    if (cfg.esp.showShells) {
        for (const auto& s : snap.shells) {
            const esp::ProjectResult head = esp::ProjectWorldToScreen(s.pos, snap.viewProj, display.x, display.y);
            if (!head.inFront || !head.onScreen) {
                continue;
            }

            const bool heavy = s.caliberMm >= 30.0f;
            const ImU32 col = s.isFriendly
                                  ? ui::Palette::kFriendly
                                  : (heavy ? ui::Palette::kShell : ui::Palette::kShellLight);

            const ImVec2 pHead(head.screen.x, head.screen.y);

            if (cfg.esp.showShellTrails && s.speedMs > 5.0f) {
                const float tailSec = heavy ? 0.045f : 0.025f;
                const esp::Vec3 tailWorld{
                    s.pos.x - s.vel.x * tailSec,
                    s.pos.y - s.vel.y * tailSec,
                    s.pos.z - s.vel.z * tailSec
                };
                const esp::ProjectResult tail = esp::ProjectWorldToScreen(tailWorld, snap.viewProj, display.x, display.y);
                if (tail.inFront) {
                    dl->AddLine(
                        ImVec2(tail.screen.x, tail.screen.y),
                        pHead,
                        col,
                        heavy ? 1.8f : 1.2f);
                }
            }

            const float dotR = heavy ? 2.6f : 1.8f;
            dl->AddCircleFilled(pHead, dotR, col);

            if (cfg.esp.showShellLabels && (heavy || s.distM <= 650.0f)) {
                char distBuf[16]{};
                FormatDistance(s.distM, distBuf, sizeof(distBuf));
                char label[48]{};
                std::snprintf(label, sizeof(label), "%s %s", s.tag, distBuf);
                DrawOutlinedText(dl, mono, 11.5f, ImVec2(pHead.x + 6.0f, pHead.y - 6.0f), col, label);
            }
        }
    }

    for (const auto& m : snap.missiles) {
        const bool isAam = (m.category == esp::MissileCategory::AirToAir);
        const bool threat = m.targetingMe || m.incomingThreat;
        const ImU32 col = threat
                              ? ui::Palette::kDanger
                              : (m.isFriendly ? ui::Palette::kFriendly : (isAam ? ui::Palette::kAam : ui::Palette::kAgs));

        const esp::ProjectResult proj = esp::ProjectWorldToScreen(m.pos, snap.viewProj, display.x, display.y);

        if (proj.inFront && proj.onScreen) {
            const ImVec2 p(proj.screen.x, proj.screen.y);

            if (cfg.esp.showMissileTrails && m.speedMs > 5.0f) {
                const esp::Vec3 tailWorld{
                    m.pos.x - m.vel.x * 0.25f,
                    m.pos.y - m.vel.y * 0.25f,
                    m.pos.z - m.vel.z * 0.25f
                };
                const esp::ProjectResult tail = esp::ProjectWorldToScreen(tailWorld, snap.viewProj, display.x, display.y);
                if (tail.inFront) {
                    dl->AddLine(
                        ImVec2(tail.screen.x, tail.screen.y),
                        p,
                        col,
                        threat ? 2.2f : 1.5f);
                }
            }

            if (threat) {
                DrawDiamond(dl, p, 10.5f, col, 2.2f);
                DrawDiamond(dl, p, 6.0f, IM_COL32(255, 230, 230, 240), 1.4f);
            } else if (isAam) {
                DrawDiamond(dl, p, 7.0f, col, 1.8f);
            } else {
                dl->AddRect(ImVec2(p.x - 5.5f, p.y - 5.5f), ImVec2(p.x + 5.5f, p.y + 5.5f), col, 0.0f, 0, 1.6f);
            }

            const char* catTag = isAam ? "AAM" : (m.guided ? "AGM" : "RKT");
            char distBuf[16]{};
            FormatDistance(m.distM, distBuf, sizeof(distBuf));

            char topLine[96]{};
            if (m.targetingMe) {
                std::snprintf(topLine, sizeof(topLine), "[LOCK] %s %s", catTag, m.name);
            } else if (m.incomingThreat) {
                std::snprintf(topLine, sizeof(topLine), "[INCOMING] %s %s", catTag, m.name);
            } else {
                std::snprintf(topLine, sizeof(topLine), "%s %s", catTag, m.name);
            }

            char subLine[48]{};
            std::snprintf(subLine, sizeof(subLine), "%s  %.0fm/s", distBuf, m.speedMs);

            const float textX = p.x + (threat ? 14.0f : 10.0f);
            DrawOutlinedText(dl, mono, threat ? 13.0f : 12.0f, ImVec2(textX, p.y - 11.0f), col, topLine);
            DrawOutlinedText(dl, mono, 11.0f, ImVec2(textX, p.y + 2.0f), ui::Palette::kInkPrimary, subLine);
        } else if (threat && cfg.esp.showLockOffscreenArrows) {
            const float cx = display.x * 0.5f;
            const float cy = display.y * 0.5f;
            const float rx = std::max(60.0f, cx - 54.0f);
            const float ry = std::max(60.0f, cy - 54.0f);
            const float dx = proj.edgeDir.x;
            const float dy = proj.edgeDir.y;

            const float ax = cx + dx * rx;
            const float ay = cy + dy * ry;
            const float px = -dy;
            const float py = dx;

            const ImVec2 tip(ax + dx * 10.0f, ay + dy * 10.0f);
            const ImVec2 baseL(ax - dx * 6.0f + px * 7.0f, ay - dy * 6.0f + py * 7.0f);
            const ImVec2 baseR(ax - dx * 6.0f - px * 7.0f, ay - dy * 6.0f - py * 7.0f);

            dl->AddTriangleFilled(tip, baseL, baseR, ui::Palette::kDanger);
            dl->AddTriangle(tip, baseL, baseR, IM_COL32(255, 240, 240, 220), 1.2f);

            char distBuf[16]{};
            FormatDistance(m.distM, distBuf, sizeof(distBuf));
            char arrowLabel[32]{};
            std::snprintf(arrowLabel, sizeof(arrowLabel), "%s %s", m.targetingMe ? "LOCK" : "INCOMING", distBuf);
            const ImVec2 sz = mono->CalcTextSizeA(12.0f, 200.0f, 0.0f, arrowLabel);
            DrawOutlinedText(
                dl,
                mono,
                12.0f,
                ImVec2(ax - dx * 22.0f - sz.x * 0.5f, ay - dy * 22.0f - sz.y * 0.5f),
                ui::Palette::kDanger,
                arrowLabel);
        }
    }

    if (cfg.esp.showLockWarning && snap.lockedOnMeCount > 0) {
        char distBuf[16]{};
        FormatDistance(snap.nearestLockedDistM, distBuf, sizeof(distBuf));
        char alertBuf[96]{};
        std::snprintf(
            alertBuf,
            sizeof(alertBuf),
            "MISSILE INCOMING  x%u  %s",
            snap.lockedOnMeCount,
            distBuf);

        const ImVec2 textSz = displayFont->CalcTextSizeA(16.0f, 600.0f, 0.0f, alertBuf);
        const float boxW = textSz.x + 32.0f;
        const float boxH = 30.0f;
        const float boxX = (display.x - boxW) * 0.5f;
        const float boxY = 34.0f;

        dl->AddRectFilled(
            ImVec2(boxX, boxY),
            ImVec2(boxX + boxW, boxY + boxH),
            IM_COL32(26, 12, 15, 225));
        dl->AddRect(
            ImVec2(boxX, boxY),
            ImVec2(boxX + boxW, boxY + boxH),
            ui::Palette::kDanger,
            0.0f,
            0,
            1.6f);
        dl->AddRectFilled(
            ImVec2(boxX, boxY),
            ImVec2(boxX + 4.0f, boxY + boxH),
            ui::Palette::kDanger);
        DrawOutlinedText(
            dl,
            displayFont,
            16.0f,
            ImVec2(boxX + 16.0f, boxY + (boxH - textSz.y) * 0.5f),
            ui::Palette::kDanger,
            alertBuf);
    }
}

void DrawControlWindow(
    admin::AdminSettings& cfg,
    const admin::TelemetrySnapshot& tel,
    bool& settingsDirty) noexcept {
    if (!gState.menuOpen.load(std::memory_order_acquire)) {
        return;
    }

    auto& eng = admin::Engine::Instance();

    const float targetH = gState.activeTab == 0 ? 250.0f : 492.0f;
    ImGui::SetNextWindowSize(ImVec2(332.0f, targetH), ImGuiCond_Always);

    constexpr ImGuiWindowFlags kWinFlags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    if (!ImGui::Begin("WT Freecam", nullptr, kWinFlags)) {
        ImGui::End();
        return;
    }

    const ImVec2 winPos = ImGui::GetWindowPos();
    const ImVec2 winSize = ImGui::GetWindowSize();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    constexpr float kTopBarH = 36.0f;

    dl->AddRectFilled(
        winPos,
        ImVec2(winPos.x + winSize.x, winPos.y + kTopBarH),
        ui::Palette::kBar);

    dl->AddLine(
        ImVec2(winPos.x, winPos.y + kTopBarH),
        ImVec2(winPos.x + winSize.x, winPos.y + kTopBarH),
        ui::Palette::kBorder,
        1.0f);

    ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
    if (ui::TopTab("Free Cam", gState.activeTab == 0, 108.0f)) {
        gState.activeTab = 0;
    }
    ImGui::SetCursorPos(ImVec2(108.0f, 0.0f));
    if (ui::TopTab("ESP", gState.activeTab == 1, 86.0f)) {
        gState.activeTab = 1;
    }
    ImGui::SetCursorPos(ImVec2(winSize.x - 74.0f, 6.0f));
    if (ui::GhostButton("Unload", ImVec2(64.0f, 24.0f))) {
        eng.RequestUnload();
    }

    ImGui::SetCursorPos(ImVec2(14.0f, kTopBarH + 12.0f));
    const ImVec2 bodySize(winSize.x - 28.0f, winSize.y - kTopBarH - 22.0f);
    ImGui::BeginChild("##body", bodySize, false);

    if (gState.activeTab == 0) {
        bool camActive = tel.freeCamActive;
        if (ui::ToggleRow("Free camera", &camActive, "T")) {
            eng.QueueToggleFreeCam();
        }
        if (ui::FlatSliderFloat("Speed", &cfg.freeCamSpeed, 0.5f, 300.0f, "%.1f m/s", gState.fonts.mono)) {
            settingsDirty = true;
        }
        if (ui::FlatSliderFloat("Turbo", &cfg.freeCamTurboMult, 1.0f, 15.0f, "%.1fx", gState.fonts.mono)) {
            settingsDirty = true;
        }
        if (ui::FlatSliderFloat("FOV", &cfg.freeCamFovDeg, config::kMinFovDeg, config::kMaxFovDeg, "%.0f deg", gState.fonts.mono)) {
            settingsDirty = true;
        }
        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        if (ui::GhostButton("Reset view", ImVec2(ImGui::GetContentRegionAvail().x, 28.0f))) {
            eng.QueueResetFreeCamView();
        }
    } else if (gState.activeTab == 1) {
        if (ui::ToggleRow("ESP", &cfg.esp.enabled)) {
            settingsDirty = true;
        }
        if (ui::ToggleRow("Air-to-air (AAM)", &cfg.esp.showAirToAir)) {
            settingsDirty = true;
        }
        if (ui::ToggleRow("Air-to-surface", &cfg.esp.showAirToSurface)) {
            settingsDirty = true;
        }
        if (ui::ToggleRow("Threat warning", &cfg.esp.showLockWarning)) {
            settingsDirty = true;
        }
        if (ui::ToggleRow("Off-screen arrows", &cfg.esp.showLockOffscreenArrows)) {
            settingsDirty = true;
        }
        if (ui::ToggleRow("Friendly missiles", &cfg.esp.showFriendlyMissiles)) {
            settingsDirty = true;
        }
        if (ui::FlatSliderFloat("Missile range", &cfg.esp.maxMissileDistM, 1000.0f, 50000.0f, "%.0f m", gState.fonts.mono)) {
            settingsDirty = true;
        }

        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0.0f, 4.0f));

        if (ui::ToggleRow("Shells & bullets", &cfg.esp.showShells)) {
            settingsDirty = true;
        }
        if (ui::ToggleRow("Friendly shells", &cfg.esp.showFriendlyShells)) {
            settingsDirty = true;
        }
        if (ui::ToggleRow("Shell labels", &cfg.esp.showShellLabels)) {
            settingsDirty = true;
        }
        bool trails = cfg.esp.showMissileTrails || cfg.esp.showShellTrails;
        if (ui::ToggleRow("Trails", &trails)) {
            cfg.esp.showMissileTrails = trails;
            cfg.esp.showShellTrails = trails;
            settingsDirty = true;
        }
        if (ui::FlatSliderFloat("Min caliber", &cfg.esp.minShellCaliberMm, 0.0f, 155.0f, "%.0f mm", gState.fonts.mono)) {
            settingsDirty = true;
        }
        if (ui::FlatSliderFloat("Shell range", &cfg.esp.maxShellDistM, 300.0f, 10000.0f, "%.0f m", gState.fonts.mono)) {
            settingsDirty = true;
        }
    }

    ImGui::EndChild();
    ImGui::End();
}

void RenderUiAndEsp() noexcept {
    auto& eng = admin::Engine::Instance();
    admin::AdminSettings cfg = eng.GetSettings();
    const admin::TelemetrySnapshot tel = eng.GetTelemetry();
    const esp::EspFrameSnapshot snap = eng.GetEspSnapshot();
    bool settingsDirty = false;

    DrawEspOverlay(cfg, snap);
    DrawControlWindow(cfg, tel, settingsDirty);

    if (settingsDirty) {
        eng.SetSettings(cfg);
    }
}

void RenderFrame(IDXGISwapChain* swapChain) noexcept {
    if (!gState.imguiReady) {
        if (!InitializeRendererFromSwapChain(swapChain)) {
            return;
        }
    }

    ImGui::GetIO().MouseDrawCursor = gState.menuOpen.load(std::memory_order_acquire);

    if (gState.api == GraphicsApi::Dx11) {
        if (!EnsureDx11Rtv(swapChain)) {
            return;
        }
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        RenderUiAndEsp();
        ImGui::Render();
        gState.dx11Context->OMSetRenderTargets(1, &gState.dx11Rtv, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        return;
    }

    if (gState.api == GraphicsApi::Dx12) {
        ID3D12CommandQueue* queue = gState.dx12Queue.load(std::memory_order_acquire);
        if (!queue) {
            return;
        }
        IDXGISwapChain3* sc3 = nullptr;
        if (FAILED(swapChain->QueryInterface(IID_PPV_ARGS(&sc3))) || !sc3) {
            return;
        }
        if (!EnsureDx12Buffers(sc3)) {
            sc3->Release();
            return;
        }

        const UINT idx = sc3->GetCurrentBackBufferIndex();
        sc3->Release();
        if (idx >= gState.dx12Frames.size()) {
            return;
        }

        auto& frame = gState.dx12Frames[idx];
        ImGui_ImplDX12_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        RenderUiAndEsp();
        ImGui::Render();

        frame.allocator->Reset();
        gState.dx12CmdList->Reset(frame.allocator, nullptr);

        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = frame.backBuffer;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        gState.dx12CmdList->ResourceBarrier(1, &barrier);

        gState.dx12CmdList->OMSetRenderTargets(1, &frame.rtvHandle, FALSE, nullptr);
        ID3D12DescriptorHeap* heaps[1] = {gState.dx12SrvAlloc.heap};
        gState.dx12CmdList->SetDescriptorHeaps(1, heaps);
        ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), gState.dx12CmdList);

        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        gState.dx12CmdList->ResourceBarrier(1, &barrier);
        gState.dx12CmdList->Close();

        ID3D12CommandList* lists[1] = {gState.dx12CmdList};
        if (gState.origExecuteCommandLists) {
            gState.origExecuteCommandLists(queue, 1, lists);
        } else {
            queue->ExecuteCommandLists(1, lists);
        }
    }
}

HRESULT STDMETHODCALLTYPE HookPresentCommon(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags, PresentFn orig) {
    gState.inFlight.fetch_add(1, std::memory_order_acq_rel);

    if (!gState.shuttingDown.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lock(gState.renderMutex);
        if (!gState.shuttingDown.load(std::memory_order_acquire)) {
            RenderFrame(swapChain);
        }
    }

    const HRESULT hr = orig ? orig(swapChain, syncInterval, flags) : S_OK;
    gState.inFlight.fetch_sub(1, std::memory_order_acq_rel);
    return hr;
}

HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
    return HookPresentCommon(swapChain, syncInterval, flags, gState.origPresent);
}

HRESULT STDMETHODCALLTYPE HookPresentAlt(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
    return HookPresentCommon(swapChain, syncInterval, flags, gState.origPresentAlt);
}

HRESULT STDMETHODCALLTYPE HookResizeBuffersCommon(
    IDXGISwapChain* swapChain,
    UINT bufferCount,
    UINT width,
    UINT height,
    DXGI_FORMAT newFormat,
    UINT swapChainFlags,
    ResizeBuffersFn orig) {
    gState.inFlight.fetch_add(1, std::memory_order_acq_rel);

    {
        std::lock_guard<std::mutex> lock(gState.renderMutex);
        if (gState.api == GraphicsApi::Dx11) {
            ReleaseDx11Rtv();
        } else if (gState.api == GraphicsApi::Dx12) {
            ReleaseDx12Buffers();
        }
    }

    const HRESULT hr = orig ? orig(swapChain, bufferCount, width, height, newFormat, swapChainFlags) : S_OK;
    gState.inFlight.fetch_sub(1, std::memory_order_acq_rel);
    return hr;
}

HRESULT STDMETHODCALLTYPE HookResizeBuffers(
    IDXGISwapChain* swapChain,
    UINT bufferCount,
    UINT width,
    UINT height,
    DXGI_FORMAT newFormat,
    UINT swapChainFlags) {
    return HookResizeBuffersCommon(
        swapChain, bufferCount, width, height, newFormat, swapChainFlags, gState.origResizeBuffers);
}

HRESULT STDMETHODCALLTYPE HookResizeBuffersAlt(
    IDXGISwapChain* swapChain,
    UINT bufferCount,
    UINT width,
    UINT height,
    DXGI_FORMAT newFormat,
    UINT swapChainFlags) {
    return HookResizeBuffersCommon(
        swapChain, bufferCount, width, height, newFormat, swapChainFlags, gState.origResizeBuffersAlt);
}

void STDMETHODCALLTYPE HookExecuteCommandLists(
    ID3D12CommandQueue* queue,
    UINT numCommandLists,
    ID3D12CommandList* const* commandLists) {
    gState.inFlight.fetch_add(1, std::memory_order_acq_rel);

    if (!gState.dx12Queue.load(std::memory_order_acquire) && queue) {
        if (queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
            gState.dx12Queue.store(queue, std::memory_order_release);
        }
    }

    const ExecuteCommandListsFn orig = gState.origExecuteCommandLists;
    if (orig) {
        orig(queue, numCommandLists, commandLists);
    }
    gState.inFlight.fetch_sub(1, std::memory_order_acq_rel);
}

bool ProbeDx11Vtable(HWND dummyHwnd, void*& outPresent, void*& outResize) noexcept {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = dummyHwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    IDXGISwapChain* sc = nullptr;
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    D3D_FEATURE_LEVEL fl{};
    const HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        0,
        nullptr,
        0,
        D3D11_SDK_VERSION,
        &sd,
        &sc,
        &dev,
        &fl,
        &ctx);
    if (FAILED(hr) || !sc) {
        return false;
    }

    void** vtable = *reinterpret_cast<void***>(sc);
    outPresent = vtable[8];
    outResize = vtable[13];

    sc->Release();
    if (ctx) {
        ctx->Release();
    }
    if (dev) {
        dev->Release();
    }
    return true;
}

bool ProbeDx12Vtable(HWND dummyHwnd, void*& outPresent, void*& outResize, void*& outExecLists) noexcept {
    IDXGIFactory4* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || !factory) {
        return false;
    }

    ID3D12Device* dev = nullptr;
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev))) || !dev) {
        factory->Release();
        return false;
    }

    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ID3D12CommandQueue* queue = nullptr;
    if (FAILED(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue))) || !queue) {
        dev->Release();
        factory->Release();
        return false;
    }

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 64;
    sd.BufferDesc.Height = 64;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = dummyHwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

    IDXGISwapChain* sc = nullptr;
    const HRESULT hr = factory->CreateSwapChain(queue, &sd, &sc);
    if (FAILED(hr) || !sc) {
        queue->Release();
        dev->Release();
        factory->Release();
        return false;
    }

    void** scVtable = *reinterpret_cast<void***>(sc);
    void** qVtable = *reinterpret_cast<void***>(queue);
    outPresent = scVtable[8];
    outResize = scVtable[13];
    outExecLists = qVtable[10];

    sc->Release();
    queue->Release();
    dev->Release();
    factory->Release();
    return true;
}

}

Renderer& Renderer::Instance() noexcept {
    static Renderer instance;
    return instance;
}

bool Renderer::Initialize() noexcept {
    if (initialized_.load(std::memory_order_acquire)) {
        return true;
    }

    gState.shuttingDown.store(false, std::memory_order_release);
    gState.menuOpen.store(true, std::memory_order_release);
    gState.dx12Queue.store(nullptr, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(gState.clipMutex);
        gState.hasSavedClipRect = false;
        gState.savedClipRect = {};
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"WTFreecamDummyWndClass";
    RegisterClassExW(&wc);

    HWND dummy = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"",
        WS_OVERLAPPEDWINDOW,
        0,
        0,
        64,
        64,
        nullptr,
        nullptr,
        wc.hInstance,
        nullptr);
    if (!dummy) {
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    void* dx11Present = nullptr;
    void* dx11Resize = nullptr;
    void* dx12Present = nullptr;
    void* dx12Resize = nullptr;
    void* execListsAddr = nullptr;

    const bool gotDx11 = ProbeDx11Vtable(dummy, dx11Present, dx11Resize);
    const bool gotDx12 = ProbeDx12Vtable(dummy, dx12Present, dx12Resize, execListsAddr);

    DestroyWindow(dummy);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);

    void* presentAddr = gotDx11 ? dx11Present : dx12Present;
    void* resizeAddr = gotDx11 ? dx11Resize : dx12Resize;
    void* presentAltAddr = (gotDx11 && gotDx12 && dx12Present != dx11Present) ? dx12Present : nullptr;
    void* resizeAltAddr = (gotDx11 && gotDx12 && dx12Resize != dx11Resize) ? dx12Resize : nullptr;

    if (!presentAddr || !resizeAddr) {
        return false;
    }

    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    void* clipCursorAddr = user32 ? reinterpret_cast<void*>(GetProcAddress(user32, "ClipCursor")) : nullptr;
    void* setCursorPosAddr = user32 ? reinterpret_cast<void*>(GetProcAddress(user32, "SetCursorPos")) : nullptr;

    std::vector<void*> created;
    auto createOne = [&](void* target, void* detour, void** orig) -> bool {
        if (!target) {
            return true;
        }
        if (MH_CreateHook(target, detour, orig) != MH_OK) {
            return false;
        }
        created.push_back(target);
        return true;
    };

    const bool okCreate =
        createOne(presentAddr, reinterpret_cast<void*>(&HookPresent), reinterpret_cast<void**>(&gState.origPresent)) &&
        createOne(resizeAddr, reinterpret_cast<void*>(&HookResizeBuffers), reinterpret_cast<void**>(&gState.origResizeBuffers)) &&
        createOne(presentAltAddr, reinterpret_cast<void*>(&HookPresentAlt), reinterpret_cast<void**>(&gState.origPresentAlt)) &&
        createOne(resizeAltAddr, reinterpret_cast<void*>(&HookResizeBuffersAlt), reinterpret_cast<void**>(&gState.origResizeBuffersAlt)) &&
        createOne(execListsAddr, reinterpret_cast<void*>(&HookExecuteCommandLists), reinterpret_cast<void**>(&gState.origExecuteCommandLists)) &&
        createOne(clipCursorAddr, reinterpret_cast<void*>(&HookClipCursor), reinterpret_cast<void**>(&gState.origClipCursor)) &&
        createOne(setCursorPosAddr, reinterpret_cast<void*>(&HookSetCursorPos), reinterpret_cast<void**>(&gState.origSetCursorPos));

    if (!okCreate) {
        for (void* t : created) {
            MH_RemoveHook(t);
        }
        return false;
    }

    for (std::size_t i = 0; i < created.size(); ++i) {
        if (MH_EnableHook(created[i]) != MH_OK) {
            for (std::size_t j = 0; j < i; ++j) {
                MH_DisableHook(created[j]);
            }
            for (void* t : created) {
                MH_RemoveHook(t);
            }
            return false;
        }
    }

    gState.presentTarget = presentAddr;
    gState.resizeTarget = resizeAddr;
    gState.presentAltTarget = presentAltAddr;
    gState.resizeAltTarget = resizeAltAddr;
    gState.execListsTarget = execListsAddr;
    gState.clipCursorTarget = clipCursorAddr;
    gState.setCursorPosTarget = setCursorPosAddr;
    initialized_.store(true, std::memory_order_release);
    return true;
}

void Renderer::Shutdown() noexcept {
    if (!initialized_.exchange(false, std::memory_order_acq_rel)) {
        return;
    }

    gState.shuttingDown.store(true, std::memory_order_release);
    gState.menuOpen.store(false, std::memory_order_release);
    admin::Engine::Instance().SetMenuInputBlocked(false);
    RestoreWndProc();

    void* targets[7] = {
        gState.setCursorPosTarget,
        gState.clipCursorTarget,
        gState.execListsTarget,
        gState.resizeAltTarget,
        gState.presentAltTarget,
        gState.resizeTarget,
        gState.presentTarget
    };
    for (void* t : targets) {
        if (t) {
            MH_DisableHook(t);
        }
    }

    {
        std::lock_guard<std::mutex> lock(gState.renderMutex);
        TeardownImGui();
    }

    for (int i = 0; i < 400 && gState.inFlight.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(5);
    }
    Sleep(50);

    {
        RECT restoreRect{};
        bool shouldRestore = false;
        {
            std::lock_guard<std::mutex> lock(gState.clipMutex);
            if (gState.hasSavedClipRect) {
                restoreRect = gState.savedClipRect;
                shouldRestore = true;
            }
        }
        ClipCursor(shouldRestore ? &restoreRect : nullptr);
    }

    gState.origPresent = nullptr;
    gState.origResizeBuffers = nullptr;
    gState.origPresentAlt = nullptr;
    gState.origResizeBuffersAlt = nullptr;
    gState.origExecuteCommandLists = nullptr;
    gState.origClipCursor = nullptr;
    gState.origSetCursorPos = nullptr;

    for (void* t : targets) {
        if (t) {
            MH_RemoveHook(t);
        }
    }
    gState.setCursorPosTarget = nullptr;
    gState.clipCursorTarget = nullptr;
    gState.execListsTarget = nullptr;
    gState.resizeAltTarget = nullptr;
    gState.presentAltTarget = nullptr;
    gState.resizeTarget = nullptr;
    gState.presentTarget = nullptr;
}

}
