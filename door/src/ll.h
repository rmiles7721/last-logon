/* Last Logon - OpenDoors door edition.
 * Port of Last Logon by Daniel Kreuzhofer (MIT, github.com/kreuzhofer/last-logon).
 */
#ifndef LL_H
#define LL_H

#include "OpenDoor.h"
#include "cJSON.h"

#define LL_VERSION "0.7.0"

/* ---- term.c ---- */
void ll_color(int fg, int bg);
void ll_out(const char *s, int n);      /* buffered output (n < 0: strlen) */
void ll_str(const char *s);
void ll_flush(void);                    /* send the buffer to the caller */
void ll_cls(void);
void ll_tcp_nodelay(void);              /* net.c */
void ll_goto(int row, int col);
void ll_pipe(const char *s);            /* CP437 text with |nn pipe codes */
int  ll_pipe_len(const char *s);        /* visible length */
void ll_utf8_to_cp437(const char *in, char *out, size_t outlen);
void ll_upipe(const char *utf8);        /* UTF-8 text with pipe codes */
int  ll_key(void);                      /* upper-cased key, or LLK_* */
int  ll_key_raw(void);                  /* key as typed */
void ll_cursor(int on);
void ll_pause_ms(int ms);
int  ll_key_wait(int ms);              /* key or 0 after ms */

#define LLK_UP    0x1001
#define LLK_DOWN  0x1002
#define LLK_LEFT  0x1003
#define LLK_RIGHT 0x1004
#define LLK_PGUP  0x1005
#define LLK_PGDN  0x1006
#define LLK_ENTER '\r'
#define LLK_ESC   27

/* ---- frame.c: the 80x25 ScreenFrame of the original ---- */
/* Screen size: 40, 80 or wide (132...) columns, 24+ rows (term.c). */
extern int g_cols, g_rows;
void ll_screen_size(int forced_cols, int forced_rows);
#define FR_TOP 2
#define FR_LEFT 3
#define FR_WIDTH (g_cols - 4)
#define FR_BOTTOM (g_rows - 1)
#define LL_NARROW (g_cols < 80)
typedef struct { const char *key; const char *label; } LLHotkey;
void fr_refresh(const char *crumb1, const char *crumb2, const LLHotkey *keys, int nkeys);
void fr_line(const char *pipetext);      /* next content line */
void fr_uline(const char *utf8pipe);     /* next content line, UTF-8 source */
void fr_skip(void);
void fr_center(const char *pipetext);
int  fr_row(void);
void fr_set_row(int row);
int  fr_remaining(void);
int  fr_art(const char *name);           /* art/<name>; returns rows used */
void fr_text_block(const char *utf8pipe);/* multi-line UTF-8 text with \n */
void fr_prompt(const char *pipetext);
void fr_set_mail(int on);
int  fr_wait(const char *valid);         /* hotkey from list */
void fr_any_key(void);
typedef void (*LLRenderItem)(int idx, char *out, size_t n, void *ctx);
int  fr_lightbar(int count, int *sel, int rows, LLRenderItem render, void *ctx,
                 const char *prompt, const char *keys, int *num);
void fr_more(void);                      /* "more" pause, clear, back to top */
void fr_need(int n);                     /* page if fewer than n rows left */

/* ---- data.c ---- */
extern cJSON *g_script;   /* base-script.json */
extern cJSON *g_seed;     /* seed-data.json */
extern cJSON *g_npcs, *g_puzzles, *g_fs, *g_prompts, *g_config, *g_areas;
int  data_load(const char *dir);
const char *data_str(cJSON *obj, const char *key, int de);  /* key or keyDe */

/* ---- player.c ---- */
typedef struct {
   char id[96];
   char handle[40];
   int  de;                 /* German */
   long created;
   long last_login;
   int  logins;
   int  interactions;
   char chapter[24];
   cJSON *features;         /* array of strings */
   cJSON *beats;            /* array of completed beat tags */
   cJSON *state;            /* the whole JSON document */
} LLPlayer;
extern LLPlayer g_pl;
int  pl_load(const char *dir, const char *id, const char *handle);  /* 1 = new */
void pl_save(void);
int  pl_has_feature(const char *f);
void pl_unlock(const char *f);
int  pl_beat_done(const char *tag);
void pl_mark_beat(const char *tag);
int  pl_int(const char *k, int def);
const char *pl_str(const char *k, const char *def);
void pl_set_int(const char *k, int v);
void pl_set_str(const char *k, const char *v);
cJSON *pl_arr(const char *k);
int  pl_arr_has(const char *k, const char *v);
void pl_arr_add(const char *k, const char *v);

/* ---- term.c additions ---- */
void ll_cp437_to_utf8(const char *in, char *out, size_t outlen);
int  ll_input(char *buf, int maxlen, int width);   /* CP437 line input; returns length */

/* ---- ai.c ---- */
void ai_init(const char *cfgpath);
int  ai_available(void);
cJSON *ai_killer_reply(const char *player_text_utf8);   /* {text,mood,...} or NULL */
char *ai_killer_message(const char *reason);           /* malloc'd or NULL */
const char *ai_fallback_line(void);

/* ---- game.c ---- */
void mail_send(const char *from, const char *subject, const char *body_utf8);
int  mail_unread(void);
void mail_screen(void);
void chat_screen(void);
void beats_run(const char *action);   /* NULL = login/menu check */
const char *game_bbs_name(void);

/* ---- bbs.c (the fake board) ---- */
void bbs_messages(void);
void bbs_bulletins(void);
void bbs_voting(void);
void bbs_oneliners(void);
void bbs_who(void);
void bbs_profile(void);
void bbs_last_callers(void);
void bbs_system_stats(void);
void bbs_new_scan(void);
void bbs_record_call(void);

/* ---- puzzle.c ---- */
cJSON *puzzle_def(const char *tag);
int  puzzle_solved(const char *tag);
const char *puzzle_check_text(const char *text_utf8);
int  puzzle_apply(const char *tag, const char *channel);
int  puzzle_listen(const char *text_utf8, const char *channel, int announce);
void journal_screen(void);

/* ---- games.c ---- */
void games_menu(void);

/* fx.c - screen effects (upstream narrative.ts) */
void fx_begin(void);
int  fx_skipped(void);
void fx_pause(int ms);
void fx_type(const char *pipetext, int ms);
void fx_glitch(void);
void fx_flash(void);
void fx_distort(void);
void fx_creepy(const char *text, int fg);
void fx_connect(void);
void fx_disconnect(void);
void fr_text_block_typed(const char *utf8pipe, int ms);  /* fr_text_block, typed out */

/* ---- terminal.c ---- */
void hidden_terminal(void);

/* ---- log.c ---- */
void ll_log(const char *fmt, ...);
unsigned long ll_ms(void);

/* ---- npc.c ---- */
extern long g_prev_login;
void npc_tick(int at_login);

#endif
