#include "../src/conversion_core.h"
#include "../src/text_rules.h"
#include <iostream>
#include <objbase.h>
using namespace ruswitcher;
static int failed{},ran{};
void check(bool ok,const char* name) {
    ++ran;
    if (!ok) {std::cerr<<"FAIL "<<name<<"\n"; ++failed;}
}
HKL layout(WORD language) {
    HKL layouts[100]{};
    int n=GetKeyboardLayoutList(100,layouts);
    for (int i=0;i<n;++i)
        if (LOWORD(reinterpret_cast<ULONG_PTR>(layouts[i]))==language) return layouts[i];
    return nullptr;
}
int main(int argc,char** argv) {
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    const auto a=reinterpret_cast<HKL>(0x409);
    const auto b=reinterpret_cast<HKL>(0x419);
    const auto c=reinterpret_cast<HKL>(0x408);
    check(paired_target_layout(a,a,b)==b && paired_target_layout(b,a,b)==a,"pair");
    check(!paired_target_layout(c,a,b) && !paired_target_layout(a,a,a) &&
          !paired_target_layout(nullptr,a,b),"invalid pair");
    check(editing_length(L"😀\r\nx")==3 && editing_length(L"")==0 && editing_length(L"x\ny")==3,"unicode length");
    check(line_span(L"one\r\ntwo suffix",8).start==5 && line_span(L"one\r\ntwo suffix",8).end==8,"line");
    check(word_span(L"hi ghbdtn ",10,true).start==3 && word_span(L"hi ghbdtn ",10,true).end==9,"space");
    check(!word_span(L"",0,true).end && !word_span(L"bad",8,false).end,"invalid caret");
    unsigned step{};
    check(cycle_case(L"привет",false,step)==L"ПРИВЕТ" && cycle_case(L"ПРИВЕТ",false,step)==L"привет" &&
          cycle_case(L"привет",false,step)==L"Привет","typed case cycle");
    check(cycle_case(L"привет",true,step)==L"ПРИВЕТ" && cycle_case(L"ПРИВЕТ",true,step)==L"Привет" &&
          cycle_case(L"Привет",true,step)==L"привет","selected case cycle");
    check(cycle_case(L"Т.Е. ПРИВЕТ! МИР",true,step)==L"Т.е. Привет! Мир","sentence case");
    check(cycle_case(L"Я",true,step)==L"я" && cycle_case(L"42",false,step)==L"42","case skips duplicates");
    check(listed(L"one,два;три",L"ДВА") && !listed(L"one two",L"on"),"lists");
    Composer composer;
    composer.append({L"ε"}); composer.append({L"΄",true}); composer.append({L"ι"});
    composer.append({L"ναι"});
    check(composer.finish()==L"είναι","tonos and multiple units");
    Composer last;
    last.append({L"λόγος"}); last.append({L"΄",true});
    check(last.finish()==L"λόγος΄","pending accent");
    Composer combo;
    combo.append({L"΅",true}); combo.append({L"ι"});
    check(combo.finish()==L"ΐ","combined accents");
    HKL en=layout(0x409), ru=layout(0x419), el=layout(0x408);
    if (argc>1 && std::string(argv[1])=="greek") {
        const bool temporary=!el && argc>2;
        if (temporary) el=LoadKeyboardLayoutW(L"00000408",0);
        if (!el || !en) return 77;
        Mapping map(en,el);
        check(map.flip(L"e;inai")==L"είναι","real tonos");
        check(map.flip(L"l;ogow")==L"λόγος","real sigma");
        if (temporary) UnloadKeyboardLayout(el);
    } else if (argc>1) {
        if (!en || !ru) return 77;
        Mapping f(en,ru), r(ru,en);
        auto valid=[&](HKL h,const Text& w) {
            return listed(h==en ? L"hello world don't iphone kubectl" :
                          L"привет мир меня что-то когда телефон стоит кажется делю",w);
        };
        check(f.flip(L"ghbdtn!")==L"привет!" && r.flip(L"привет!")==L"ghbdtn!","word");
        check(f.flip(L"dsktnftn")==L"вылетает","backspace result");
        const auto typed=f.at_caret(L"ghbdtn",valid);
        check(typed.text==L"привет" && typed.layout==ru,"manual word without selection");
        const auto clicked=r.at_caret(L"ghbdtn!  ",valid);
        check(clicked.text==L"привет!  " && clicked.layout==ru,"layout already switched");
        check(f.at_caret(L"ghbdtn.\u00a0",valid).text==L"привет.\u00a0","nonbreaking space");
        check(f.at_caret(L"руддщ ",valid).text==L"hello ","reverse with space");
        check(!f.at_caret(L"  ",valid).layout && !f.at_caret(Text(129,L'a'),valid).layout,
              "bound manual token");
        check(!f.at_caret(L"λόγος",valid).layout,"outside pair");
        check(f.flip(L"Rf;tncz")==L"Кажется","OEM");
        check(f.manual(L"ltk.!",[](HKL,const Text& w){return w==L"делю";})==L"делю!" &&
              f.manual(L"ghbdtn.",valid)==L"привет.","letter or sentence end");
        for (auto [input,want] : {std::pair{L"E vtyz",L"У меня"}, {L"iPhone стоит",L"iPhone стоит"},
            {L"B12 C++",L"B12 C++"}, {L"xnj-nj",L"что-то"}, {L"вщтэе",L"don't"},
            {L"ghbdtn,\r\n😀\tvbh",L"привет,\r\n😀\tмир"}, {L"ghbdtn руддщ",L"привет hello"}})
            check(f.selection(input,Mode::Smart,valid).text==want,"smart");
        check(f.selection(L"ghbdtn руддщ",Mode::Direction,valid).text==L"привет руддщ","direction");
        check(f.selection(L"ghbdtn руддщ",Mode::ByText,valid).text==L"привет hello","by text");
        Options opts;
        check(!f.automatic(L"ghbdtn",opts,valid).layout,"default off");
        opts.automatic=opts.two_caps=opts.typos=opts.expansions=true;
        prepare_dictionaries(en,ru,opts);
        const auto first_word=f.automatic(L"vbh",opts,system_word);
        check(first_word.text==L"мир" && first_word.layout==ru &&
              r.automatic(L"привет",opts,system_word).text.empty(),"consecutive words after switch");
        opts.abbreviations=L"one=first\r\nсув=С уважением";
        for (auto w:{L"vs",L"jq",L"kubectl",L"https://ghbdtn",L"fooBar",L"IDs",L"B12",L"a",L"hello"})
            check(!f.automatic(w,opts,valid).layout,"preserve");
        check(!r.automatic(L"аххахах",opts,valid).layout,"laugh");
        check(f.automatic(L"RJulf",opts,valid).text==L"Когда","caps");
        check(f.automatic(L"RJulf!",opts,valid).text==L"Когда!","caps before punctuation");
        check(r.automatic(L"КОгда,",opts,valid).text==L"Когда,","same-layout caps before punctuation");
        check(r.automatic(L"тедефон!",opts,valid).text==L"телефон!","typo before punctuation");
        check(f.selection(L"ltk.!",Mode::Smart,valid).text==L"делю!","selection letter before stop");
        check(f.automatic(L"ltk.!",opts,valid).text==L"делю!","automatic letter before stop");
        check(!f.automatic(L"vs.",opts,valid).layout,"short word before stop");
        check(!f.automatic(L"ghbdtn.exe",opts,valid).layout,"filename");
        check(f.selection(L"ghbdtn\t😀\r\nруддщ",Mode::Smart,valid).text==L"привет\t😀\r\nhello",
              "roundtrip mixed scripts and whitespace");
        check(r.automatic(L"1ю8",opts,valid).text==L"1.8","decimal");
        check(r.automatic(L"сув",opts,valid).text==L"С уважением","expansion");
        check(r.automatic(L"тедефон",opts,valid).text==L"телефон","unique typo");
        check(r.typo(L"тедефон",[](HKL,const Text& w){return w==L"телефон" || w==L"тежефон";}).empty(),"ambiguous");
        check(!f.automatic(L"ghbdtn",opts,[](HKL,const Text&){return true;}).layout,"blind");
        check(f.automatic(L"ghbdtn",opts,system_word).text==L"привет","system dictionary");
        opts.deny=L"ghbdtn"; opts.always=L"привет";
        check(!f.automatic(L"ghbdtn",opts,valid).layout,"deny wins");
        opts.deny.clear();
        check(f.automatic(L"ghbdtn",opts,valid).text==L"привет","always");
        opts.deny=L"сув";
        check(!r.automatic(L"сув",opts,valid).layout,"deny before expansion");
        opts.deny=L"телефон";
        check(!r.automatic(L"тедефон",opts,valid).layout,"deny typo destination");
        opts.deny=L"привет";
        check(!f.automatic(L"ghbdtn!",opts,valid).layout,"deny beats always before punctuation");
        opts.deny=L"1.8 first";
        check(!r.automatic(L"1ю8",opts,valid).layout,"deny decimal destination");
        check(!f.automatic(L"one",opts,valid).layout,"deny expansion destination");
    }
    std::cout<<ran<<" checks; failures: "<<failed<<"\n";
    release_dictionaries();
    CoUninitialize();
    return failed?1:0;
}
