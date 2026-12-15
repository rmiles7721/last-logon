/* bbs.c - the "fake BBS" of The Neon Underground (Phase 3): message areas,
 * bulletins, voting booth, one-liners, who's online, last callers, user
 * profile, system stats and the new-message scan. Ported from
 * src/core/bbs.ts of the original. As in the original, every player has
 * their own copy of the board: the seeded content (seed-data.json, dated
 * relative to the player's first call) plus what the player posts.
 * Lists use number entry, not lightbars.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>
#include "ll.h"

static const LLHotkey HK_BACK[] = { { "Q", "Back" } };
static time_t g_session_start;

#define T(s_en, s_de) (g_pl.de ? (s_de) : (s_en))

/* ------------------------------------------------------------- helpers */
/* Seed timestamps: N days before the player's first call, at a night-heavy
 * hour picked from the item's index (the original uses random hours). */
static time_t seed_time(int days_ago, int idx)
{
   static const int night[] = { 21, 22, 23, 0, 1, 2, 3 };
   unsigned h = (unsigned)idx * 2654435761u;
   time_t base = (time_t)(g_pl.created ? g_pl.created : time(NULL)) - (time_t)days_ago * 86400;
   struct tm tmv = *localtime(&base);
   tmv.tm_hour = (h % 10) < 7 ? night[(h >> 8) % 7] : 8 + (int)((h >> 12) % 13);
   tmv.tm_min = (int)((h >> 16) % 60);
   tmv.tm_sec = 0;
   {
      time_t t = mktime(&tmv);
      if(days_ago == 0 && t > time(NULL)) t = time(NULL) - 3600 - (time_t)(idx % 50) * 60;
      return t;
   }
}

static void fmt_date(time_t t, char *out, size_t n)
{
   strftime(out, n, "%m/%d/%y", localtime(&t));
}

static void fmt_dt(time_t t, char *out, size_t n)
{
   strftime(out, n, "%m/%d/%y %H:%M", localtime(&t));
}

/* UTF-8 -> CP437, cut to w columns, padded with spaces (w < 0: no pad). */
static void cell(const char *utf8, int w, char *out, size_t n)
{
   char cp[600];
   ll_utf8_to_cp437(utf8, cp, sizeof(cp));
   if(w >= 0) snprintf(out, n, "%-*.*s", w, w, cp);
   else snprintf(out, n, "%s", cp);
}

static void rule(void)
{
   char line[220];
   int i, w = FR_WIDTH;
   strcpy(line, "|08");
   for(i = 0; i < w && i < 200; ++i) line[3 + i] = (char)0xC4;
   line[3 + i] = '\0';
   fr_line(line);
}

static cJSON *seed(const char *k) { return cJSON_GetObjectItemCaseSensitive(g_seed, k); }

static void note_interaction(void) { ++g_pl.interactions; }

/* Read a number (digits + Enter) or a single command key from `valid`.
 * Returns the key, or '#' with *num set, or '\r' for a bare Enter. */
static int num_or_key(const char *valid, int *num)
{
   char buf[8];
   int n = 0;
   for(;;)
   {
      int k = ll_key();
      if(k >= '0' && k <= '9' && n < 5)
      {
         char c = (char)k;
         buf[n++] = c;
         ll_out(&c, 1);
         ll_flush();
         continue;
      }
      if((k == 8 || k == 127) && n > 0) { --n; ll_str("\b \b"); continue; }
      if(k == '\r')
      {
         if(n == 0) return '\r';
         buf[n] = '\0';
         *num = atoi(buf);
         return '#';
      }
      if(n == 0 && k < 256 && k && strchr(valid, k)) return k;
      if(n == 0 && k == LLK_ESC && strchr(valid, 'Q')) return 'Q';
      if(n == 0 && (k == LLK_PGDN || k == LLK_DOWN) && strchr(valid, '+')) return '+';
      if(n == 0 && (k == LLK_PGUP || k == LLK_UP) && strchr(valid, '-')) return '-';
   }
}

/* Prompt and line input that never runs past the frame: on narrow screens
 * the input goes on its own row when the prompt leaves too little room. */
static int prompt_input(const char *prompt, char *buf, int maxlen)
{
   int room = FR_WIDTH - ll_pipe_len(prompt) - 1;
   if(room < maxlen && room < 20)
   {
      fr_line(prompt);
      fr_prompt("|15");
      room = FR_WIDTH - 1;
   }
   else
      fr_prompt(prompt);
   if(maxlen > room) maxlen = room;
   return ll_input(buf, maxlen + 1, maxlen);
}

static int yes_no(const char *prompt)
{
   int k;
   fr_prompt(prompt);
   ll_pipe(T(" |08(|15Y|08/|15N|08) ", " |08(|15J|08/|15N|08) "));
   k = fr_wait(g_pl.de ? "JYN" : "YN");
   return k == 'Y' || k == 'J';
}

/* ---------------------------------------------------------- message areas */
typedef struct { const char *tag, *name; int minwrite; } Area;
static Area areas[32];
static int nareas = 0;
static const char *cur_area = "local.general";

static void load_areas(void)
{
   cJSON *conf, *a;
   if(nareas) return;
   cJSON_ArrayForEach(conf, cJSON_GetObjectItemCaseSensitive(g_areas, "conferences"))
   {
      const char *ct = data_str(conf, "tag", 0);
      if(!strcmp(ct, "mail") || !strcmp(ct, "lastlogon")) continue;
      cJSON_ArrayForEach(a, cJSON_GetObjectItemCaseSensitive(conf, "areas"))
      {
         if(nareas >= 32) break;
         areas[nareas].tag = data_str(a, "tag", 0);
         areas[nareas].name = data_str(a, "name", 0);
         {
            cJSON *mw = cJSON_GetObjectItem(a, "minWriteLevel");
            areas[nareas].minwrite = cJSON_IsNumber(mw) ? mw->valueint : 0;
         }
         ++nareas;
      }
   }
}

static const Area *area_by_tag(const char *tag)
{
   int i;
   load_areas();
   for(i = 0; i < nareas; ++i) if(!strcmp(areas[i].tag, tag)) return &areas[i];
   return nareas ? &areas[0] : NULL;
}

typedef struct { const char *from, *to, *subj, *body; time_t t; } Msg;
static Msg msgs[600];
static int nmsgs = 0;

static int msg_cmp(const void *a, const void *b)
{
   const Msg *x = (const Msg *)a, *y = (const Msg *)b;
   return x->t < y->t ? -1 : x->t > y->t ? 1 : 0;
}

