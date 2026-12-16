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
unsigned int ime_match(void);         /* best-match code point, 0 = none */
void ime_cancel(void);                /* clear the pinyin buffer */
void ime_backspace(void);             /* drop the last pinyin letter */
int  ime_utf8(unsigned int cp, char* buf);
#endif
