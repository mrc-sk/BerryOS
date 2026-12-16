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
/* #32 candidates: high-frequency syllables with several homophones.  Each
 * string is UTF-8 CJK (3 bytes per glyph); the first glyph is the default,
 * matching the old single-choice table so existing behaviour is preserved. */
struct pyc { const char* s; const char* cands; };
static const struct pyc cand_table[] = {
    {"a",    "啊阿"},        {"ba",   "吧把爸八巴拔"},
    {"bu",   "不部步布补簿"},{"cai",  "才菜采彩猜"},
    {"da",   "大打达答搭"},  {"de",   "的得德地"},
    {"dian", "电点店典垫"},  {"dong", "动东懂冬洞"},
    {"dui",  "对队兑"},      {"er",   "而二耳儿"},
    {"fa",   "发法罚乏"},    {"fang", "方房防访纺"},
    {"fei",  "飞非费肥"},    {"feng", "风封疯丰逢"},
    {"ge",   "个各歌哥格革"},{"guo",  "国过果锅裹"},
    {"hai",  "还海孩害骇"},  {"hao",  "好号豪毫耗"},
    {"he",   "和河何合盒贺"},{"hen",  "很狠恨痕"},
    {"hong", "红宏洪虹"},    {"hu",   "户虎湖胡护互"},
    {"hua",  "话花华画化划"},{"hui",  "会回汇慧灰挥"},
    {"ji",   "机几计记及集急"},{"jia", "家加价假甲架"},
    {"jian", "见件建键简健"},{"jie",  "接结解界节街"},
    {"jin",  "进近金今紧仅"},{"jing", "经京精静境竞"},
    {"ju",   "据句局聚举"},  {"kai",  "开凯慨"},
    {"kan",  "看刊砍堪"},    {"ke",   "可科克课客刻"},
    {"kong", "空控孔恐"},    {"lai",  "来莱赖"},
    {"lan",  "蓝兰拦栏篮"},  {"li",   "理力立利历李里"},
    {"lian", "连练脸联恋"},  {"ling", "令零灵领另"},
    {"liu",  "流六留柳"},    {"ma",   "吗马码妈麻"},
    {"mei",  "美没每妹媒"},  {"men",  "们门闷"},
    {"ming", "名明命鸣"},    {"mo",   "模末莫默磨"},
    {"mu",   "目木母墓幕"},  {"na",   "那拿哪纳"},
    {"nan",  "南难男楠"},    {"ni",   "你尼泥呢拟"},
    {"nian", "年念碾"},      {"nong", "农浓弄"},
    {"pai",  "排牌派拍"},    {"ping", "平评苹凭瓶"},
    {"qi",   "起其气器七期骑"},{"qian","前钱千签浅"},
    {"qing", "请清情青轻晴"},{"qu",   "取去区曲趣"},
    {"quan", "全权泉圈犬"},  {"ran",  "然燃染"},
    {"re",   "热惹"},        {"ren",  "人任认忍刃"},
    {"ri",   "日"},          {"san",  "三散伞"},
    {"shan", "山闪善删"},    {"shang","上尚商伤"},
    {"she",  "设社射舍舌"},  {"shen", "深身审神甚"},
    {"shi",  "是时事使式十石识师"},{"shou","手持收首受"},
    {"shui", "水谁税睡"},    {"tian", "天田添填甜"},
    {"ting", "听停庭厅挺"},  {"tong", "通同童铜统"},
    {"wan",  "完万晚玩碗"},  {"wang", "网往王望忘"},
    {"wei",  "为位未维伟卫"},{"wen",  "问文闻稳温"},
    {"wo",   "我握窝卧"},    {"wu",   "五无午务物雾"},
    {"xi",   "系西希洗喜细"},{"xia",  "下夏吓厦"},
    {"xian", "现线先显险县"},{"xiang","想向象相项响"},
    {"xiao", "小笑效校消"},  {"xie",  "谢写些鞋协"},
    {"xin",  "新心信辛欣"},  {"xing", "行性星型兴醒"},
    {"xiong","兄熊胸雄"},    {"xiu",  "修秀休"},
    {"xue",  "学雪血穴"},    {"yan",  "眼言严研究颜"},
    {"yang", "样阳杨洋氧"},  {"yao",  "要药腰摇邀"},
    {"ye",   "也业夜叶野"},  {"yi",   "一以已意义医衣移"},
    {"yin",  "因音银饮引隐"},{"ying", "应英影营硬赢"},
    {"yong", "用永勇泳涌"},  {"you",  "有又右油游友"},
    {"yu",   "于与语雨玉鱼"},{"yuan", "元原圆远院员"},
    {"yun",  "云运允孕"},    {"zai",  "在再载灾"},
    {"zan",  "咱赞暂"},      {"zao",  "早造糟澡"},
    {"zhe",  "这者着折浙"},  {"zhen", "真镇诊阵珍"},
    {"zheng","正整政证争征"},{"zhi",  "制之知直只支值指"},
    {"zhong","中种重众忠终"},{"zhou", "周州舟粥"},
    {"zhu",  "住主注助著珠"},{"zi",   "子字自资紫"},
    {"zong", "总宗纵综"},    {"zuo",  "做作左座坐"}
};

