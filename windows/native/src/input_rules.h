#pragma once
#include "input_safety.h"
#include "text_rules.h"
namespace ruswitcher {
inline bool control(DWORD key) {
    return key==VK_CONTROL || key==VK_LCONTROL || key==VK_RCONTROL;
}
class DoubleTap {
    DWORD pressed{},lastTap{},lastKey{},started{};
    bool chord{};
    InputTarget tapped{};
public:
    void reset() { *this={}; }
    void press(DWORD vk,DWORD time,bool modified) {
        if (pressed==vk) return;
        chord=pressed || modified;
        pressed=vk;
        started=time;
    }
    bool release(DWORD vk,DWORD time,const InputTarget& t) {
        if (pressed!=vk) return false;
        pressed=0;
        if (chord || time-started>500 || !t.focused) { reset(); return false; }
        if (lastKey==vk && time-lastTap<=400 && same_input_target(t,tapped)) {
            reset();
            return true;
        }
        tapped=t;
        lastKey=vk;
        lastTap=time;
        return false;
    }
};
enum class KeyEffect { Reset, Word, Space };
// A provider may reactivate the editor during SetValue. Never forgive
// another key, mouse click or a switch to an unrelated window.
inline bool can_record_change(UINT_PTR changes,UINT_PTR sameWindowEvents,bool verifiedValue) {
    return changes==0 || (verifiedValue && changes==sameWindowEvents);
}
template<class Bind> Text bind_shortcuts(bool enable, Bind bind) {
    Text conflicts;
    for (int i=0;i<6;++i) {
        const auto key=i==5?VK_F6:VK_F7+i;
        if (!bind(500+i,key,enable) && enable) {
            if (!conflicts.empty()) conflicts+=L", ";
            conflicts+=L"F"+std::to_wstring(key-VK_F1+1);
        }
    }
    return conflicts;
}
inline KeyEffect key_effect(DWORD vk,bool can_type,bool continuing,const Options& opt) {
    if (!can_type) return KeyEffect::Reset;
    if (continuing && vk==VK_SPACE && (opt.automatic || opt.typos || opt.two_caps || opt.expansions))
        return KeyEffect::Space;
    if ((vk==VK_BACK && continuing) || (vk>='A' && vk<='Z') || (vk>='0' && vk<='9') ||
        (vk>=VK_NUMPAD0 && vk<=VK_NUMPAD9) || vk==VK_DECIMAL || vk==VK_OEM_102 ||
        (vk>=VK_OEM_1 && vk<=VK_OEM_3) || (vk>=VK_OEM_4 && vk<=VK_OEM_8))
        return KeyEffect::Word;
    return KeyEffect::Reset;
}
}
