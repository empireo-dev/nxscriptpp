#include "text.h"
#include <cstdint>
#include <algorithm>
namespace nxscriptpp::ui {
namespace {
struct Character { std::uint32_t value; std::size_t bytes; };
Character next(std::string_view s) {
    const auto first=static_cast<unsigned char>(s[0]);
    if(first<128) return {first,1};
    unsigned n=first>=0xf0 && first<=0xf4?4:first>=0xe0 && first<=0xef?3:first>=0xc2 && first<=0xdf?2:0;
    if(!n || s.size()<n) return {'?',1};
    std::uint32_t cp=first & ((1u<<(7-n))-1);
    for(unsigned i=1;i<n;++i) {
        const auto ch=static_cast<unsigned char>(s[i]); if((ch&0xc0)!=0x80) return {'?',1};
        cp=(cp<<6)|(ch&0x3f);
    }
    if((n==2 && cp<128)||(n==3 && cp<0x800)||(n==4 && cp<0x10000)||
       (cp>=0xd800 && cp<=0xdfff)||cp>0x10ffff) return {'?',1};
    return {cp,n};
}
std::size_t width(std::uint32_t cp) {
    if((cp>=0x300 && cp<=0x36f)||(cp>=0xfe00 && cp<=0xfe0f)||cp==0x200d) return 0;
    if((cp>=0x1100 && cp<=0x115f)||(cp>=0x2e80 && cp<=0xa4cf)||
       (cp>=0xac00 && cp<=0xd7a3)||(cp>=0xf900 && cp<=0xfaff)||
       (cp>=0xfe10 && cp<=0xfe6f)||(cp>=0xff01 && cp<=0xff60)||
       (cp>=0x1f300 && cp<=0x1faff)||(cp>=0x20000 && cp<=0x3fffd)) return 2;
    return 1;
}
}
std::string path_text(const std::filesystem::path& p) {
    auto s=p.generic_u8string(); return {s.begin(),s.end()};
}
std::string clean_text(std::string_view text) {
    std::string out;
    while(!text.empty()) {
        const auto ch=next(text);
        if(ch.value=='\n') out+="\\n";
        else if(ch.value=='\r') out+="\\r";
        else if(ch.value=='\t') out+=' ';
        else if(ch.value<32 || (ch.value>=127 && ch.value<160) ||
                (ch.value>=0x202a && ch.value<=0x202e)||(ch.value>=0x2066 && ch.value<=0x2069)) out+='?';
        else if(ch.value=='?' && static_cast<unsigned char>(text[0])>=128) out+='?';
        else out.append(text.substr(0,ch.bytes));
        text.remove_prefix(ch.bytes);
    }
    return out;
}
std::size_t columns(std::string_view text) {
    std::size_t n=0; while(!text.empty()) { auto ch=next(text);n+=width(ch.value);text.remove_prefix(ch.bytes); }return n;
}
std::string fit(std::string_view text, std::size_t limit, bool unicode) {
    const auto safe=clean_text(text); text=safe;
    if(columns(text)<=limit) return safe+std::string(limit-columns(text),' ');
    const std::string_view suffix=unicode && limit?"…":limit>=3?"...":"";
    const auto budget=limit-columns(suffix);std::string out;std::size_t used=0;
    while(!text.empty()) {auto ch=next(text);auto n=width(ch.value);if(used+n>budget) break;out.append(text.substr(0,ch.bytes));used+=n;text.remove_prefix(ch.bytes);}
    out+=suffix;out.append(limit-used-columns(suffix),' ');return out;
}
std::vector<std::string> wrap(std::string_view text,std::size_t limit) {
    limit=std::max<std::size_t>(2,limit);const auto safe=clean_text(text);text=safe;
    std::vector<std::string> lines; std::string line;std::size_t used=0;
    while(!text.empty()) {auto ch=next(text);auto n=width(ch.value);if(used+n>limit){lines.push_back(std::move(line));line.clear();used=0;}line.append(text.substr(0,ch.bytes));used+=n;text.remove_prefix(ch.bytes);}
    lines.push_back(std::move(line));return lines;
}
}