static int s_active, s_len, s_pick;
static char s_buf[IME_MAX + 1];
unsigned int ime_match(void);

/* Look up the candidate string for a pinyin (exact match). */
static const char* cand_find(const char* py){
    unsigned int i;
    for (i = 0; i < sizeof(cand_table)/sizeof(cand_table[0]); i++){
        const char* a = cand_table[i].s, *b = py;
        while (*a && *a == *b){ a++; b++; }
        if (!*a && !*b) return cand_table[i].cands;
    }
    return 0;
}
/* Number of UTF-8 glyphs in a candidate string (CJK = 3 bytes each here). */
static int cand_count(const char* s){
    int n = 0;
    while (*s){ n++; s += 3; }   /* all candidates are 3-byte CJK */
    return n;
}
/* Pointer to the idx-th candidate glyph (3 UTF-8 bytes). */
const char* ime_cand_at(const char* py, int idx){
    const char* s = cand_find(py);
    if (!s) return 0;
    if (idx < 0) idx = 0;
    while (idx-- > 0 && *s) s += 3;
    return *s ? s : 0;
}
/* Copy exactly one 3-byte CJK glyph (NUL-terminated) so bui_text renders one
 * character, not the rest of the candidate string. */
int ime_cand_glyph(const char* py, int idx, char* buf){
    const char* s = ime_cand_at(py, idx);
    if (!s) return 0;
    buf[0]=s[0]; buf[1]=s[1]; buf[2]=s[2]; buf[3]=0;
    return 1;
}
int ime_cand_count(void){
    const char* s = cand_find(s_buf);
    if (s) return cand_count(s);
    return ime_match() ? 1 : 0;
}
void ime_select(int idx){
    int n = ime_cand_count();
    if (idx < 0) idx = 0;
    if (idx >= n) idx = n - 1;
    s_pick = idx < 0 ? 0 : idx;
}
int ime_selected(void){ return s_pick; }

int  ime_active(void){ return s_active; }
void ime_set(int on){ s_active = on ? 1 : 0; s_len = 0; s_pick = 0; s_buf[0] = 0; }
int  ime_len(void){ return s_len; }
const char* ime_pinyin(void){ return s_buf; }
void ime_cancel(void){ s_len = 0; s_pick = 0; s_buf[0] = 0; }
void ime_backspace(void){ if (s_len > 0){ s_buf[--s_len] = 0; s_pick = 0; } }
int  ime_key(char c){
    if (!s_active) return 0;
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (c < 'a' || c > 'z' || s_len >= IME_MAX) return 0;
    s_buf[s_len++] = c; s_buf[s_len] = 0;
    s_pick = 0;
    return 1;
}
static unsigned int utf8_cp(const char* s){
    unsigned int cp = (unsigned char)s[0] & 0x0F;
    cp = (cp << 6) | ((unsigned char)s[1] & 0x3F);
    cp = (cp << 6) | ((unsigned char)s[2] & 0x3F);
    return cp;
}
unsigned int ime_match(void){
    unsigned int i;
    const char* c;
    if (!s_len) return 0;
    /* Candidate table wins when present: return the selected glyph. */
    c = ime_cand_at(s_buf, s_pick);
    if (c) return utf8_cp(c);
    /* Fallback to the original single-choice table. */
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
