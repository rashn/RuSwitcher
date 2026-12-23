#include "editor.h"
#include "conversion_core.h"
#include "diagnostics.h"
#include <algorithm>
#include <array>
namespace ruswitcher {
namespace {
using Microsoft::WRL::ComPtr;
constexpr size_t limit=16384;
constexpr ULONG_PTR marker=0x52555357;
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
bool get_selection(ComPtr<IUIAutomationTextRange>& range) {
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationElement> element;
    ComPtr<IUIAutomationTextPattern> pattern;
    ComPtr<IUIAutomationTextRangeArray> ranges;
    BOOL password=TRUE;
    int n{};
    return SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&automation))) && SUCCEEDED(automation->GetFocusedElement(&element)) &&
        element && SUCCEEDED(element->get_CurrentIsPassword(&password)) && !password &&
        SUCCEEDED(element->GetCurrentPatternAs(UIA_TextPatternId,IID_PPV_ARGS(&pattern))) &&
        pattern && SUCCEEDED(pattern->GetSelection(&ranges)) && ranges &&
        SUCCEEDED(ranges->get_Length(&n)) && n==1 &&
        SUCCEEDED(ranges->GetElement(0,&range)) && range;
}
bool span_for(View before, Request req, View expected, Span& span) {
    if (req==Request::Undo) {
        if (expected.empty() || !before.ends_with(expected)) return false;
        span={before.size()-expected.size(),before.size()};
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
        if (req!=Request::Selection && req!=Request::WordOrSelection) return false;
        start_=anchor_; end_=std::min(cursor_,snapshot_.size());
    } else {
        if (req==Request::Selection) return false;
        Span span;
        if (!span_for(View(snapshot_).substr(0,cursor_),req,expected,span)) return false;
        start_=span.start; end_=cursor_;
    }
    if (end_-start_>limit || end_==start_) return false;
    text=snapshot_.substr(start_,end_-start_);
    return true;
}
bool Editor::open_range(Request req, View expected) {
    if (!get_selection(selection_) || FAILED(selection_->Clone(&range_)) || !range_) return false;
    selected=!is_empty(selection_.Get());
    if (selected) {
        if (req!=Request::Selection && req!=Request::WordOrSelection) return false;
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
    return read_range(range_.Get(),text) && !text.empty() && focused_(target_);
}
bool Editor::replace(const Text& output,const std::function<bool()>& current) {
    if (output.empty() || output==text || output.size()>limit || output.find(L'\0')!=Text::npos ||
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
    if (output.find_first_of(L"\r\n\t")!=Text::npos || text.find_first_of(L"\r\n\t")!=Text::npos)
        return false;
    Text actual;
    ComPtr<IUIAutomationTextRange> active;
    BOOL equal=FALSE;
    if (!get_selection(active) || FAILED(active->Compare(selection_.Get(),&equal)) || !equal ||
        !read_range(range_.Get(),actual) || actual!=text || !current()) return false;
    if (!selected && FAILED(range_->Select())) return false;
    active.Reset();
    if (!get_selection(active) || FAILED(active->Compare(range_.Get(),&equal)) || !equal ||
        !read_range(active.Get(),actual) || actual!=text || !current()) return false;
    std::vector<INPUT> inputs;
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
    return current() && SendInput(static_cast<UINT>(inputs.size()),inputs.data(),sizeof(INPUT))==inputs.size();
}
} // namespace ruswitcher
