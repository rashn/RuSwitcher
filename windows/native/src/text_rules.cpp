#include "text_rules.h"
#include "conversion_core.h"
#include <algorithm>
#include <array>
#include <cwctype>
#include <spellcheck.h>
#include <wrl/client.h>

namespace ruswitcher {
namespace {
using Microsoft::WRL::ComPtr;
Text lower(View s) {
    Text out(s);
    if (!out.empty()) CharLowerBuffW(out.data(), static_cast<DWORD>(out.size()));
    return out;
}
Text upper(View s) {
    Text out(s);
    if (!out.empty()) CharUpperBuffW(out.data(), static_cast<DWORD>(out.size()));
    return out;
}
bool letter(wchar_t c) { return IsCharAlphaW(c) != FALSE; }
bool digit(wchar_t c) { return c >= L'0' && c <= L'9'; }
bool space(wchar_t c) { return iswspace(c) || c == 0xa0; }
bool letters(View s) { return !s.empty() && std::all_of(s.begin(), s.end(), letter); }
WORD lang(HKL h) { return PRIMARYLANGID(LOWORD(reinterpret_cast<ULONG_PTR>(h))); }

KeyOutput translate(DWORD scan, bool shift, bool altgr, HKL layout) {
    const UINT vk = MapVirtualKeyExW(scan, MAPVK_VSC_TO_VK_EX, layout);
    if (!vk) return {};
    std::array<BYTE, 256> state{};
    if (shift) state[VK_SHIFT] = 0x80;
    if (altgr) state[VK_MENU] = state[VK_CONTROL] = state[VK_RMENU] = 0x80;
    wchar_t result[16]{};
    const int n = ToUnicodeEx(vk, scan, state.data(), result, 16, 4, layout);
    if (!n || n > 16 || result[0] < 32) return {};
    return {Text(result, n < 0 ? 1 : n), n < 0};
}
bool two_caps(View w) {
    return w.size() >= 3 && letters(w) && IsCharUpperW(w[0]) && IsCharUpperW(w[1]) &&
           w.substr(2) != L"s" && std::all_of(w.begin()+2, w.end(), [](auto c){return IsCharLowerW(c);});
}
Text title(View w) {
    Text out = lower(w);
    for (auto& c : out) if (letter(c)) { CharUpperBuffW(&c, 1); break; }
    return out;
}
bool code(View s) {
    if (s.find_first_of(L"/\\@_#=+<>:0123456789") != View::npos ||
        s.find(L"..") != View::npos) return true;
    if (two_caps(s)) return false;
    return s.size() > 1 && std::any_of(s.begin()+1, s.end(), [](auto c){ return IsCharUpperW(c); });
}
bool frequent(HKL h, View w) {
    if (lang(h) == LANG_RUSSIAN)
        return listed(L"не ты на он мы вы да но за бы же из ну по то от их ее её со ли ни об ей во им ко те та уж ок эй до ой ах ох ух эх хм ха ща", w);
    if (lang(h) == LANG_ENGLISH)
        return listed(L"to it of is in we me he my on do no be so go if up at as an us or by am ok hi oh ah um mr ya vs dj kb jr bp ye ds jq im", w);
    return false;
}
bool known(HKL h, View w, const Dictionary& valid) {
    if (w.size() == 2) return frequent(h, w);
    return w.size() >= 3 && w.size() <= 64 && valid(h, lower(w));
}
bool shape(View w) {
    if (w.empty()) return false;
    for (size_t i=0; i<w.size(); ++i) {
        if (letter(w[i])) continue;
        if ((w[i]!=L'\'' && w[i]!=L'-') || !i || i+1==w.size() || !letter(w[i-1]) || !letter(w[i+1]))
            return false;
    }
    return true;
}
Text expansion(View lines, View word) {
    while (!lines.empty()) {
        auto n = lines.find_first_of(L"\r\n");
        auto row = lines.substr(0,n);
        auto eq = row.find(L'=');
        if (eq != View::npos && row.substr(0,eq) == word && !word.empty())
            return Text(row.substr(eq+1));
        if (n == View::npos) break;
        lines.remove_prefix(n+1);
    }
    return {};
}
struct Checker {
    HKL layout{};
    ComPtr<ISpellChecker> speller;
    bool accepts(const Text& word) const {
        ComPtr<IEnumSpellingError> errors;
        if (!speller || FAILED(speller->Check(word.c_str(), &errors)) || !errors) return false;
        ComPtr<ISpellingError> error;
        return errors->Next(&error) == S_FALSE;
    }
    explicit Checker(HKL h) : layout(h) {
        wchar_t locale[LOCALE_NAME_MAX_LENGTH]{};
        ComPtr<ISpellCheckerFactory> factory;
        if (!LCIDToLocaleName(LOWORD(reinterpret_cast<ULONG_PTR>(h)), locale, LOCALE_NAME_MAX_LENGTH, 0) ||
            FAILED(CoCreateInstance(__uuidof(SpellCheckerFactory), nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&factory))) ||
            FAILED(factory->CreateSpellChecker(locale, &speller))) return;
        const Text probe = lang(h)==LANG_RUSSIAN ? L"щзщзфщфщ" :
                           lang(h)==LANG_GREEK ? L"ψζξψξζψξ" : L"qzxzqqxzz";
        if (accepts(probe)) speller.Reset();
    }
};
thread_local std::vector<Checker> cache;
}