/* All messages of an area, oldest first: seeded ones plus the player's. */
static int load_msgs(const char *tag)
{
   cJSON *m;
   int i = 0;
   nmsgs = 0;
   cJSON_ArrayForEach(m, seed("messages"))
   {
      if(nmsgs < 600 && !strcmp(data_str(m, "areaTag", 0), tag))
      {
         msgs[nmsgs].from = data_str(m, "fromHandle", 0);
         msgs[nmsgs].to = data_str(m, "toName", 0);
         msgs[nmsgs].subj = data_str(m, "subject", 0);
         msgs[nmsgs].body = data_str(m, "body", 0);
         msgs[nmsgs].t = seed_time((int)cJSON_GetNumberValue(cJSON_GetObjectItem(m, "daysAgo")), i);
         ++nmsgs;
      }
      ++i;
   }
   cJSON_ArrayForEach(m, pl_arr("posts"))
   {
      if(nmsgs < 600 && !strcmp(data_str(m, "area", 0), tag))
      {
         msgs[nmsgs].from = data_str(m, "from", 0);
         msgs[nmsgs].to = data_str(m, "to", 0);
         msgs[nmsgs].subj = data_str(m, "subject", 0);
         msgs[nmsgs].body = data_str(m, "body", 0);
         msgs[nmsgs].t = (time_t)cJSON_GetNumberValue(cJSON_GetObjectItem(m, "time"));
         ++nmsgs;
      }
   }
   qsort(msgs, nmsgs, sizeof(Msg), msg_cmp);
   return nmsgs;
}

static int last_read(const char *tag)
{
   cJSON *lr = cJSON_GetObjectItemCaseSensitive(g_pl.state, "lastRead");
   cJSON *v = lr ? cJSON_GetObjectItemCaseSensitive(lr, tag) : NULL;
   return cJSON_IsNumber(v) ? v->valueint : 0;
}

static void set_last_read(const char *tag, int n)
{
   cJSON *lr = cJSON_GetObjectItemCaseSensitive(g_pl.state, "lastRead");
   if(!cJSON_IsObject(lr)) { cJSON_DeleteItemFromObject(g_pl.state, "lastRead"); lr = cJSON_AddObjectToObject(g_pl.state, "lastRead"); }
   if(n <= last_read(tag)) return;
   cJSON_DeleteItemFromObject(lr, tag);
   cJSON_AddNumberToObject(lr, tag, n);
}

static int unread_in(const char *tag)
{
   int n = load_msgs(tag) - last_read(tag);
   return n > 0 ? n : 0;
}

static void post_message(const Msg *reply);

static void read_message_at(int idx)
{
   static const LLHotkey hk[] = { { "N", "Next" }, { "P", "Prev" }, { "R", "Reply" }, { "Q", "Back" } };
   static const LLHotkey hkde[] = { { "N", "N\x84" "chste" }, { "P", "Vorige" }, { "R", "Antworten" }, { "Q", "Zur\x81" "ck" } };
   const Area *ar = area_by_tag(cur_area);
   while(idx >= 0 && idx < nmsgs)
   {
      Msg *m = &msgs[idx];
      char line[400], a[200], b[120], dt[32];
      int k;
      fr_refresh(game_bbs_name(), ar ? ar->name : "Messages", g_pl.de ? hkde : hk, 4);
      fmt_dt(m->t, dt, sizeof(dt));
      cell(m->from, LL_NARROW ? 26 : 26, a, sizeof(a));
      if(LL_NARROW)
      {
         snprintf(line, sizeof(line), "|01%s |11%s", T("From:", "Von: "), a); fr_line(line);
         cell(m->to, 26, a, sizeof(a));
         snprintf(line, sizeof(line), "|01%s |11%s", T("To:  ", "An:  "), a); fr_line(line);
         snprintf(line, sizeof(line), "|01%s |11%s  |08%d/%d", T("Date:", "Dat.:"), dt, idx + 1, nmsgs); fr_line(line);
      }
      else
      {
         snprintf(line, sizeof(line), "|01%s|11%s |01%s|11%s", T(" From : ", "  Von : "), a, T("Date: ", "Dat.: "), dt); fr_line(line);
         cell(m->to, 26, a, sizeof(a));
         snprintf(b, sizeof(b), g_pl.de ? "%d von %d" : "%d of %d", idx + 1, nmsgs);
         snprintf(line, sizeof(line), "|01%s|11%s |01%s|11%s", T("   To : ", "   An : "), a, T("Msg#: ", "Nr. : "), b); fr_line(line);
      }
      cell(m->subj, FR_WIDTH - 8, a, sizeof(a));
      snprintf(line, sizeof(line), "|01%s|15%s", LL_NARROW ? T("Subj: ", "Betr: ") : T(" Subj : ", " Betr : "), a); fr_line(line);
      rule();
      {
         /* quoted lines in dark cyan, others light gray */
         char body[8000], *p, *nl;
         size_t o = 0;
         const char *s = m->body;
         int bol = 1;
         while(*s && o + 8 < sizeof(body))
         {
            if(bol) { const char *c = (*s == '>') ? "|03" : "|07"; memcpy(body + o, c, 3); o += 3; }
            bol = (*s == '\n');
            body[o++] = *s++;
         }
         body[o] = '\0';
         (void)p; (void)nl;
         fr_text_block(body);
      }
      set_last_read(cur_area, idx + 1);
      pl_save();
      fr_need(2);
      fr_prompt(T("|08[|14N|08]ext [|14P|08]rev [|14R|08]eply [|14Q|08]uit: ",
                  "|08[|14N|08]\x84" "chste [|14P|08]vorige [|14R|08]antw. [|14Q|08]: "));
      k = fr_wait("NPRQ\r");
      if(k == 'N' || k == '\r') { note_interaction(); ++idx; if(idx >= nmsgs) return; continue; }
      if(k == 'P') { note_interaction(); if(idx > 0) --idx; continue; }
      if(k == 'R')
      {
         Msg copy = *m;
         note_interaction();
         post_message(&copy);
         load_msgs(cur_area);
         continue;
      }
      return;
   }
}

