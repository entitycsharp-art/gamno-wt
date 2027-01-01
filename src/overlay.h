#pragma once

#include <atomic>

namespace wt::overlay {

class Renderer {
public:
    static Renderer& Instance() noexcept;

    bool Initialize() noexcept;
    void Shutdown() noexcept;
    bool IsInitialized() const noexcept { return initialized_.load(std::memory_order_acquire); }

private:
    Renderer() = default;
    ~Renderer() = default;

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    std::atomic<bool> initialized_{false};
};

}