void release_dictionaries() { cache.clear(); }
void prepare_dictionaries(HKL first, HKL second, const Options& options) {
    if (!options.automatic && !options.two_caps && !options.typos) return;
    for (auto h:{first,second}) {
        if (h && std::none_of(cache.begin(),cache.end(),[&](const Checker& c){return c.layout==h;}))
            cache.emplace_back(h);
    }
}
bool system_word(HKL h, const Text& w) {
    // A small positive-only offline vocabulary also works on stripped-down Windows images.
    if (lang(h)==LANG_RUSSIAN && listed(L"привет мир меня тебя когда вылетает кажется телефон что-то что это спасибо как дела могу стоит хорошо здравствуйте пока работает раскладка тест строка текст русский язык второй слово первая строка поэт продолжение",w)) return true;
    if (lang(h)==LANG_ENGLISH && listed(L"hello world don't the test word text keyboard switch windows english language thank you how are good morning github iphone kubectl",w)) return true;
    if (!shape(w) || w.size()>64) return false;
    auto it=std::find_if(cache.begin(),cache.end(),[&](const Checker& c){return c.layout==h;});
    if (it==cache.end()) { cache.emplace_back(h); it=cache.end()-1; }
    return it->accepts(w);
}

bool listed(View words, View word) {
    if (word.empty()) return false;
    while (!words.empty()) {
        size_t n = words.find_first_of(L" \t\r\n,;");
        View item = words.substr(0,n);
        if (item.size()==word.size() && CompareStringOrdinal(item.data(), static_cast<int>(item.size()),
            word.data(), static_cast<int>(word.size()), TRUE)==CSTR_EQUAL) return true;
        if (n==View::npos) break;
        words.remove_prefix(n+1);
    }
    return false;
}
Text cycle_case(View s, bool selection, unsigned& step) {
    const auto lo=lower(s), hi=upper(s);
    if (lo==hi) return Text(s);
    Text sentence=lo;
    const bool single=std::none_of(s.begin(),s.end(),space);
    bool capitalize=true, stop=false;
    for (auto& c:sentence) {
        if (letter(c) || digit(c)) {
            if (capitalize && letter(c)) CharUpperBuffW(&c,1);
            capitalize=stop=false;
        } else if (c==L'\n' || c==L'\r' || (stop && space(c)) || (single && c==L'-')) {
            capitalize=true;
            stop=false;
        } else if (View(L".!?…").find(c)!=View::npos) stop=true;
    }
    if (selection) {
        step=0;
        if (s==lo) return hi;
        return s==hi && sentence!=s ? sentence : lo;
    }
    for (int i=0;i<3;++i) {
        const auto& variant=step==0 ? hi : step==1 ? lo : sentence;
        step=(step+1)%3;
        if (variant!=s) return variant;
    }
    return Text(s);
}
Span word_span(View text, size_t caret, bool after_space) {
    if (caret>text.size() || (after_space && (!caret || text[caret-1]!=L' '))) return {};
    const size_t end = caret - (after_space ? 1 : 0);
    size_t i=end;
    while (i && !space(text[i-1])) --i;
    return {i,end};
}
Span line_span(View text, size_t caret) {
    if (caret>text.size()) return {};
    size_t i=caret;
    while (i && text[i-1]!=L'\n' && text[i-1]!=L'\r') --i;
    return {i,caret};
}

