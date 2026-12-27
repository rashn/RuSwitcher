// Compile the production persistence logic against a process-local registry.
// These tests must never touch a real HKCU, Run key or keyboard layout.
#include "../src/settings.h"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <map>
#include <utility>
namespace {
using String=std::wstring;
struct Value { DWORD type; std::vector<BYTE> bytes; };
using Store=std::map<String,Value>;
Store prefs,run;
std::vector<HKL> keyboards;
const HKL en=reinterpret_cast<HKL>(0x04090409);
const HKL ru=reinterpret_cast<HKL>(0x04190419);
const HKL enVariant=reinterpret_cast<HKL>(ULONG_PTR{0xf0010409});
int checks{},failed{};
void check(bool ok,const char* name) {
    ++checks;
    if (!ok) {std::cerr<<"FAIL "<<name<<"\n"; ++failed;}
}
int keyboardList(int count,HKL* list) {
    if (!list) return static_cast<int>(keyboards.size());
    const int n=std::min(count,static_cast<int>(keyboards.size()));
    std::copy_n(keyboards.begin(),n,list);
    return n;
}
LONG open(HKEY root,LPCWSTR path,HKEY* out) {
    if (root!=HKEY_CURRENT_USER) return ERROR_INVALID_HANDLE;
    if (String(path)==L"Software\\RuSwitcher") *out=reinterpret_cast<HKEY>(&prefs);
    else if (String(path)==L"Software\\Microsoft\\Windows\\CurrentVersion\\Run")
        *out=reinterpret_cast<HKEY>(&run);
    else return ERROR_FILE_NOT_FOUND;
    return ERROR_SUCCESS;
}
LONG writeValue(HKEY h,LPCWSTR name,DWORD,DWORD type,const BYTE* data,DWORD size) {
    (*reinterpret_cast<Store*>(h))[name]={type,{data,data+size}};
    return ERROR_SUCCESS;
}
LONG query(HKEY h,LPCWSTR name,DWORD*,DWORD* type,void* data,DWORD* size) {
    const auto& store=*reinterpret_cast<Store*>(h);
    auto it=store.find(name);
    if (it==store.end()) return ERROR_FILE_NOT_FOUND;
    const auto& v=it->second;
    if (type) *type=v.type;
    if (data && *size<v.bytes.size()) return ERROR_MORE_DATA;
    *size=static_cast<DWORD>(v.bytes.size());
    if (data) std::memcpy(data,v.bytes.data(),*size);
    return ERROR_SUCCESS;
}
LONG removeValue(HKEY h,LPCWSTR name) {
    return reinterpret_cast<Store*>(h)->erase(name)?ERROR_SUCCESS:ERROR_FILE_NOT_FOUND;
}
}
#define GetKeyboardLayoutList keyboardList
#define RegCreateKeyExW(root,path,r,c,o,a,s,out,d) ((void)(a),open(root,path,out))
#define RegOpenKeyExW(root,path,o,a,out) open(root,path,out)
#define RegQueryValueExW query
#define RegGetValueW(h,k,name,f,t,d,s) query(h,name,nullptr,t,d,s)
#define RegSetValueExW writeValue
#define RegDeleteValueW removeValue
#define RegCloseKey(h) ((void)0)
#include "../src/settings.cpp"

// Inspect the compiled resource without ever showing or activating the window.
INT_PTR CALLBACK hiddenDialog(HWND dialog,UINT msg,WPARAM,LPARAM) {
    if (msg!=WM_INITDIALOG) return FALSE;
    RECT bounds{}, client{};
    GetWindowRect(dialog,&bounds);
    GetClientRect(dialog,&client);
    const auto dpi=GetDpiForWindow(dialog);
    const auto height=MulDiv(bounds.bottom-bounds.top,96,dpi);
    std::cout<<"settings height: "<<height<<" logical pixels\n";
    check(height>0 && height<=720,"dialog fits 720 logical pixels");
    for (int id:{IDOK,IDCANCEL,1001,1002,1003,1004,1005,1006,1007,1008,1010,1011,1012,1013,1014,1015,1016}) {
        RECT r{};
        HWND child=GetDlgItem(dialog,id);
        const bool ok=child && GetWindowRect(child,&r);
        MapWindowPoints(nullptr,dialog,reinterpret_cast<POINT*>(&r),2);
        check(ok && r.left>=0 && r.top>=0 && r.right<=client.right && r.bottom<=client.bottom,
              "settings control exists and fits");
    }
    EndDialog(dialog,IDOK);
    return TRUE;
}

int main() {
    using namespace ruswitcher;
    check(DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(110),nullptr,hiddenDialog,0)==IDOK,
          "settings dialog resource");
    keyboards={ru,en};
    Settings start;
    check(start.enabled() && !start.options.automatic && !start.options.hotkeys && !start.options.hide_tray,"defaults");
    check(start.first_layout()==en && start.second_layout()==ru,"pair independent of order");
    start.set_first_layout(ru);
    check(start.first_layout()==ru && start.second_layout()==en,"swap via first");
    auto& o=start.options;
    o.mode=Mode::ByText;
    o.hide_tray=true;
    o.trigger=VK_RCONTROL;
    o.suggest=o.expansions=o.remember=o.hotkeys=o.automatic=o.typos=o.two_caps=true;
    o.apps=L"Example.exe";
    o.abbreviations=L"сув=С уважением\r\nbr=Best regards";
    o.always=L"привет";
    check(start.exclude_word(L"мир") && !start.exclude_word(L"МИР") &&
          !start.exclude_word(L"два слова"),"exclude unique words");
    start.set_enabled(false);
    check(!start.autostart_enabled() && start.set_autostart(true),"enable simulated autostart");
    for (int i=0;i<3;++i) {
        Settings s;
        const auto& opt=s.options;
        check(!s.enabled() && s.autostart_enabled(),"pause and autostart");
        check(s.first_layout()==ru && s.second_layout()==en,"pair after restart");
        check(opt.trigger==VK_RCONTROL && opt.mode==Mode::ByText && opt.automatic &&
              opt.two_caps && opt.typos && opt.expansions && opt.remember && opt.hotkeys &&
              opt.suggest && opt.hide_tray,"options after restart");
        check(opt.apps==o.apps && opt.abbreviations==o.abbreviations &&
              opt.deny==L"мир" && opt.always==o.always,"lists after restart");
    }
    start.set_second_layout(ru);
    check(start.first_layout()==en && start.second_layout()==ru,"swap via second");
    check(start.set_autostart(false) && !Settings{}.autostart_enabled() && run.empty(),"disable simulated autostart");
    keyboards={enVariant,ru,en};
    Settings variants;
    check(variants.layouts()[0].name!=variants.layouts()[2].name,"same locale distinct labels");
    variants.set_first_layout(enVariant);
    check(Settings{}.first_layout()==enVariant,"same locale distinct HKLs");
    keyboards={ru,en};
    check(Settings{}.first_layout()==en && Settings{}.second_layout()==ru,"removed variant");
    keyboards={en};
    Settings single;
    single.set_second_layout(en);
    check(single.first_layout()==en && !single.second_layout(),"only one keyboard");
    keyboards.clear();
    check(!Settings{}.first_layout() && !Settings{}.second_layout(),"no keyboards");
    std::cout<<checks<<" settings checks; failures: "<<failed<<"\n";
    return failed?1:0;
}
