#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ruswitcher {
using Text = std::wstring;
using View = std::wstring_view;
enum class Mode { Smart, Direction, ByText };
struct Options {
    Mode mode{Mode::Smart};
    bool automatic{}, two_caps{}, typos{}, expansions{}, remember{}, hotkeys{}, suggest{};
    bool hide_tray{};
    DWORD trigger{VK_CONTROL};
    Text deny, always, apps, abbreviations;
};
struct Decision {
    Text text;
    HKL layout{};
};
struct KeyOutput {
    Text text;
    bool dead{};
};
class Composer {
    Text result_, accent_;
public:
    bool append(const KeyOutput& key);
    Text finish() const { return result_ + accent_; }
};
using Dictionary = std::function<bool(HKL, const Text&)>;
bool system_word(HKL layout, const Text& lower);
void release_dictionaries();
void prepare_dictionaries(HKL first, HKL second, const Options& options);
bool listed(View words, View word);
Text cycle_case(View text, bool selection, unsigned& step);
struct Span { size_t start{}, end{}; };
Span word_span(View text, size_t caret, bool space);
Span line_span(View text, size_t caret);
class Mapping {
    struct Entry { wchar_t from; KeyOutput to; DWORD scan; bool shift; };
    std::vector<Entry> keys_;
    const Entry* find(wchar_t from) const;
public:
    HKL source, target;
    Mapping(HKL from, HKL to);
    Text flip(View token, bool preserve_suffix = true) const;
    Text manual(View token, const Dictionary& valid) const;
    Decision at_caret(View text, const Dictionary& valid) const;
    Text typo(View typed, const Dictionary& valid) const;
    Decision automatic(View word, const Options& options, const Dictionary& valid) const;
    Decision selection(View text, Mode mode, const Dictionary& valid) const;
};
}