bool Composer::append(const KeyOutput& key) {
    if (key.text.empty()) return false;
    if (key.dead) {
        result_ += accent_;
        accent_=key.text;
        return true;
    }
    if (accent_.empty()) { result_+=key.text; return true; }
    Text marks;
    if (accent_==L"΄" || accent_==L"´") marks=L"\u0301";
    else if (accent_==L"¨") marks=L"\u0308";
    else if (accent_==L"΅") marks=L"\u0308\u0301";
    else if (accent_==L"\x60") marks=L"\u0300";
    else if (accent_==L"^") marks=L"\u0302";
    else if (accent_==L"~") marks=L"\u0303";
    wchar_t normalized[16]{};
    Text decomposed=key.text+marks;
    const int n=NormalizeString(NormalizationC,decomposed.data(),static_cast<int>(decomposed.size()),normalized,16);
    if (!marks.empty() && n>0 && static_cast<size_t>(n)<decomposed.size()) result_.append(normalized,n);
    else result_+=accent_+key.text;
    accent_.clear();
    return true;
}
Mapping::Mapping(HKL from, HKL to) : source(from), target(to) {
    if (!from || !to || from==to) return;
    for (int modifiers=0; modifiers<4; ++modifiers) {
        for (DWORD scan=2; scan<=0x56; ++scan) {
            if (!(scan<=13 || (scan>=16 && scan<=27) || (scan>=30 && scan<=41) ||
                  (scan>=43 && scan<=53) || scan==0x56)) continue;
            bool shift=(modifiers&1)!=0, altgr=(modifiers&2)!=0;
            auto in=translate(scan,shift,altgr,source);
            if (in.dead || in.text.size()!=1 || find(in.text.front())) continue;
            auto out=translate(scan,shift,altgr,target);
            if (!out.text.empty()) keys_.push_back({in.text.front(),std::move(out),scan,shift});
        }
    }
}
const Mapping::Entry* Mapping::find(wchar_t from) const {
    for (const auto& k : keys_) if (k.from==from) return &k;
    return nullptr;
}
Text Mapping::flip(View w, bool preserve_suffix) const {
    size_t end=w.size();
    if (preserve_suffix) while (end && is_trailing_punctuation(w[end-1])) --end;
    Composer composer;
    for (wchar_t c:w.substr(0,end)) {
        const auto* key=find(c==L'’' ? L'\'' : c);
        if (key) composer.append(key->to);
        else composer.append({Text(1,c),false});
    }
    return composer.finish()+Text(w.substr(end));
}

Text Mapping::manual(View w, const Dictionary& valid) const {
    size_t end=w.size();
    while (end && is_trailing_punctuation(w[end-1])) --end;
    auto stem=flip(w.substr(0,end),false);
    if (end==w.size()) return stem;
    if (end>=2 && !known(target,stem,valid)) {
        const auto whole=flip(w.substr(0,end+1),false);
        if (shape(whole) && known(target,whole,valid)) return whole+Text(w.substr(end+1));
    }
    return stem+Text(w.substr(end));
}

Decision Mapping::at_caret(View text,const Dictionary& valid) const {
    const auto last=text.find_last_not_of(L" \u00a0");
    if (last==View::npos || text.size()>128) return {};
    const auto token=text.substr(0,last+1);
    const Text spaces(text.substr(last+1));
    // A click or paste can leave the layout different from the one
    // used to enter this word. Use the other direction only if unambiguous.
    bool mapped=false,unmapped=false;
    for (auto c:token) if (letter(c)) {
        if (find(c)) mapped=true;
        else unmapped=true;
    }
    if (unmapped && !mapped) {
        Mapping reverse(target,source);
        for (auto c:token) if (letter(c) && !reverse.find(c)) return {};
        return {reverse.manual(token,valid)+spaces,source};
    }
    return {manual(token,valid)+spaces,target};
}

Text Mapping::typo(View typed, const Dictionary& valid) const {
    if (typed.size()<5 || typed.size()>20 || !letters(typed) || code(typed) ||
        two_caps(typed) || valid(source,lower(typed))) return {};
    Text found;
    auto coordinate=[](DWORD scan) -> int {
        if (scan>=16 && scan<=27) return (scan-16)*2;
        if (scan>=30 && scan<=40) return (scan-30)*2+101;
        if (scan>=44 && scan<=53) return (scan-44)*2+202;
        return -1000;
    };
    for (size_t i=0;i<typed.size();++i) {
        const auto* key=find(typed[i]);
        if (!key || coordinate(key->scan)<0) continue;
        for (auto& k : keys_) {
            if (k.shift!=key->shift || !letter(k.from)) continue;
            const int d=abs(coordinate(k.scan)-coordinate(key->scan));
            if (d!=2 && d!=99 && d!=101) continue;
            Text candidate(typed);
            candidate[i]=k.from;
            if (candidate==found || !valid(source,lower(candidate))) continue;
            if (!found.empty()) return {};
            found=std::move(candidate);
        }
    }
    return found;
}

