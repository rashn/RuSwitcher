#pragma once
#include "input_safety.h"
#include "text_rules.h"
#include <objbase.h>
#include <uiautomation.h>
#include <wrl/client.h>
namespace ruswitcher {
enum class Request { Word, Selection, WordOrSelection, Line, AfterSpace, Undo };
using FieldId = std::vector<int>;
bool match_field(SAFEARRAY* ids,FieldId& field);
class Editor {
    using FocusCheck = bool (*)(const InputTarget&) noexcept;
    FocusCheck focused_;
    InputTarget target_{};
    bool native_{}, rich_{};
    size_t start_{}, end_{}, anchor_{}, cursor_{};
    Text snapshot_;
    FieldId field_;
    Microsoft::WRL::ComPtr<IUIAutomationTextRange> range_, selection_;
    bool native_state(Text& text, size_t& a, size_t& b) const;
    bool open_range(Request request, View expected);
    bool get_selection(Microsoft::WRL::ComPtr<IUIAutomationTextRange>& range);
public:
    explicit Editor(FocusCheck focused=still_focused) : focused_(focused) {}
    Text text;
    bool selected{};
    const FieldId& field() const { return field_; }
    size_t caret() const { return native_ ? cursor_ : Text::npos; }
    size_t caret_after(const Text& output) const { return native_ ? start_+output.size() : Text::npos; }
    bool open(const InputTarget& target, Request request, View expected = {});
    bool replace(const Text& output, const std::function<bool()>& current);
};
}
