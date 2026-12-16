/* #32: minimal pinyin table.  Every target code point has a 12x12 glyph in
 * cjkfont.c, so a committed syllable can be rendered anywhere bui_text goes. */
#include "ime.h"

struct py { const char* s; unsigned int cp; };
static const struct py table[] = {
    {"a",0x554A}, {"ba",0x628A}, {"bao",0x4FDD}, {"bei",0x5317},
    {"bi",0x6BD4}, {"bing",0x75C5}, {"bu",0x4E0D},
    {"cai",0x624D}, {"can",0x53C2}, {"cao",0x64CD}, {"cheng",0x6210},
    {"chi",0x5403}, {"chong",0x5145}, {"chuang",0x521B}, {"cun",0x5B58},
    {"cuo",0x9519}, {"da",0x5927}, {"dao",0x5230}, {"de",0x7684},
    {"deng",0x7B49}, {"dian",0x7535}, {"diao",0x8C03}, {"ding",0x5B9A},
    {"dong",0x52A8}, {"du",0x8BFB}, {"dui",0x5BF9}, {"duo",0x591A},
    {"er",0x800C}, {"fa",0x53D1}, {"fan",0x7FFB}, {"fang",0x65B9},
    {"fei",0x98DE}, {"fen",0x5206}, {"feng",0x98CE}, {"fu",0x670D},
    {"gai",0x6539}, {"gan",0x611F}, {"gao",0x9AD8}, {"ge",0x4E2A},
    {"gong",0x529F}, {"gou",0x6784}, {"guan",0x5173}, {"guang",0x5149},
    {"guo",0x56FD}, {"hai",0x6D77}, {"han",0x6C49}, {"hao",0x597D},
    {"he",0x548C}, {"hei",0x9ED1}, {"hen",0x5F88}, {"hong",0x7EA2},
    {"hou",0x540E}, {"hu",0x6C50}, {"hua",0x534E}, {"huan",0x6362},
    {"hui",0x56DE}, {"huo",0x83B7}, {"ji",0x673A}, {"jia",0x52A0},
    {"jian",0x68C0}, {"jiang",0x5C06}, {"jiao",0x4EA4}, {"jie",0x754C},
    {"jin",0x8FDB}, {"jing",0x7ECF}, {"jiu",0x4E45}, {"ju",0x636E},
    {"kai",0x5F00}, {"kan",0x770B}, {"kao",0x8003}, {"ke",0x79D1},
    {"kong",0x7A7A}, {"kou",0x53E3}, {"ku",0x5E93}, {"kuai",0x5FEB},
    {"lan",0x84DD}, {"lao",0x8001}, {"le",0x4E50}, {"lei",0x7C7B},
    {"li",0x7406}, {"lian",0x94FE}, {"liang",0x91CF}, {"ling",0x4EE4},
    {"liu",0x6D41}, {"long",0x9F99}, {"lu",0x8DEF}, {"luan",0x4E71},
    {"ma",0x9A6C}, {"mai",0x5356}, {"man",0x6EE1}, {"mao",0x732B},
    {"mei",0x6BCB}, {"men",0x95E8}, {"miao",0x63CF}, {"min",0x6C11},
    {"ming",0x540D}, {"mo",0x6A21}, {"mu",0x76EE}, {"na",0x90A3},
    {"nan",0x5357}, {"nei",0x5185}, {"neng",0x80FD}, {"ni",0x4F60},
    {"nian",0x5E74}, {"nin",0x60A8}, {"niu",0x725B}, {"nong",0x519C},
    {"nu",0x5974}, {"pai",0x724C}, {"pei",0x914D}, {"peng",0x671B},
    {"pian",0x7247}, {"ping",0x5E73}, {"po",0x7834}, {"pu",0x666E},
    {"qi",0x673A}, {"qian",0x524D}, {"qiang",0x5F3A}, {"qie",0x5207},
    {"qing",0x8BF7}, {"qiu",0x7403}, {"qu",0x53D6}, {"quan",0x5168},
    {"ran",0x7136}, {"re",0x70ED}, {"ren",0x4EBA}, {"ri",0x65E5},
    {"rong",0x5BB9}, {"rou",0x8089}, {"ru",0x5982}, {"ruan",0x8F6F},
    {"san",0x4E09}, {"se",0x8272}, {"shan",0x5C71}, {"shang",0x4E0A},
    {"she",0x8BBE}, {"shen",0x6DF1}, {"sheng",0x751F}, {"shi",0x65F6},
    {"shou",0x6536}, {"shu",0x8F93}, {"shui",0x6C34}, {"shuo",0x8BF4},
    {"si",0x56DB}, {"song",0x9001}, {"su",0x901F}, {"suan",0x7B97},
    {"sui",0x968F}, {"suo",0x6240}, {"ta",0x4ED6}, {"tai",0x53F0},
    {"tan",0x8C08}, {"tang",0x7CD6}, {"tao",0x8DD1}, {"te",0x7279},
    {"ti",0x63D0}, {"tian",0x5929}, {"tiao",0x6761}, {"tie",0x94C1},
    {"ting",0x542C}, {"tong",0x901A}, {"tou",0x6295}, {"tu",0x56FE},
    {"tuan",0x56E2}, {"tui",0x63A8}, {"wan",0x5B8C}, {"wang",0x7F51},
    {"wei",0x4E3A}, {"wen",0x6587}, {"wo",0x6211}, {"wu",0x8BEF},
    {"xi",0x7CFB}, {"xia",0x4E0B}, {"xian",0x73B0}, {"xiang",0x76F8},
    {"xiao",0x5C0F}, {"xie",0x5199}, {"xin",0x4FE1}, {"xing",0x884C},
    {"xiu",0x4FEE}, {"xue",0x5B66}, {"xun",0x5B8B}, {"ya",0x538B},
    {"yan",0x7814}, {"yang",0x6837}, {"yao",0x8981}, {"ye",0x4E5F},
    {"yi",0x4EE5}, {"yin",0x97F3}, {"ying",0x82F1}, {"yong",0x7528},
    {"you",0x6709}, {"yu",0x4E8E}, {"yuan",0x539F}, {"yun",0x8FD0},
    {"zao",0x9020}, {"ze",0x89C4}, {"zhan",0x5360}, {"zhang",0x7AE0},
    {"zhao",0x7167}, {"zhe",0x8005}, {"zhen",0x771F}, {"zheng",0x6B63},
    {"zhi",0x5236}, {"zhong",0x4E2D}, {"zhou",0x5468}, {"zhu",0x52A9},
    {"zhuan",0x8F6C}, {"zhun",0x51C6}, {"zi",0x5B57}, {"zong",0x603B},
    {"zu",0x7EC4}, {"zui",0x6700}, {"zuo",0x4F5C}
};
static int s_active, s_len;
static char s_buf[IME_MAX + 1];

