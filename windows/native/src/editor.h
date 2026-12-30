#pragma once
#include "input_safety.h"
#include "text_rules.h"
#include <objbase.h>
#include <uiautomation.h>
#include <wrl/client.h>
namespace ruswitcher {
enum class Request { Word, Selection, WordOrSelection, Manual, Line, AfterSpace, Undo };
// While typing, a nonempty selection may be an inline suggestion.
// Otherwise resolve the user's explicit command from the live caret.
constexpr Request manual_request(bool typing) {
    return typing ? Request::Word : Request::Manual;
}
using FieldId = std::vector<int>;
bool match_field(SAFEARRAY* ids,FieldId& field);
bool safe_value_change(View value, View before, View after);
class Editor {
    using FocusCheck = bool (*)(const InputTarget&) noexcept;
    FocusCheck focused_;
    InputTarget target_{};
    bool native_{}, rich_{}, confirmedValue_{};
    size_t start_{}, end_{}, anchor_{}, cursor_{};
    Text snapshot_;
    FieldId field_;
    Microsoft::WRL::ComPtr<IUIAutomationTextRange> range_, selection_;
    bool native_state(Text& text, size_t& a, size_t& b) const;
    bool open_range(Request request, View expected);
    bool get_selection(Microsoft::WRL::ComPtr<IUIAutomationTextRange>& range,
                       Microsoft::WRL::ComPtr<IUIAutomationElement>* field=nullptr);
    bool replace_value(const Text& output,const std::function<bool()>& current);
public:
    explicit Editor(FocusCheck focused=still_focused) : focused_(focused) {}
    Text text;
    bool selected{};
    const FieldId& field() const { return field_; }
    const InputTarget& target() const { return target_; }
    bool confirmed_value() const { return confirmedValue_; }
    size_t caret() const { return native_ ? cursor_ : Text::npos; }
    size_t caret_after(const Text& output) const { return native_ ? start_+output.size() : Text::npos; }
    bool open(const InputTarget& target, Request request, View expected = {});
    bool replace(const Text& output, const std::function<bool()>& current);
};
}
