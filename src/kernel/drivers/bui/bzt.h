/* BUI language pack accessor (kernel side).  BZT/zh-CN.bzt is embedded as a
 * C table by tools/gen_bzt.py.  Return value is UTF-8, or the original key. */
#ifndef BUI_BZT_H
#define BUI_BZT_H
int bzt_cmp(const char* a, const char* b);   /* ASCII strcmp */
const char* bzt_tr(const char* key);
#endif