static void render_area(int i, char *line, size_t n, void *ctx)
{
   char name[80];
   int cnt = load_msgs(areas[i].tag), un = cnt - last_read(areas[i].tag);
   (void)ctx;
   if(un < 0) un = 0;
   cell(areas[i].name, LL_NARROW ? 20 : 30, name, 80);
   if(LL_NARROW)
      snprintf(line, n, "|08%s|11%2d |11%s |08%3d%s", !strcmp(cur_area, areas[i].tag) ? ">" : " ",
         i + 1, name, cnt, un ? "|10*" : "");
   else
   {
      char cnts[24], uns[24] = "";
      snprintf(cnts, sizeof(cnts), "%d msgs", cnt);
      if(un) snprintf(uns, sizeof(uns), g_pl.de ? "%d neu" : "%d new", un);
      snprintf(line, n, "|08 %s |11%-4d%s|08%-10s|10%s", !strcmp(cur_area, areas[i].tag) ? ">" : " ",
         i + 1, name, cnts, uns);
   }
}

static void change_area(void)
{
   static const LLHotkey hk[] = { { "Up/Dn", "Select" }, { "Enter", "Choose" }, { "Q", "Back" } };
   static const LLHotkey hkde[] = { { "Up/Dn", "W\x84hlen" }, { "Enter", "Nehmen" }, { "Q", "Zur\x81" "ck" } };
   int i, n = 0, k, sel = 0;
   load_areas();
   for(i = 0; i < nareas; ++i) if(!strcmp(cur_area, areas[i].tag)) sel = i;
   fr_refresh(game_bbs_name(), T("Change Area", "Bereich w\x84hlen"), g_pl.de ? hkde : hk, 3);
   fr_line(T("|14 Select Message Area", "|14 Nachrichtenbereich w\x84hlen"));
   rule();
   k = fr_lightbar(nareas, &sel, FR_BOTTOM - fr_row() - 1, render_area, NULL,
      T("|11Enter/# = choose, |14Q|11 = keep: |15", "|11Enter/Nr. = w\x84hlen, |14Q|11 = behalten: |15"), "Q", &n);
   if(k == '\r') cur_area = areas[sel].tag;
   else if(k == '#' && n >= 1 && n <= nareas) cur_area = areas[n - 1].tag;
}

static void scan_messages(int at_login)
{
   char line[200], name[80];
   int i, total = 0, mail = mail_unread();
   load_areas();
   if(at_login)
   {
      for(i = 0; i < nareas; ++i) total += unread_in(areas[i].tag);
      if(total == 0 && mail == 0) return;
      total = 0;
   }
   fr_refresh(game_bbs_name(), T(at_login ? "New Messages" : "Scan", at_login ? "Neue Nachrichten" : "Scan"), HK_BACK, at_login ? 0 : 1);
   fr_skip();
   fr_line(T("|14 Scanning for new messages...", "|14 Suche nach neuen Nachrichten..."));
   fr_skip();
   if(mail > 0)
   {
      snprintf(line, sizeof(line), g_pl.de ? "|12  \x10 |15Du hast %d neue Post!" : "|12  \x10 |15You have %d new mail!", mail);
      fr_line(line);
   }
   for(i = 0; i < nareas; ++i)
   {
      int un = unread_in(areas[i].tag);
      if(un <= 0) continue;
      cell(areas[i].name, LL_NARROW ? 24 : 35, name, sizeof(name));
      snprintf(line, sizeof(line), g_pl.de ? "|11  %s|10%d neu" : "|11  %s|10%d new", name, un);
      fr_line(line);
      total += un;
   }
   fr_skip();
   total += mail;
   if(total == 0) fr_line(T("|08  No new messages.", "|08  Keine neuen Nachrichten."));
   else
   {
      snprintf(line, sizeof(line), g_pl.de ? "|15  %d neue Nachricht%s insgesamt." : "|15  %d new message%s total.",
         total, total == 1 ? "" : (g_pl.de ? "en" : "s"));
      fr_line(line);
   }
   fr_any_key();
}

void bbs_new_scan(void) { scan_messages(1); }