int  ime_active(void){ return s_active; }
void ime_set(int on){ s_active = on ? 1 : 0; s_len = 0; s_buf[0] = 0; }
int  ime_len(void){ return s_len; }
const char* ime_pinyin(void){ return s_buf; }
void ime_cancel(void){ s_len = 0; s_buf[0] = 0; }
void ime_backspace(void){ if (s_len > 0) s_buf[--s_len] = 0; }
int  ime_key(char c){
    if (!s_active) return 0;
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (c < 'a' || c > 'z' || s_len >= IME_MAX) return 0;
    s_buf[s_len++] = c; s_buf[s_len] = 0;
    return 1;
}
unsigned int ime_match(void){
    unsigned int i;
    if (!s_len) return 0;
    for (i = 0; i < sizeof(table)/sizeof(table[0]); i++){
        const char* a = table[i].s, *b = s_buf;
        while (*a && *a == *b){ a++; b++; }
        if (!*a && !*b) return table[i].cp;
    }
    return 0;
}
int ime_utf8(unsigned int cp, char* buf){
    if (cp < 0x80){ buf[0] = (char)cp; return 1; }
    if (cp < 0x800){
        buf[0] = (char)(0xC0 | (cp >> 6));
        buf[1] = (char)(0x80 | (cp & 0x3F)); return 2;
    }
    buf[0] = (char)(0xE0 | (cp >> 12));
    buf[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
    buf[2] = (char)(0x80 | (cp & 0x3F)); return 3;
}
