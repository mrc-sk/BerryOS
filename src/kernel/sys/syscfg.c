/* #1.0: system configuration -- edition (S/H/P), language (zh/en), EULA
 * agreement and installed state.  Persisted as tiny BerryFS files so a
 * reinstall is a real state change, not just a runtime switch. */
#include "berryos.h"

#define F_EDITION "edition"
#define F_LANG    "lang"
#define F_AGREED  "agreed"
#define F_INST    "installed"

/* edition: 1=S (light, English only, task manager only)
 *          2=Home (normal, no updates / package manager / Office)
 *          3=Pro  (everything, internal system file editing) */
static int g_edition = 3;      /* live image defaults to Pro */
static int g_lang    = 1;      /* 1=zh, 0=en */
static int g_agreed  = 0;
static int g_installed = 0;
void syscfg_load_password(void);   /* defined below, called by syscfg_load */

static int read_char(const char* path, char* out){
    long fd = bfs_open(path, BFS_O_RD);
    int rc = -1;
    if (fd >= 0){
        char buf[4];
        long n = bfs_read(fd, buf, sizeof(buf));
        if (n > 0){ *out = buf[0]; rc = 0; }
        bfs_close(fd);
    }
    return rc;
}
static int write_char(const char* path, char c){
    long fd = bfs_open(path, BFS_O_WR | BFS_O_CREAT | BFS_O_TRUNC);
    int rc = -1;
    if (fd >= 0){ rc = (bfs_write(fd, &c, 1) == 1) ? 0 : -1; bfs_close(fd); }
    return rc;
}

void syscfg_load(void){
    char c;
    if (bfs_mounted()){
        if (read_char(F_EDITION, &c) == 0){
            if (c == 'S' || c == 's') g_edition = 1;
            else if (c == 'H' || c == 'h') g_edition = 2;
            else if (c == 'P' || c == 'p') g_edition = 3;
        }
        if (read_char(F_LANG, &c) == 0) g_lang = (c == 'z' || c == 'Z') ? 1 : 0;
        if (read_char(F_AGREED, &c) == 0) g_agreed = (c == 'y' || c == 'Y' || c == '1');
        if (read_char(F_INST, &c) == 0) g_installed = (c == 'y' || c == 'Y' || c == '1');
        syscfg_load_password();
    }
    /* S edition is pure English. */
    if (g_edition == 1) g_lang = 0;
}

int  syscfg_edition(void){ return g_edition; }
int  syscfg_lang(void){ return g_lang; }
int  syscfg_agreed(void){ return g_agreed; }
int  syscfg_installed(void){ return g_installed; }

int syscfg_set_edition(int e){
    if (e < 1 || e > 3) return -1;
    if (e == 3 && !g_agreed) return -2;      /* Pro requires EULA */
    g_edition = e;
    if (e == 1) { g_lang = 0; write_char(F_LANG, 'e'); }
    write_char(F_EDITION, (char)(" SHP"[e]));
    return 0;
}
int syscfg_set_lang(int l){
    if (g_edition == 1) return -2;            /* S is English-only */
    g_lang = l ? 1 : 0;
    write_char(F_LANG, g_lang ? 'z' : 'e');
    return 0;
}
int syscfg_agree(void){
    g_agreed = 1;
    write_char(F_AGREED, 'y');
    return 0;
}
int syscfg_install(int e, int l){
    if (syscfg_set_edition(e) != 0) return -2;
    if (e != 1) syscfg_set_lang(l);
    g_installed = 1;
    write_char(F_INST, 'y');
    return 0;
}
/* Feature gates used by the shell and desktop. */
int syscfg_has(int feature){
    /* 1=taskmgr, 2=devmgr, 3=perfmon, 4=office, 5=pkg, 6=update, 7=sysfile */
    if (feature == 1) return 1;                       /* all editions */
    if (g_edition == 1) return 0;                     /* S: only task manager */
    if (feature == 2 || feature == 3) return 1;       /* Home + Pro */
    if (g_edition == 2) return 0;                     /* Home: no update/pkg/office */
    return 1;                                          /* Pro: everything */
}

/* #12: lock-screen password.  Only a 32-bit FNV-1a hash is stored (never the
 * plaintext) in a tiny BerryFS file, alongside edition/lang/agreed. */
#define F_PASS "passwd"
static unsigned int g_passhash = 0;   /* 0 = no password set */

unsigned int syscfg_hash(const char* s){
    unsigned int h = 2166136261u;
    if (!s) return 0;
    while (*s){ h ^= (unsigned char)*s++; h *= 16777619u; }
    return h ? h : 1;                  /* 0 is reserved for "no password" */
}
static unsigned int parse_hex(const char* s){
    unsigned int v = 0; int i;
    for (i = 0; i < 8 && s[i]; i++){
        unsigned int d;
        char c = s[i];
        if      (c >= '0' && c <= '9') d = (unsigned int)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned int)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned int)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
    }
    return v;
}
static void write_hash(unsigned int h){
    char buf[9]; int i;
    static const char hex[] = "0123456789abcdef";
    for (i = 7; i >= 0; i--){ buf[i] = hex[h & 0xF]; h >>= 4; }
    long fd = bfs_open(F_PASS, BFS_O_WR | BFS_O_CREAT | BFS_O_TRUNC);
    if (fd >= 0){ bfs_write(fd, buf, 8); bfs_close(fd); }
}
void syscfg_load_password(void){
    char buf[9];
    long fd = bfs_open(F_PASS, BFS_O_RD);
    g_passhash = 0;
    if (fd >= 0){
        long n = bfs_read(fd, buf, 8);
        bfs_close(fd);
        if (n == 8){ buf[8] = 0; g_passhash = parse_hex(buf); }
    }
}
int syscfg_set_password(const char* plain){
    g_passhash = syscfg_hash(plain);
    write_hash(g_passhash);
    return 0;
}
int syscfg_has_password(void){ return g_passhash != 0; }
int syscfg_check_password(const char* plain){
    return g_passhash != 0 && syscfg_hash(plain) == g_passhash;
}
int syscfg_clear_password(void){
    g_passhash = 0;
    write_hash(0);
    return 0;
}