static void post_message(const Msg *reply)
{
   const Area *ar = area_by_tag(cur_area);
   char to[40], subj[80], in[240], line[300], def_subj[100];
   char body[6000] = "";
   int nlines = 0, blanks = 0;
   if(!ar) return;
   if(ar->minwrite > 20)
   {
      fr_refresh(game_bbs_name(), ar->name, HK_BACK, 0);
      fr_skip();
      fr_line(T("|12You don't have write access to this area.", "|12Du hast keine Schreibrechte in diesem Bereich."));
      fr_any_key();
      return;
   }
   fr_refresh(game_bbs_name(), reply ? T("Reply", "Antwort") : T("Post", "Schreiben"), NULL, 0);
   {
      char an[60], hn[60];
      cell(ar->name, -1, an, sizeof(an));
      cell(g_pl.handle, -1, hn, sizeof(hn));
      if(LL_NARROW)
      {
         snprintf(line, sizeof(line), g_pl.de ? "|08Bereich: %s" : "|08Area: %s", an); fr_line(line);
         snprintf(line, sizeof(line), g_pl.de ? "|08Von: %s" : "|08From: %s", hn); fr_line(line);
      }
      else
      {
         snprintf(line, sizeof(line), g_pl.de ? "|08Bereich: %s  Von: %s" : "|08Area: %s  From: %s", an, hn);
         fr_line(line);
      }
   }
   fr_skip();
   /* To */
   {
      char dflt[40];
      cell(reply ? reply->from : "All", -1, dflt, sizeof(dflt));
      snprintf(line, sizeof(line), g_pl.de ? "|11An [%s]: |15" : "|11To [%s]: |15", dflt);
      if(prompt_input(line, in, 30) == 0) strcpy(in, dflt);
      ll_cp437_to_utf8(in, to, sizeof(to));
      fr_skip();
   }
   /* Subject */
   def_subj[0] = '\0';
   if(reply)
   {
      const char *s = reply->subj;
      if(!strncasecmp(s, "Re: ", 4)) s += 4;
      snprintf(def_subj, sizeof(def_subj), "Re: %s", s);
   }
   {
      char dc[100];
      cell(def_subj, LL_NARROW ? 14 : 25, dc, sizeof(dc));
      { char *e = dc + strlen(dc); while(e > dc && e[-1] == ' ') *--e = '\0'; }
      snprintf(line, sizeof(line), "|11%s%s%s%s: |15", T("Subject", "Betreff"), *dc ? " [" : "", dc, *dc ? "]" : "");
      if(prompt_input(line, in, 72) == 0)
      {
         if(!def_subj[0])
         {
            fr_skip();
            fr_line(T("|12Subject is required.", "|12Ein Betreff ist n\x94tig."));
            fr_any_key();
            return;
         }
         snprintf(subj, sizeof(subj), "%s", def_subj);
      }
      else
         ll_cp437_to_utf8(in, subj, sizeof(subj));
      fr_skip();
   }
   fr_skip();
   /* Quote */
   if(reply)
   {
      const char *s = reply->body;
      int q = 0;
      while(*s && q < 4)
      {
         const char *e = strchr(s, '\n');
         size_t l = e ? (size_t)(e - s) : strlen(s);
         if(strlen(body) + l + 4 < sizeof(body))
         {
            strcat(body, "> ");
            strncat(body, s, l);
            strcat(body, "\n");
         }
         ++q;
         s += l + (e ? 1 : 0);
      }
      strcat(body, "\n");
   }
   fr_line(T("|08Type your message (two blank lines or /S to finish, /A to abort):",
             "|08Nachricht eingeben (zwei Leerzeilen oder /S = fertig, /A = abbrechen):"));
   rule();
   if(body[0])
   {
      char q[3000];
      snprintf(q, sizeof(q), "|03%s", body);
      fr_text_block(q);
   }
   for(;;)
   {
      fr_need(2);
      fr_prompt("|07");
      ll_input(in, FR_WIDTH - 1, FR_WIDTH - 1);
      fr_skip();
      if(!strcasecmp(in, "/a"))
      {
         fr_line(T("|14Message aborted.", "|14Nachricht verworfen."));
         ll_pause_ms(1000);
         return;
      }
      if(!strcasecmp(in, "/s")) break;
      if(!in[0])
      {
         if(++blanks >= 2) break;
      }
      else blanks = 0;
      {
         char u8[720];
         ll_cp437_to_utf8(in, u8, sizeof(u8));
         if(strlen(body) + strlen(u8) + 2 < sizeof(body)) { strcat(body, u8); strcat(body, "\n"); }
      }
      if(++nlines >= 99) break;
   }
   /* trim trailing blank lines */
   {
      size_t l = strlen(body);
      while(l && (body[l-1] == '\n' || body[l-1] == ' ')) body[--l] = '\0';
   }
   fr_need(3);
   if(!body[0])
   {
      fr_line(T("|12Message aborted (empty body).", "|12Nachricht verworfen (leer)."));
      fr_any_key();
      return;
   }
   if(yes_no(T("|11Save this message?", "|11Nachricht speichern?")))
   {
      cJSON *p = cJSON_CreateObject();
      cJSON_AddStringToObject(p, "area", cur_area);
      cJSON_AddStringToObject(p, "from", g_pl.handle);
      cJSON_AddStringToObject(p, "to", to);
      cJSON_AddStringToObject(p, "subject", subj);
      cJSON_AddStringToObject(p, "body", body);
      cJSON_AddNumberToObject(p, "time", (double)time(NULL));
      cJSON_AddItemToArray(pl_arr("posts"), p);
      pl_set_int("posts_count", pl_int("posts_count", 0) + 1);
      {
         char both[6200];
         snprintf(both, sizeof(both), "%s %s", body, subj);
         puzzle_listen(both, "message_board", 0);
      }
      /* own posts aren't "new" */
      set_last_read(cur_area, load_msgs(cur_area));
      pl_save();
      fr_skip();
      fr_line(T("|10Message posted!", "|10Nachricht gespeichert!"));
   }
   else
   {
      fr_skip();
      fr_line(T("|14Message aborted.", "|14Nachricht verworfen."));
   }
   ll_pause_ms(1000);
}

static int g_lr;   /* last-read of the listed area, for render_msg */

static void render_msg(int i, char *line, size_t n, void *ctx)
{
   char fr[40], to[40], sj[120], dt[16];
   int un = i >= g_lr;
   (void)ctx;
   fmt_date(msgs[i].t, dt, sizeof(dt));
   if(LL_NARROW)
   {
      cell(msgs[i].from, 11, fr, sizeof(fr));
      cell(msgs[i].subj, FR_WIDTH - 17, sj, sizeof(sj));
      snprintf(line, n, "%s%s|11%-4d|11%s |15%s", un ? "|10" : "|08", un ? "*" : " ", i + 1, fr, sj);
   }
   else
   {
      int sw = g_cols >= 120 ? 50 : 24;
      cell(msgs[i].from, 15, fr, sizeof(fr));
      cell(msgs[i].to, 15, to, sizeof(to));
      cell(msgs[i].subj, sw, sj, sizeof(sj));
      snprintf(line, n, "%s%s|11%-4d|11%s |07%s |15%s |08%s", un ? "|10" : "|08", un ? "*" : " ",
         i + 1, fr, to, sj, dt);
   }
}

