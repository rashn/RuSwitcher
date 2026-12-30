#include "editor.h"
#include "conversion_core.h"
#include "diagnostics.h"
#include <algorithm>
#include <array>
#include <memory>
namespace ruswitcher {
namespace {
using Microsoft::WRL::ComPtr;
constexpr size_t limit=16384;
constexpr ULONG_PTR marker=0x52555357;
bool intact(View text) {
    for (size_t i=0;i<text.size();++i) {
        if (IS_HIGH_SURROGATE(text[i])) {
            ++i;
            if (i==text.size() || !IS_LOW_SURROGATE(text[i])) return false;
        } else if (IS_LOW_SURROGATE(text[i]) || !text[i]) return false;
    }
    return true;
}
bool splits_break(View text,size_t at) {
    return at>0 && at<text.size() && text[at-1]==L'\r' && text[at]==L'\n';
}
bool send(HWND window, UINT msg, WPARAM w, LPARAM l, DWORD_PTR& result) {
    return SendMessageTimeoutW(window,msg,w,l,SMTO_ABORTIFHUNG|SMTO_BLOCK,150,&result)!=0;
}
bool read_range(IUIAutomationTextRange* range, Text& value) {
    BSTR data{};
    if (!range || FAILED(range->GetText(limit+1,&data))) return false;
    value.assign(data ? data : L"",SysStringLen(data));
    SysFreeString(data);
    return value.size()<=limit;
}
bool is_empty(IUIAutomationTextRange* range) {
    int diff=1;
    return SUCCEEDED(range->CompareEndpoints(TextPatternRangeEndpoint_Start,range,
        TextPatternRangeEndpoint_End,&diff)) && diff==0;
}
bool equal_span(IUIAutomationTextRange* left,IUIAutomationTextRange* right) {
    // Providers can represent the same logical boundary with different
    // text nodes (the last character vs. the end of its parent).
    BOOL exact=FALSE;
    if (SUCCEEDED(left->Compare(right,&exact)) && exact) return true;
    for (auto endpoint:{TextPatternRangeEndpoint_Start,TextPatternRangeEndpoint_End}) {
        int diff{};
        if (FAILED(left->CompareEndpoints(endpoint,right,endpoint,&diff)) || diff) return false;
    }
    return true;
}
}
bool match_field(SAFEARRAY* ids,FieldId& field) {
    if (!ids) return false;
    LONG first{},last{};
    const bool valid=SafeArrayGetDim(ids)==1 && SafeArrayGetElemsize(ids)==sizeof(int) &&
        SUCCEEDED(SafeArrayGetLBound(ids,1,&first)) && SUCCEEDED(SafeArrayGetUBound(ids,1,&last)) &&
        first==0 && last>=0 && last<256;
    int* data{};
    bool same=false;
    if (valid && SUCCEEDED(SafeArrayAccessData(ids,reinterpret_cast<void**>(&data)))) {
        if (field.empty()) field.assign(data,data+last+1);
        same=std::equal(field.begin(),field.end(),data,data+last+1);
        SafeArrayUnaccessData(ids);
    }
    return same;
}
namespace {
bool identify(IUIAutomationElement* element,FieldId& field) {
    SAFEARRAY* ids{};
    if (FAILED(element->GetRuntimeId(&ids)) || !ids) return false;
    const bool match=match_field(ids,field);
    SafeArrayDestroy(ids);
    return match;
}
}
bool Editor::get_selection(ComPtr<IUIAutomationTextRange>& range,
                           ComPtr<IUIAutomationElement>* field) {
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationElement> element;
    ComPtr<IUIAutomationTextPattern> pattern;
    ComPtr<IUIAutomationTextRangeArray> ranges;
    BOOL password=TRUE;
    int n{};
    const bool ok=SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&automation))) && SUCCEEDED(automation->GetFocusedElement(&element)) &&
        element && SUCCEEDED(element->get_CurrentIsPassword(&password)) && !password &&
        identify(element.Get(),field_) &&
        SUCCEEDED(element->GetCurrentPatternAs(UIA_TextPatternId,IID_PPV_ARGS(&pattern))) &&
        pattern && SUCCEEDED(pattern->GetSelection(&ranges)) && ranges &&
        SUCCEEDED(ranges->get_Length(&n)) && n==1 &&
        SUCCEEDED(ranges->GetElement(0,&range)) && range;
    if (!ok) return false;
    if (field) *field=element;
    return true;
}
namespace {
bool structured(View s) { return s.find_first_of(L"\r\n\t")!=View::npos; }
bool read_value(IUIAutomationValuePattern* pattern,Text& value) {
    BSTR data{};
    if (FAILED(pattern->get_CurrentValue(&data))) return false;
    const auto size=SysStringLen(data);
    if (size<=limit) value.assign(data ? data : L"",size);
    SysFreeString(data);
    return size<=limit;
}
bool accepts_selection(Request req) {
    return req==Request::Selection || req==Request::WordOrSelection || req==Request::Manual;
}
bool span_for(View before, Request req, View expected, Span& span) {
    if (req==Request::Undo) {
        if (expected.empty() || !before.ends_with(expected)) return false;
        span={before.size()-expected.size(),before.size()};
    } else if (req==Request::Manual || req==Request::Word) {
        const auto end=before.find_last_not_of(L" \u00a0");
        if (end==View::npos) return false;
        span=word_span(before,end+1,false);
        const auto token=before.substr(span.start,span.end-span.start);
        if (before.size()-span.start>128 ||
            std::any_of(token.begin(),token.end(),[](wchar_t c){return c<32 || c==127;}))
            return false;
    } else {
        span=req==Request::Line ? line_span(before,before.size()) :
             word_span(before,before.size(),req==Request::AfterSpace);
    }
    return span.start<span.end && span.end-span.start<=limit;
}
}
bool Editor::native_state(Text& content, size_t& a, size_t& b) const {
    DWORD_PTR n{}, copied{}, ignored{};
    DWORD first=0, last=0;
    HWND h=target_.focused;
    if (!focused_(target_) || inspect_native_edit(h)!=InputSafety::Editable ||
        !send(h,WM_GETTEXTLENGTH,0,0,n) || n>131072 ||
        !send(h,EM_GETSEL,reinterpret_cast<WPARAM>(&first),reinterpret_cast<LPARAM>(&last),ignored))
        return false;
    content.resize(n+1);
    if (!send(h,WM_GETTEXT,n+1,reinterpret_cast<LPARAM>(content.data()),copied) ||
        copied>n || (!rich_ && copied!=n)) return false;
    content.resize(copied);
    // Rich Edit 2+ uses a single character position for CRLF.
    if (rich_) {
        size_t out=0;
        for (size_t i=0;i<content.size();++i) {
            if (content[i]==L'\n' && i && content[i-1]==L'\r') continue;
            content[out++]=content[i];
        }
        content.resize(out);
    }
    a=first; b=last;
    // Rich Edit's Select All can include the implicit paragraph mark after
    // the last visible character. Keep the actual endpoints for stale checks.
    return a<=b && a<=content.size() &&
           (b<=content.size() || (rich_ && b==content.size()+1)) && focused_(target_);
}
bool Editor::open(const InputTarget& target, Request req, View expected) {
    target_=target;
    wchar_t cls[128]{};
    if (!GetClassNameW(target.focused,cls,128) || !focused_(target)) return false;
    rich_=_wcsnicmp(cls,L"RichEdit",8)==0;
    native_=rich_ || !_wcsicmp(cls,L"Edit");
    if (!native_) { log_event(L"range: UIA"); return open_range(req,expected); }
    log_event(rich_ ? L"range: rich" : L"range: standard");
    if (!native_state(snapshot_,anchor_,cursor_)) return false;
    selected=anchor_!=cursor_;
    if (selected) {
        if (!accepts_selection(req)) return false;
        start_=anchor_; end_=std::min(cursor_,snapshot_.size());
    } else {
        if (req==Request::Selection) return false;
        Span span;
        if (!span_for(View(snapshot_).substr(0,cursor_),req,expected,span)) return false;
        start_=span.start; end_=cursor_;
    }
    if (end_-start_>limit || end_==start_ || splits_break(snapshot_,start_) ||
        splits_break(snapshot_,end_)) return false;
    text=snapshot_.substr(start_,end_-start_);
    return intact(text);
}
bool Editor::open_range(Request req, View expected) {
    if (!get_selection(selection_) || FAILED(selection_->Clone(&range_)) || !range_) return false;
    selected=!is_empty(selection_.Get());
    if (req==Request::Undo && structured(expected)) {
        int moved{};
        if (selected || expected.size()>limit || !intact(expected) ||
            FAILED(range_->MoveEndpointByUnit(TextPatternRangeEndpoint_Start,
                TextUnit_Character,-static_cast<int>(expected.size()),&moved)) ||
            !read_range(range_.Get(),text) || text!=expected) {
            log_event(L"range: not final caret");
            return false;
        }
        // The entire value will be checked against this exact snapshot
        // again immediately before SetValue, on the same runtime ID.
        return focused_(target_);
    }
    if (selected) {
        if (!accepts_selection(req)) return false;
    } else {
        if (req==Request::Selection) return false;
        int moved{};
        int count=req==Request::Undo ? static_cast<int>(expected.size()) : req==Request::Line ? 4096 : 130;
        if (FAILED(range_->MoveEndpointByUnit(TextPatternRangeEndpoint_Start,
            TextUnit_Character,-count,&moved)) || moved>=0) return false;
        Text before;
        Span span;
        if (!read_range(range_.Get(),before) || !span_for(before,req,expected,span) ||
            (!span.start && moved==-count && req!=Request::Undo)) return false;
        // Move by provider characters, not UTF-16 units. Verify the actual range below.
        Text wanted=before.substr(span.start);
        if (FAILED(selection_->Clone(range_.ReleaseAndGetAddressOf())) || !range_) return false;
        if (FAILED(range_->MoveEndpointByUnit(TextPatternRangeEndpoint_Start,
            TextUnit_Character,-static_cast<int>(editing_length(wanted)),&moved))) return false;
        if (!read_range(range_.Get(),text) || text!=wanted) return false;
    }
    return read_range(range_.Get(),text) && !text.empty() && intact(text) && focused_(target_);
}
bool safe_value_change(View value,View before,View after) {
    // This route is only for converting existing line breaks/tabs. Never
    // expand an abbreviation into control characters or overwrite a suffix.
    if (value!=before || before.empty() || before.size()>limit || after.size()!=before.size() ||
        !structured(before) || !intact(before) || !intact(after)) return false;
    for (size_t i=0;i<before.size();++i)
        if ((before[i]<32 || after[i]<32) && before[i]!=after[i]) return false;
    return true;
}
bool Editor::replace_value(const Text& output,const std::function<bool()>& current) {
    ComPtr<IUIAutomationElement> element;
    ComPtr<IUIAutomationTextRange> active;
    ComPtr<IUIAutomationValuePattern> value;
    CONTROLTYPEID type{};
    BOOL readonly=TRUE,enabled=FALSE;
    Text actual;
    // Text providers may expose boundary nodes outside the selection.
    // Require the selected text and the complete writable value to agree.
    if (!get_selection(active,std::addressof(element)) ||
        !equal_span(active.Get(),selection_.Get()) ||
        (selected && (!read_range(active.Get(),actual) || actual!=text))) {
        log_event(L"range: selection changed");
        return false;
    }
    if (FAILED(element->get_CurrentControlType(&type)) || type!=UIA_EditControlTypeId ||
        FAILED(element->get_CurrentIsEnabled(&enabled)) || !enabled ||
        FAILED(element->GetCurrentPatternAs(UIA_ValuePatternId,IID_PPV_ARGS(&value))) ||
        !value || FAILED(value->get_CurrentIsReadOnly(&readonly)) || readonly) {
        log_event(L"range: no writable value");
        return false;
    }
    if (!read_value(value.Get(),actual) || !safe_value_change(actual,text,output) || !current()) {
        log_event(L"range: partial or changed value");
        return false;
    }
    // A provider can publish the new value asynchronously. No fallback
    // keystrokes or retries of SetValue, even on a timeout.
    BSTR replacement=SysAllocStringLen(output.data(),static_cast<UINT>(output.size()));
    if (!replacement) return false;
    const auto hr=value->SetValue(replacement);
    SysFreeString(replacement);
    if (FAILED(hr)) { log_event(L"range: SetValue failed"); return false; }
    const auto until=GetTickCount64()+180;
    do {
        if (GetForegroundWindow()!=target_.foreground) {
            log_event(L"range: foreground moved");
            return false;
        }
        if (read_value(value.Get(),actual)) {
            if (actual==output) {
                // Some providers change the host HWND when committing a
                // value. Rebind only after proving the same logical field.
                InputTarget observed;
                active.Reset();
                if (inspect_input_target(observed)!=InputSafety::Editable ||
                    observed.foreground!=target_.foreground || observed.thread!=target_.thread ||
                    !get_selection(active) || !focused_(observed)) {
                    log_event(L"range: invalidated after write");
                    return false;
                }
                target_=observed;
                confirmedValue_=true;
                return true;
            }
            if (actual!=text) { log_event(L"range: unexpected value"); return false; }
        }
        Sleep(5);
    } while (GetTickCount64()<until);
    log_event(L"range: value not confirmed");
    return false;
}
bool Editor::replace(const Text& output,const std::function<bool()>& current) {
    if (output.empty() || output==text || output.size()>limit || !intact(output) ||
        !current()) return false;
    if (native_) {
        Text latest;
        size_t a{},b{};
        DWORD_PTR ignored{},capacity{};
        HWND h=target_.focused;
        if (!native_state(latest,a,b) || a!=anchor_ || b!=cursor_ || latest!=snapshot_ ||
            !send(h,EM_GETLIMITTEXT,0,0,capacity) || !capacity ||
            latest.size()-(end_-start_)+output.size()>capacity || !current()) {
            log_event(L"range: stale or capacity"); return false;
        }
        if ((!selected || end_!=cursor_) && !send(h,EM_SETSEL,start_,end_,ignored)) return false;
        if (!native_state(latest,a,b) || a!=start_ || b!=end_ || latest!=snapshot_) return false;
        if (!current()) {
            // A cancelled boundary must not leave the next keystroke replacing our selection.
            if (!selected && native_state(latest,a,b) && a==start_ && b==end_ && latest==snapshot_)
                send(h,EM_SETSEL,anchor_,cursor_,ignored);
            return false;
        }
        if (!send(h,EM_REPLACESEL,TRUE,reinterpret_cast<LPARAM>(output.c_str()),ignored)) return false;
        latest.replace(start_,end_-start_,output);
        return native_state(snapshot_,a,b) && snapshot_==latest && a==b && b==start_+output.size();
    }
    if (structured(output) || structured(text)) return replace_value(output,current);
    Text actual;
    ComPtr<IUIAutomationTextRange> active;
    if (!get_selection(active) || !equal_span(active.Get(),selection_.Get()) ||
        !read_range(range_.Get(),actual) || actual!=text || !current()) return false;
    std::vector<INPUT> inputs;
    inputs.reserve(2*output.size());
    for (auto c:output) {
        INPUT key{};
        key.type=INPUT_KEYBOARD;
        key.ki.wScan=c;
        key.ki.dwExtraInfo=marker;
        key.ki.dwFlags=KEYEVENTF_UNICODE;
        inputs.push_back(key);
        key.ki.dwFlags|=KEYEVENTF_KEYUP;
        inputs.push_back(key);
    }
    if (!current() || (!selected && FAILED(range_->Select()))) return false;
    // Out-of-process providers can acknowledge Select before the renderer
    // publishes the range. Only wait while its previous caret is unchanged.
    const auto until=GetTickCount64()+180;
    for (;;) {
        active.Reset();
        if (!focused_(target_) || !get_selection(active)) return false;
        if (equal_span(active.Get(),range_.Get())) break;
        if (selected || !is_empty(active.Get()) || !equal_span(active.Get(),selection_.Get())) {
            log_event(L"range: endpoints changed");
            return false;
        }
        if (GetTickCount64()>=until || !current()) {
            log_event(L"range: selection timed out");
            return false;
        }
        Sleep(5);
    }
    if (!read_range(active.Get(),actual) || actual!=text) return false;
    if (!current()) {
        log_event(L"range: changed while selecting");
        return false;
    }
    return SendInput(static_cast<UINT>(inputs.size()),inputs.data(),sizeof(INPUT))==inputs.size();
}
} // namespace ruswitcher
