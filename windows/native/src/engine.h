#pragma once

#include <windows.h>

namespace ruswitcher {

class Settings;
enum class Action { Convert, Line, Case, Switch, First, Second, Exclude, Space };
constexpr UINT kTriggerMessage = WM_APP + 1;
constexpr UINT kSuggestExclusion = WM_APP + 4;

class Engine {
public:
    Engine(HWND message_window, Settings& settings) noexcept;
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    bool install() noexcept;
    void dispatch(UINT_PTR generation) noexcept;
    void run(Action action, bool restore_focus = false) noexcept;
    void reset() noexcept;
    bool has_suggestion() const noexcept;
    void finish_suggestion(bool accept) noexcept;
    void shortcut(Action action) noexcept;
    void set_enabled(bool enabled) noexcept;
    bool enabled() const noexcept;
    void set_layout_pair(HKL first, HKL second) noexcept;
    void remember_foreground() noexcept;

private:
    struct Impl;
    Impl* impl_;
};

}  // namespace ruswitcher