void bbs_messages(void)
{
   static const LLHotkey hk[] = { { "Up/Dn", "Select" }, { "Enter", "Read" }, { "P", "Post" }, { "C", "Area" }, { "S", "Scan" }, { "Q", "Back" } };
   static const LLHotkey hkde[] = { { "Up/Dn", "W\x84hlen" }, { "Enter", "Lesen" }, { "P", "Schreiben" }, { "C", "Bereich" }, { "S", "Scan" }, { "Q", "Zur\x81" "ck" } };
   int sel = -1;
   const char *sel_area = NULL;
   for(;;)
   {
      const Area *ar = area_by_tag(cur_area);
      int n, lr, unread, rows, k, num = 0;
      char line[400], an[80];
      if(!ar) return;
      cur_area = ar->tag;
      n = load_msgs(cur_area);
      lr = last_read(cur_area);
      g_lr = lr;
      unread = n - lr > 0 ? n - lr : 0;
      fr_refresh(game_bbs_name(), T("Messages", "Nachrichten"), g_pl.de ? hkde : hk, 6);
      cell(ar->name, -1, an, sizeof(an));
      if(LL_NARROW)
      {
         snprintf(line, sizeof(line), g_pl.de ? "|01 Bereich: |11%s" : "|01 Area: |11%s", an);
         fr_line(line);
         snprintf(line, sizeof(line), g_pl.de ? "|08 %d Nachrichten, |10%d neu" : "|08 %d msgs, |10%d new", n, unread);
         fr_line(line);
      }
      else
      {
         snprintf(line, sizeof(line), g_pl.de ? "|01 Bereich: |11%s |08(%d Nachr., |10%d neu|08)" : "|01 Area: |11%s |08(%d msgs, |10%d new|08)",
            an, n, unread);
         fr_line(line);
      }
      rule();
      if(n == 0)
      {
         fr_skip();
         fr_line(T("|08  No messages in this area.", "|08  Keine Nachrichten in diesem Bereich."));
      }
      else
      {
         if(LL_NARROW)
            fr_line(T("|01 #   From        Subject", "|01 #   Von         Betreff"));
         else if(g_cols >= 120)
            fr_line(T("|01 #   From            To              Subject                                            Date",
                      "|01 #   Von             An              Betreff                                            Datum"));
         else
            fr_line(T("|01 #   From            To              Subject                  Date",
                      "|01 #   Von             An              Betreff                  Datum"));
         rule();
      }
      rows = FR_BOTTOM - fr_row() - 1;
      if(rows < 3) rows = 3;
      if(sel_area != cur_area || sel < 0) { sel = lr < n ? lr : n - 1; sel_area = cur_area; }   /* first new one */
      k = fr_lightbar(n, &sel, rows, render_msg, NULL,
         LL_NARROW ? T("|11Enter/#, |14P|11ost |14C|11 |14S|11can |14Q|11: |15", "|11Enter/Nr., |14P C S Q|11: |15")
         : T("|11Enter/# read, |14P|11ost, |14C|11hg area, |14S|11can, |14Q|11uit: |15",
           "|11Enter/Nr. lesen, |14P|11 schreiben, |14C|11 Bereich, |14S|11can, |14Q|11: |15"),
         "PCSQ", &num);
      switch(k)
      {
         case '#':
            if(num >= 1 && num <= n) { sel = num - 1; note_interaction(); read_message_at(num - 1); }
            break;
         case '\r':
            if(n) { note_interaction(); read_message_at(sel); }
            break;
         case 'P': note_interaction(); post_message(NULL); sel = -1; break;
         case 'C': note_interaction(); change_area(); sel = -1; break;
         case 'S': scan_messages(0); break;
         case 'Q': pl_save(); return;
      }
      pl_save();
   }
}

/* -------------------------------------------------------------- bulletins */
static void render_bulletin(int i, char *line, size_t n, void *ctx)
{
   cJSON *b = cJSON_GetArrayItem(seed("bulletins"), i);
   int num_b = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(b, "number"));
   char t[120], dt[16];
   (void)ctx;
   cell(data_str(b, "title", g_pl.de), LL_NARROW ? FR_WIDTH - 6 : 55, t, sizeof(t));
   fmt_date(seed_time(30 + num_b * 7, num_b), dt, sizeof(dt));
   if(LL_NARROW) snprintf(line, n, "|11#%-4d|15%s", num_b, t);
   else snprintf(line, n, "|11#%-4d|15%s|08%s", num_b, t, dt);
}

void bbs_bulletins(void)
{
   static const LLHotkey hk[] = { { "Up/Dn", "Select" }, { "Enter", "Read" }, { "Q", "Back" } };
   static const LLHotkey hkde[] = { { "Up/Dn", "W\x84hlen" }, { "Enter", "Lesen" }, { "Q", "Zur\x81" "ck" } };
   int sel = 0;
   for(;;)
   {
      cJSON *b, *list = seed("bulletins");
      int n = cJSON_GetArraySize(list), k, num = 0, idx = -1;
      char line[300];
      fr_refresh(game_bbs_name(), "Bulletins", g_pl.de ? hkde : hk, 3);
      if(n == 0)
      {
         fr_skip();
         fr_line(T("|08  No bulletins available.", "|08  Keine Bulletins vorhanden."));
         fr_any_key();
         return;
      }
      fr_line(T("|14 System Bulletins", "|14 System-Bulletins"));
      rule();
      k = fr_lightbar(n, &sel, FR_BOTTOM - fr_row() - 1, render_bulletin, NULL,
         T("|11Enter/# = read, |14Q|11 = back: |15", "|11Enter/Nr. = lesen, |14Q|11 = zur\x81" "ck: |15"), "Q", &num);
      if(k == '\r') idx = sel;
      else if(k == '#')
      {
         int i = 0;
         cJSON_ArrayForEach(b, list) { if((int)cJSON_GetNumberValue(cJSON_GetObjectItem(b, "number")) == num) idx = i; ++i; }
      }
      else return;
      if(idx < 0) continue;
      sel = idx;
      b = cJSON_GetArrayItem(list, idx);
      {
         char crumb[24], title[200];
         int nb = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(b, "number"));
         snprintf(crumb, sizeof(crumb), "#%d", nb);
         fr_refresh(game_bbs_name(), crumb, HK_BACK, 1);
         cell(data_str(b, "title", g_pl.de), -1, title, sizeof(title));
         snprintf(line, sizeof(line), "|14 Bulletin #%d: |15%s", nb, title);
         fr_line(line);
         rule();
         fr_text_block(data_str(b, "body", g_pl.de));
         fr_any_key();
      }
   }
}

/* ------------------------------------------------------------ voting booth */
static int my_vote(int poll)
{
   char key[16];
   cJSON *v = cJSON_GetObjectItemCaseSensitive(g_pl.state, "votes");
   snprintf(key, sizeof(key), "%d", poll);
   v = v ? cJSON_GetObjectItemCaseSensitive(v, key) : NULL;
   return cJSON_IsNumber(v) ? v->valueint : -1;
}

static void render_poll(int i, char *line, size_t n, void *ctx)
{
   cJSON *p = cJSON_GetArrayItem(seed("polls"), i);
   int votes = cJSON_GetArraySize(cJSON_GetObjectItem(p, "votes")) + (my_vote(i) >= 0);
   char q[200];
   (void)ctx;
   cell(data_str(p, "question", g_pl.de), LL_NARROW ? FR_WIDTH - 12 : 55, q, sizeof(q));
   snprintf(line, n, "|11%2d %s|15%s |08%d %s", i + 1, my_vote(i) >= 0 ? "|10\xFB" : " ", q, votes,
      g_pl.de ? "St." : "votes");
}

