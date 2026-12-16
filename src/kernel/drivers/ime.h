/* #32: tiny pinyin IME.  The keyboard driver captures letters while active;
 * Space commits the best match as UTF-8 into the shell line. */
#ifndef IME_H
#define IME_H
#define IME_MAX 12
int  ime_active(void);
void ime_set(int on);
int  ime_len(void);
const char* ime_pinyin(void);
int  ime_key(char c);                 /* feed a lowercase letter, 1=consumed */
unsigned int ime_match(void);         /* selected-match code point, 0 = none */
void ime_cancel(void);                /* clear the pinyin buffer */
void ime_backspace(void);             /* drop the last pinyin letter */
int  ime_utf8(unsigned int cp, char* buf);
/* #32 candidate UI: homophone list for the current pinyin. */
int  ime_cand_count(void);            /* number of candidates (>=1 if matched) */
const char* ime_cand_at(const char* py, int idx);  /* 3 UTF-8 bytes, or 0 */
int  ime_cand_glyph(const char* py, int idx, char* buf); /* copy one glyph + NUL */
void ime_select(int idx);             /* choose candidate idx (0-based) */
int  ime_selected(void);              /* current candidate index */
#endif