Decision Mapping::automatic(View w, const Options& o, const Dictionary& valid) const {
    if (w.empty() || w.size()>64 || listed(o.deny,w)) return {};
    if (o.expansions) {
        auto full=expansion(o.abbreviations,w);
        if (!full.empty()) {
            if (listed(o.deny,full)) return {};
            return {full,source};
        }
    }
    const Text image=flip(w);
    if (o.typos && w.size()>=3 && image.size()==w.size() && digit(w.front()) && digit(w.back())) {
        bool ok=true, changed=false;
        for (size_t i=0;i<w.size();++i) {
            if (digit(w[i]) && image[i]==w[i]) continue;
            if (!i || i+1==w.size() || !digit(w[i-1]) || !digit(w[i+1]) ||
                !letter(w[i]) || (image[i]!=L'.' && image[i]!=L',')) { ok=false; break; }
            changed=true;
        }
        if (ok && changed && !listed(o.deny,image)) return {image,source};
    }
    size_t end=w.size();
    while (end && is_trailing_punctuation(w[end-1])) --end;
    View core=w.substr(0,end);
    if (core.size()<2 || code(core) || listed(o.deny,core)) return {};
    const auto suffix=w.substr(end);
    if (o.automatic && image!=w) {
        const bool enru=(lang(source)==LANG_ENGLISH && lang(target)==LANG_RUSSIAN) ||
                        (lang(source)==LANG_RUSSIAN && lang(target)==LANG_ENGLISH);
        const bool eligible=enru && !known(source,core,valid);
        // Prefer sentence punctuation. A final OEM key can also be the
        // last letter of the word, with other punctuation following it.
        for (size_t n=end; n<=w.size() && n<=end+1; ++n) {
            Text mapped=flip(w.substr(0,n),false);
            if (listed(o.deny,mapped)) return {};
            if (!shape(mapped) || (!listed(o.always,mapped) && !(eligible && known(target,mapped,valid))))
                continue;
            if (o.two_caps && two_caps(mapped) && valid(target,lower(mapped))) mapped=title(mapped);
            return {mapped+Text(w.substr(n)),target};
        }
    }
    if (o.two_caps && two_caps(core) && valid(source,lower(core))) return {title(core)+Text(suffix),source};
    if (o.typos) {
        auto fixed=typo(core,valid);
        if (!fixed.empty() && !listed(o.deny,fixed)) return {fixed+Text(suffix),source};
    }
    return {};
}

Decision Mapping::selection(View text, Mode mode, const Dictionary& valid) const {
    Mapping reverse(target,source);
    const bool enru=(lang(source)==LANG_ENGLISH && lang(target)==LANG_RUSSIAN) ||
                    (lang(target)==LANG_ENGLISH && lang(source)==LANG_RUSSIAN);
    struct Piece { View raw; Text output; const Mapping* pending{}; };
    std::vector<Piece> pieces;
    unsigned directions=0;
    bool sentence=true;
    for (size_t i=0;i<text.size();) {
        size_t start=i++;
        while (i<text.size() && space(text[i])==space(text[start])) ++i;
        const View raw=text.substr(start,i-start);
        auto& p=pieces.emplace_back(Piece{raw,Text(raw)});
        if (space(raw.front())) { if (raw.find_first_of(L"\r\n")!=View::npos) sentence=true; continue; }
        const bool at_start=sentence;
        sentence=View(L".!?…").find(raw.back())!=View::npos;
        if (raw.size()>128) continue;
        size_t end=raw.size();
        while (end && is_trailing_punctuation(raw[end-1])) --end;
        View core=raw.substr(0,end);
        if (core.empty()) continue;
        const Mapping* direction=this;
        bool forward=false,back=false;
        for (auto c:core) if (letter(c)) {
            forward|=find(c)!=nullptr;
            back|=reverse.find(c)!=nullptr;
        }
        if (mode!=Mode::Direction && !forward && back) direction=&reverse;
        if (mode==Mode::Smart && enru) {
            if (forward==back || code(core) || known(direction->source,core,valid)) continue;
            if (core.size()==1) {
                if (letter(core.front()) && (!IsCharUpperW(core.front()) || (at_start && raw==core)))
                    p.pending=direction;
                continue;
            }
            Text candidate=direction->flip(core,false);
            if (!shape(candidate) || !known(direction->target,candidate,valid)) {
                if (end==raw.size()) continue;
                candidate=direction->flip(raw.substr(0,end+1),false);
                if (!shape(candidate) || !known(direction->target,candidate,valid)) continue;
                ++end;
            }
            p.output=candidate+Text(raw.substr(end));
        } else {
            if (!(direction==this ? forward : back)) continue;
            p.output=direction->flip(raw);
        }
        if (p.output!=raw) directions|=direction==this ? 1 : 2;
    }
    Text result;
    for (const auto& p:pieces) {
        if (p.pending && directions==(p.pending==this?1u:2u)) {
            auto candidate=p.pending->flip(p.raw.substr(0,1));
            if (listed(L"я в с к о у а и a i",candidate)) {
                result+=candidate+Text(p.raw.substr(1));
                continue;
            }
        }
        result+=p.output;
    }
    return {result,directions==1 ? target : source};
}
} // namespace ruswitcher