void bbs_voting(void)
{
   static const LLHotkey hk[] = { { "Up/Dn", "Select" }, { "Enter", "Vote" }, { "Q", "Back" } };
   static const LLHotkey hkde[] = { { "Up/Dn", "W\x84hlen" }, { "Enter", "Abstimmen" }, { "Q", "Zur\x81" "ck" } };
   int vsel = 0;
   for(;;)
   {
      cJSON *p, *list = seed("polls");
      int n = cJSON_GetArraySize(list), i = 0, k, num = 0;
      char line[300], q[200];
      fr_refresh(game_bbs_name(), T("Voting Booth", "Abstimmungen"), g_pl.de ? hkde : hk, 3);
      if(n == 0)
      {
         fr_skip();
         fr_line(T("|08  No active polls.", "|08  Keine laufenden Abstimmungen."));
         fr_any_key();
         return;
      }
      fr_line(T("|14 Active Polls", "|14 Laufende Abstimmungen"));
      rule();
      (void)i; (void)line; (void)q;
      k = fr_lightbar(n, &vsel, FR_BOTTOM - fr_row() - 1, render_poll, NULL,
         T("|11Enter/# = vote, |14Q|11 = back: |15", "|11Enter/Nr. = abstimmen, |14Q|11 = zur\x81" "ck: |15"), "Q", &num);
      if(k == '\r') num = vsel + 1;
      else if(k != '#') return;
      if(num < 1 || num > n) continue;
      vsel = num - 1;
      p = cJSON_GetArrayItem(list, num - 1);
      {
         cJSON *opts = cJSON_GetObjectItem(p, "options"), *votes = cJSON_GetObjectItem(p, "votes"), *o, *v;
         int nopt = cJSON_GetArraySize(opts), total = cJSON_GetArraySize(votes), mine = my_vote(num - 1), j = 0;
         int barw = LL_NARROW ? 8 : (g_cols >= 120 ? 50 : 30), labw = LL_NARROW ? 12 : 25;
         note_interaction();
         if(mine >= 0) ++total;
         fr_refresh(game_bbs_name(), T("Poll", "Abstimmung"), HK_BACK, 1);
         fr_skip();
         cell(data_str(p, "question", g_pl.de), -1, q, sizeof(q));
         snprintf(line, sizeof(line), "|15 %s", q);
         fr_text_block(line);
         fr_skip();
         cJSON_ArrayForEach(o, opts)
         {
            int cnt = (mine == j), b, pct;
            char lab[80], bar[64];
            cJSON_ArrayForEach(v, votes) if((int)cJSON_GetNumberValue(cJSON_GetObjectItem(v, "option")) == j) ++cnt;
            pct = total ? (cnt * 100 + total / 2) / total : 0;
            b = total ? (cnt * barw + total / 2) / total : 0;
            memset(bar, 0xDB, b); memset(bar + b, 0xB0, barw - b); bar[barw] = '\0';
            cell(cJSON_IsString(o) ? o->valuestring : "", labw - 1, lab, sizeof(lab));
            strcat(lab, " ");
            if(LL_NARROW)
               snprintf(line, sizeof(line), "|03%d |07%s|03%s|11%4d%%|08 %d", j + 1, lab, bar, pct, cnt);
            else
               snprintf(line, sizeof(line), " |03[%d] |07%s|03%s |11%d%%|08 (%d)", j + 1, lab, bar, pct, cnt);
            fr_line(line);
            ++j;
         }
         fr_skip();
         if(mine >= 0)
         {
            fr_line(T("|08  You have already voted on this poll.", "|08  Du hast hier schon abgestimmt."));
            fr_any_key();
         }
         else
         {
            fr_prompt(T("|14  Vote #|08 (or Q to skip): |15", "|14  Stimme Nr.|08 (Q = \x81" "berspringen): |15"));
            k = num_or_key("Q", &num);
            if(k == '#' && num >= 1 && num <= nopt)
            {
               cJSON *vs = cJSON_GetObjectItemCaseSensitive(g_pl.state, "votes");
               char key[16];
               if(!cJSON_IsObject(vs)) { cJSON_DeleteItemFromObject(g_pl.state, "votes"); vs = cJSON_AddObjectToObject(g_pl.state, "votes"); }
               snprintf(key, sizeof(key), "%d", (int)(cJSON_GetArraySize(list) && p ? 0 : 0));
               {
                  int pi = 0; cJSON *x;
                  cJSON_ArrayForEach(x, list) { if(x == p) break; ++pi; }
                  snprintf(key, sizeof(key), "%d", pi);
               }
               cJSON_AddNumberToObject(vs, key, num - 1);
               pl_save();
               ll_pipe(T(" |10Vote recorded!", " |10Stimme gez\x84hlt!"));
               ll_pause_ms(1000);
            }
         }
      }
   }
}

/* ------------------------------------------------------------ one-liners */
typedef struct { const char *h, *t; time_t when; } Liner;

static int liner_cmp(const void *a, const void *b)
{
   const Liner *x = (const Liner *)a, *y = (const Liner *)b;
   return x->when > y->when ? -1 : x->when < y->when ? 1 : 0;
}

/* ECHO_7's ghost one-liners: 2-3 picked once per player (message-bridge.ts). */
static void ghost_liners(void)
{
   cJSON *npc, *gl = NULL, *gde = NULL;
   int n, picks[3], np = 0, i;
   const char *handle = "ECHO_7";
   if(cJSON_IsTrue(cJSON_GetObjectItem(g_pl.state, "ghostDone"))) return;
   cJSON_ArrayForEach(npc, cJSON_GetObjectItemCaseSensitive(g_npcs, "npcs"))
      if(!strcmp(data_str(npc, "tag", 0), "ghost_user"))
      {
         gl = cJSON_GetObjectItem(npc, "oneLiners");
         gde = cJSON_GetObjectItem(npc, "oneLinersDE");
         handle = data_str(npc, "handle", 0);
      }
   n = cJSON_GetArraySize(gl);
   srand((unsigned)time(NULL) ^ (unsigned)g_pl.created);
   while(n > 0 && np < 3 && np < n)
   {
      int r = rand() % n, dup = 0;
      for(i = 0; i < np; ++i) if(picks[i] == r) dup = 1;
      if(!dup) picks[np++] = r;
   }
   for(i = 0; i < np; ++i)
   {
      cJSON *o = cJSON_CreateObject(), *t = NULL;
      if(g_pl.de && gde) t = cJSON_GetArrayItem(gde, picks[i]);
      if(!cJSON_IsString(t)) t = cJSON_GetArrayItem(gl, picks[i]);
      cJSON_AddStringToObject(o, "handle", handle);
      cJSON_AddStringToObject(o, "text", cJSON_IsString(t) ? t->valuestring : "...");
      cJSON_AddNumberToObject(o, "time", (double)(time(NULL) - (time_t)(rand() % (30 * 86400))));
      cJSON_AddItemToArray(pl_arr("oneliners"), o);
   }
   cJSON_AddBoolToObject(g_pl.state, "ghostDone", 1);
   pl_save();
}

void bbs_oneliners(void)
{
   static const LLHotkey hk[] = { { "A", "Add" }, { "Q", "Back" } };
   static const LLHotkey hkde[] = { { "A", "Neu" }, { "Q", "Zur\x81" "ck" } };
   Liner l[80];
   int n = 0, i, k, idx = 0, show;
   cJSON *o;
   char line[300], h[40], t[200], in[80];
   ghost_liners();
   cJSON_ArrayForEach(o, seed("oneLiners"))
   {
      if(n >= 80) break;
      l[n].h = data_str(o, "handle", 0); l[n].t = data_str(o, "text", 0);
      l[n].when = seed_time((int)cJSON_GetNumberValue(cJSON_GetObjectItem(o, "daysAgo")), 500 + idx++);
      ++n;
   }
   cJSON_ArrayForEach(o, pl_arr("oneliners"))
   {
      if(n >= 80) break;
      l[n].h = data_str(o, "handle", 0); l[n].t = data_str(o, "text", 0);
      l[n].when = (time_t)cJSON_GetNumberValue(cJSON_GetObjectItem(o, "time"));
      ++n;
   }
   qsort(l, n, sizeof(Liner), liner_cmp);
   fr_refresh(game_bbs_name(), T("One-Liners", "Einzeiler"), g_pl.de ? hkde : hk, 2);
   fr_skip();
   fr_center(T("|11O N E - L I N E R S", "|11E I N Z E I L E R"));
   fr_skip();
   show = FR_BOTTOM - fr_row() - 2;
   if(show > 15) show = 15;
   for(i = 0; i < n && i < 15 && (LL_NARROW ? fr_row() < FR_BOTTOM - 2 : i < show); ++i)
   {
      if(LL_NARROW)
      {
         /* 40 columns: handle on its own line, the text wrapped under it */
         char full[200], *p;
         int w = FR_WIDTH - 2;
         cell(l[i].h, -1, h, sizeof(h));
         snprintf(line, sizeof(line), "|11%s", h);
         fr_line(line);
         cell(l[i].t, -1, full, sizeof(full));
         p = full;
         while(*p && fr_row() < FR_BOTTOM - 1)
         {
            int len = (int)strlen(p), cut = len;
            if(len > w)
            {
               cut = w;
               while(cut > 0 && p[cut] != ' ') --cut;
               if(cut == 0) cut = w;
            }
            snprintf(line, sizeof(line), "  |07%.*s", cut, p);
            fr_line(line);
            p += cut;
            while(*p == ' ') ++p;
         }
      }
      else
      {
         cell(l[i].h, 14, h, sizeof(h));
         cell(l[i].t, FR_WIDTH - 14, t, sizeof(t));
         snprintf(line, sizeof(line), "|11%s|07%s", h, t);
         fr_line(line);
      }
   }
   if(n == 0) fr_line(T("|08No one-liners yet. Be the first!", "|08Noch keine Einzeiler."));
   fr_set_row(FR_BOTTOM);
   fr_prompt(T("|08[|14A|08]dd  [|14Q|08]uit: ", "|08[|14A|08] neu  [|14Q|08]: "));
   k = fr_wait("AQ");
   if(k != 'A') return;
   fr_set_row(FR_BOTTOM);
   {
      char blank[210];
      int w = FR_WIDTH < 200 ? FR_WIDTH : 200;
      memset(blank, ' ', w); blank[w] = '\0';
      fr_prompt(blank);
   }
   fr_prompt(T("|11Your one-liner: |15", "|11Dein Einzeiler: |15"));
   if(ll_input(in, LL_NARROW ? 50 : 66, 65) > 0)
   {
      char u8[240];
      cJSON *x = cJSON_CreateObject();
      ll_cp437_to_utf8(in, u8, sizeof(u8));
      cJSON_AddStringToObject(x, "handle", g_pl.handle);
      cJSON_AddStringToObject(x, "text", u8);
      cJSON_AddNumberToObject(x, "time", (double)time(NULL));
      cJSON_AddItemToArray(pl_arr("oneliners"), x);
      note_interaction();
      pl_save();
   }
}

/* ----------------------------------------------------------- who's online */
void bbs_who(void)
{
   char line[300], h[40], t[32];
   fr_refresh(game_bbs_name(), T("Who's Online", "Wer ist online"), HK_BACK, 1);
   fr_skip();
   if(LL_NARROW)
      fr_line(T("|14Node  Handle", "|14Node  Handle"));
   else
      fr_line(T("|14Node  Handle              Activity                 Connected",
                "|14Node  Handle              Aktivit\x84t                Verbunden"));
   rule();
   cell(g_pl.handle, LL_NARROW ? 20 : 19, h, sizeof(h));
   fmt_dt(g_session_start, t, sizeof(t));
   if(LL_NARROW)
      snprintf(line, sizeof(line), "|15%-6d|11%s", od_control.od_node, h);
   else
      snprintf(line, sizeof(line), "|15%-6d|11%s |07%-24s |08%s", od_control.od_node, h,
         T("Who's Online", "Wer ist online"), t);
   fr_line(line);
   fr_skip();
   fr_any_key();
}

/* ----------------------------------------------------------- user profile */
void bbs_profile(void)
{
   char line[300], v[120], d[32];
   const char *labels[10];
   char values[10][120];
   int i;
   fr_refresh(game_bbs_name(), T("User Profile", "Benutzerprofil"), HK_BACK, 1);
   fr_skip();
   fr_center(T("|11U S E R   P R O F I L E", "|11B E N U T Z E R P R O F I L"));
   fr_skip();
   labels[0] = T("Handle", "Handle");             cell(g_pl.handle, -1, values[0], 120);
   labels[1] = T("Real Name", "Name");            snprintf(values[1], 120, "%s", od_control.user_name[0] ? od_control.user_name : T("(not set)", "(nicht gesetzt)"));
   labels[2] = T("Location", "Ort");              snprintf(values[2], 120, "%s", od_control.user_location[0] ? od_control.user_location : T("(not set)", "(nicht gesetzt)"));
   labels[3] = T("Affiliation", "Gruppe");        snprintf(values[3], 120, "%s", T("(not set)", "(nicht gesetzt)"));
   labels[4] = T("Access Level", "Zugriffsstufe"); snprintf(values[4], 120, "20");
   labels[5] = T("Total Calls", "Anrufe");        snprintf(values[5], 120, "%d", g_pl.logins);
   labels[6] = T("Total Posts", "Beitr\x84ge");   snprintf(values[6], 120, "%d", pl_int("posts_count", 0));
   fmt_dt((time_t)g_pl.created, d, sizeof(d));
   labels[7] = T("First Login", "Erster Login");  snprintf(values[7], 120, "%s", d);
   fmt_dt((time_t)(g_pl.last_login ? g_pl.last_login : g_pl.created), d, sizeof(d));
   labels[8] = T("Last Login", "Letzter Login");  snprintf(values[8], 120, "%s", d);
   fmt_dt((time_t)g_pl.created, d, sizeof(d));
   labels[9] = T("Member Since", "Mitglied seit"); snprintf(values[9], 120, "%s", d);
   for(i = 0; i < 10; ++i)
   {
      snprintf(v, sizeof(v), "%s:", labels[i]);
      snprintf(line, sizeof(line), "|11%-*s|15%s", LL_NARROW ? 15 : 18, v, values[i]);
      fr_line(line);
   }
   fr_any_key();
}

/* ----------------------------------------------------------- last callers */
typedef struct { const char *h, *loc; int node; time_t when; } Caller;

static int caller_cmp(const void *a, const void *b)
{
   const Caller *x = (const Caller *)a, *y = (const Caller *)b;
   return x->when > y->when ? -1 : x->when < y->when ? 1 : 0;
}

/* Called once per call: the player goes into their own last-callers list. */
void bbs_record_call(void)
{
   cJSON *c = cJSON_CreateObject(), *arr = pl_arr("calls");
   g_session_start = time(NULL);
   cJSON_AddNumberToObject(c, "time", (double)g_session_start);
   cJSON_AddNumberToObject(c, "node", od_control.od_node);
   cJSON_AddItemToArray(arr, c);
   while(cJSON_GetArraySize(arr) > 20) cJSON_DeleteItemFromArray(arr, 0);
   pl_save();
}

void bbs_last_callers(void)
{
   Caller c[60];
   int n = 0, i = 0, show;
   cJSON *o;
   char line[300], h[40], loc[60], t[32];
   cJSON_ArrayForEach(o, seed("lastCallers"))
   {
      if(n >= 60) break;
      c[n].h = data_str(o, "handle", 0); c[n].loc = data_str(o, "location", 0);
      c[n].node = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(o, "node"));
      c[n].when = seed_time((int)cJSON_GetNumberValue(cJSON_GetObjectItem(o, "daysAgo")), 900 + i++);
      ++n;
   }
   cJSON_ArrayForEach(o, pl_arr("calls"))
   {
      if(n >= 60) break;
      c[n].h = g_pl.handle; c[n].loc = od_control.user_location;
      c[n].node = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(o, "node"));
      c[n].when = (time_t)cJSON_GetNumberValue(cJSON_GetObjectItem(o, "time"));
      ++n;
   }
   qsort(c, n, sizeof(Caller), caller_cmp);
   fr_refresh(game_bbs_name(), T("Last Callers", "Letzte Anrufer"), HK_BACK, 1);
   fr_skip();
   if(LL_NARROW)
      fr_line(T("|14Handle       Node Login", "|14Handle       Node Login"));
   else
      fr_line(T("|14Handle            Location                    Node  Login Time",
                "|14Handle            Ort                         Node  Login"));
   rule();
   show = FR_BOTTOM - fr_row() - 1;
   if(show > 18) show = 18;
   for(i = 0; i < n && i < show; ++i)
   {
      fmt_dt(c[i].when, t, sizeof(t));
      if(LL_NARROW)
      {
         cell(c[i].h, 12, h, sizeof(h));
         strftime(t, sizeof(t), "%m/%d %H:%M", localtime(&c[i].when));
         snprintf(line, sizeof(line), "|11%s |08%-4d %s", h, c[i].node, t);
      }
      else
      {
         cell(c[i].h, 17, h, sizeof(h));
         cell(c[i].loc, 27, loc, sizeof(loc));
         snprintf(line, sizeof(line), "|11%s |07%s |08%-5d %s", h, loc, c[i].node, t);
      }
      fr_line(line);
   }
   fr_any_key();
}

/* ----------------------------------------------------------- system stats */
void bbs_system_stats(void)
{
   cJSON *g = cJSON_GetObjectItemCaseSensitive(g_config, "general");
   char line[300], v[120];
   int msgs_total = cJSON_GetArraySize(seed("messages")) + cJSON_GetArraySize(pl_arr("posts"));
   int users = cJSON_GetArraySize(seed("users")) + 1, maxn = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(g, "maxNodes"));
   int lw = LL_NARROW ? 16 : 20, i;
   const char *l1[3]; const char *v1[3];
   fr_refresh(game_bbs_name(), T("System Stats", "Systemstatistik"), HK_BACK, 1);
   fr_skip();
   fr_center("|11S Y S T E M   S T A T S");
   fr_skip();
   l1[0] = "BBS Name"; v1[0] = game_bbs_name();
   l1[1] = "SysOp";    v1[1] = data_str(g, "sysopName", 0);
   l1[2] = "Tagline";  v1[2] = data_str(g, "tagline", 0);
   for(i = 0; i < 3; ++i)
   {
      char c2[120], lab[40];
      cell(v1[i], -1, c2, sizeof(c2));
      snprintf(lab, sizeof(lab), "%s:", l1[i]);
      snprintf(line, sizeof(line), "|11%-*s|15%s", lw, lab, c2);
      fr_line(line);
   }
   fr_skip();
   load_areas();
   {
      const char *l2[5]; char v2[5][40];
      l2[0] = T("Total Users:", "Benutzer:");        snprintf(v2[0], 40, "%d", users);
      l2[1] = T("Total Messages:", "Nachrichten:");  snprintf(v2[1], 40, "%d", msgs_total);
      l2[2] = T("Message Areas:", "Bereiche:");      snprintf(v2[2], 40, "%d", nareas + 1);
      l2[3] = T("Total Calls:", "Anrufe:");          snprintf(v2[3], 40, "%d", g_pl.logins);
      l2[4] = T("Users Online:", "Online:");         snprintf(v2[4], 40, g_pl.de ? "1 von %d Nodes" : "1 of %d nodes", maxn > 0 ? maxn : 10);
      for(i = 0; i < 5; ++i)
      {
         snprintf(line, sizeof(line), "|11%-*s|15%s", lw, l2[i], v2[i]);
         fr_line(line);
      }
   }
   (void)v;
   fr_any_key();
}
