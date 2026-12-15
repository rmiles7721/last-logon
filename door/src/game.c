/* game.c - story beats, mail and the chat with the sysop (Phase 2).
 * Ported from src/game/screens.ts and game-layer.ts of the original.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ll.h"

static const LLHotkey HK_BACK[] = { { "Q", "Back" } };

const char *game_bbs_name(void)
{
   cJSON *g = g_config ? cJSON_GetObjectItemCaseSensitive(g_config, "general") : NULL;
   const char *n = data_str(g, "bbsName", 0);
   return *n ? n : "The Neon Underground";
}

/* ------------------------------------------------------------------ mail */
void mail_send(const char *from, const char *subject, const char *body)
{
   cJSON *m = cJSON_CreateObject();
   cJSON_AddStringToObject(m, "from", from);
   cJSON_AddStringToObject(m, "subject", subject);
   cJSON_AddStringToObject(m, "body", body);
   cJSON_AddNumberToObject(m, "time", (double)time(NULL));
   cJSON_AddBoolToObject(m, "read", 0);
   cJSON_AddItemToArray(pl_arr("mail"), m);
   fr_set_mail(1);
}

int mail_unread(void)
{
   cJSON *m;
   int n = 0;
   cJSON_ArrayForEach(m, pl_arr("mail"))
      if(!cJSON_IsTrue(cJSON_GetObjectItem(m, "read"))) ++n;
   return n;
}

static const char *killer(void) { return pl_str("killerAlias", "AXIOM"); }

/* Strip pipe codes, turn literal "\n" into new lines (the AI sometimes
 * writes them escaped). Result is UTF-8. */
static void clean_text(const char *in, char *out, size_t len, int keep_pipes)
{
   size_t o = 0;
   while(*in && o + 1 < len)
   {
      if(!keep_pipes && in[0] == '|' && in[1] >= '0' && in[1] <= '9' && in[2] >= '0' && in[2] <= '9') { in += 3; continue; }
      if(in[0] == '\\' && in[1] == 'n') { out[o++] = '\n'; in += 2; continue; }
      out[o++] = *in++;
   }
   out[o] = '\0';
}

/* Ask the sysop something; returns the reply (UTF-8, pipe codes) and
 * applies mood/trust/suspicion. Both sides go into the chat history. */
static void killer_answer(const char *player_utf8, char *reply, size_t len)
{
   cJSON *conv = pl_arr("convo"), *res, *it;
   /* answers are recognised in anything the caller writes (puzzle-recognizer.ts) */
   puzzle_listen(player_utf8, "chat", 0);
   ll_flush();                 /* show "Sent." / "is typing" before the wait */
   res = ai_killer_reply(player_utf8);
   od_clear_keybuffer();       /* keys pressed while waiting don't carry over */
   if(res && cJSON_IsString(cJSON_GetObjectItem(res, "puzzleSolved")))
   {
      cJSON *d = puzzle_def(cJSON_GetObjectItem(res, "puzzleSolved")->valuestring);
      if(d) puzzle_apply(data_str(d, "tag", 0), "chat");
   }
   if(res && cJSON_IsString(cJSON_GetObjectItem(res, "text")))
   {
      clean_text(cJSON_GetObjectItem(res, "text")->valuestring, reply, len, 1);
      it = cJSON_GetObjectItem(res, "mood");
      if(cJSON_IsString(it)) pl_set_str("killerMood", it->valuestring);
      it = cJSON_GetObjectItem(res, "trustDelta");
      if(cJSON_IsNumber(it))
      {
         int t = pl_int("killerTrust", 0) + it->valueint;
         pl_set_int("killerTrust", t < -100 ? -100 : t > 100 ? 100 : t);
      }
      it = cJSON_GetObjectItem(res, "suspicionDelta");
      if(cJSON_IsNumber(it))
      {
         int t = pl_int("suspicion", 0) + it->valueint;
         pl_set_int("suspicion", t < 0 ? 0 : t > 100 ? 100 : t);
      }
   }
   else
      snprintf(reply, len, "%s", ai_fallback_line());
   if(res) cJSON_Delete(res);
   {
      cJSON *u = cJSON_CreateObject(), *a = cJSON_CreateObject();
      cJSON_AddStringToObject(u, "role", "user"); cJSON_AddStringToObject(u, "text", player_utf8);
      cJSON_AddStringToObject(a, "role", "assistant"); cJSON_AddStringToObject(a, "text", reply);
      cJSON_AddItemToArray(conv, u);
      cJSON_AddItemToArray(conv, a);
      /* keep the save small: last 40 messages */
      while(cJSON_GetArraySize(conv) > 40) cJSON_DeleteItemFromArray(conv, 0);
   }
   ++g_pl.interactions;
   pl_save();
}

static void read_mail(cJSON *m, int num)
{
   static const LLHotkey hk[] = { { "R", "Reply" }, { "D", "Delete" }, { "Q", "Back" } };
   static const LLHotkey hkde[] = { { "R", "Antworten" }, { "D", "L\x94schen" }, { "Q", "Zur\x81" "ck" } };
   char line[400], tmp[200], body[6000];
   const char *from = data_str(m, "from", 0);
   int can_reply = strcmp(from, killer()) == 0;
   time_t t = (time_t)cJSON_GetNumberValue(cJSON_GetObjectItem(m, "time"));
   char when[40];
   int k;
   strftime(when, sizeof(when), "%Y-%m-%d %H:%M", localtime(&t));
   cJSON_ReplaceItemInObject(m, "read", cJSON_CreateTrue());
   fr_set_mail(mail_unread() > 0);
   /* without Reply the list starts at Delete */
   fr_refresh(game_bbs_name(), g_pl.de ? "Post" : "Mail", (g_pl.de ? hkde : hk) + (can_reply ? 0 : 1), can_reply ? 3 : 2);
   ll_utf8_to_cp437(from, tmp, sizeof(tmp));
   snprintf(line, sizeof(line), "|08#%d %s |15%s", num, g_pl.de ? "Von:" : "From:", tmp); fr_line(line);
   ll_utf8_to_cp437(data_str(m, "subject", 0), tmp, sizeof(tmp));
   snprintf(line, sizeof(line), "|08%s |11%s", g_pl.de ? "Betreff:" : "Subj:", tmp); fr_line(line);
   snprintf(line, sizeof(line), "|08%s |07%s", g_pl.de ? "Datum:" : "Date:", when); fr_line(line);
   {
      char rule[210]; int i, w = FR_WIDTH;
      strcpy(rule, "|08");
      for(i = 0; i < w && i < 200; ++i) rule[3 + i] = (char)0xC4;
      rule[3 + i] = '\0';
      fr_line(rule);
   }
   clean_text(data_str(m, "body", 0), body, sizeof(body), 1);
   fr_text_block(body);
   pl_save();
   fr_need(4);
   fr_skip();
   fr_prompt(g_pl.de ? "|11> " : "|11> ");
   k = fr_wait(can_reply ? "RDQ" : "DQ");
   if(k == 'D')
   {
      cJSON *box = pl_arr("mail"), *x;
      int i = 0;
      cJSON_ArrayForEach(x, box) { if(x == m) break; ++i; }
      cJSON_DeleteItemFromArray(box, i);
      pl_save();
      return;
   }
   if(k == 'R')
   {
      char in[240], u8[720], reply[2000], subj[200];
      fr_skip();
      fr_line(g_pl.de ? "|07Deine Antwort (Enter = senden):" : "|07Your reply (Enter = send):");
      fr_prompt("|10> |15");
      if(ll_input(in, LL_NARROW ? 160 : 230, FR_WIDTH - 2) == 0) return;
      ll_cp437_to_utf8(in, u8, sizeof(u8));
      fr_skip();
      fr_line(g_pl.de ? "|08Gesendet. |12AXIOM|08 liest..." : "|08Sent. |12AXIOM|08 is reading...");
      killer_answer(u8, reply, sizeof(reply));
      snprintf(subj, sizeof(subj), "Re: %s", data_str(m, "subject", 0));
      mail_send(killer(), subj, reply);
      pl_save();
      ll_pause_ms(700);
   }
}

/* list row k shows mail number n-k (newest first) */
static void render_mail(int k, char *line, size_t len, void *ctx)
{
   cJSON *box = pl_arr("mail");
   int n = cJSON_GetArraySize(box), i = n - 1 - k, unread;
   cJSON *m = cJSON_GetArrayItem(box, i);
   char tmp[120], fr[40];
   (void)ctx;
   unread = !cJSON_IsTrue(cJSON_GetObjectItem(m, "read"));
   ll_utf8_to_cp437(data_str(m, "subject", 0), tmp, sizeof(tmp));
   ll_utf8_to_cp437(data_str(m, "from", 0), fr, sizeof(fr));
   if(LL_NARROW)
   {
      char sj[60];
      snprintf(sj, sizeof(sj), "%.*s", FR_WIDTH - 19, tmp);
      snprintf(line, len, "%s%2d%s |15%-12.12s |07%s", unread ? "|14" : "|07", i + 1, unread ? "*" : " ", fr, sj);
   }
   else
      snprintf(line, len, "%s%3d %s |15%-16.16s |07%s", unread ? "|14" : "|07", i + 1,
         unread ? "*" : " ", fr, tmp);
}

void mail_screen(void)
{
   static const LLHotkey hk[] = { { "Up/Dn", "Select" }, { "Enter", "Read" }, { "Q", "Back" } };
   static const LLHotkey hkde[] = { { "Up/Dn", "W\x84hlen" }, { "Enter", "Lesen" }, { "Q", "Zur\x81" "ck" } };
   int sel = 0;
   for(;;)
   {
      cJSON *box = pl_arr("mail");
      int n = cJSON_GetArraySize(box), k, num = 0;
      fr_refresh(game_bbs_name(), g_pl.de ? "Post" : "Mail", g_pl.de ? hkde : hk, 3);
      if(n == 0)
      {
         fr_skip();
         fr_center(g_pl.de ? "|07Keine Post." : "|07No mail.");
         fr_any_key();
         return;
      }
      fr_line(LL_NARROW ? (g_pl.de ? "|08 #   Von          Betreff" : "|08 #   From         Subject")
         : (g_pl.de ? "|08  #   Von              Betreff" : "|08  #   From             Subject"));
      k = fr_lightbar(n, &sel, FR_BOTTOM - fr_row() - 1, render_mail, NULL,
         g_pl.de ? "|11Enter/Nr. = lesen, |14Q|11 = zur\x81" "ck|08: |15" : "|11Enter/# = read, |14Q|11 = back|08: |15",
         "Q", &num);
      if(k == '\r') num = n - sel;
      else if(k != '#') return;
      if(num < 1 || num > n) continue;
      sel = n - num;
      read_mail(cJSON_GetArrayItem(box, num - 1), num);
   }
}

/* ------------------------------------------------------------------ chat */
/* Wrap one chat message (UTF-8, pipe codes stripped) into lines. */
static int wrap_msg(const char *who, int whocol, const char *text, char lines[][240], int maxl)
{
   char buf[2400], cp[2400], *p, *nl;
   int n = 0, w = FR_WIDTH, first = 1;
   clean_text(text, buf, sizeof(buf), 0);
   ll_utf8_to_cp437(buf, cp, sizeof(cp));
   p = cp;
   while(p && n < maxl)
   {
      char seg[2400];
      nl = strchr(p, '\n');
      if(nl) { memcpy(seg, p, nl - p); seg[nl - p] = '\0'; p = nl + 1; }
      else { strcpy(seg, p); p = NULL; }
      {
         char *s = seg;
         do
         {
            int avail = first ? w - (int)strlen(who) - 2 : w - 2, len = (int)strlen(s);
            char part[240];
            if(avail < 10) avail = 10;
            if(len > avail)
            {
               int cut = avail;
               while(cut > 0 && s[cut] != ' ') --cut;
               if(cut == 0) cut = avail;
               memcpy(part, s, cut); part[cut] = '\0';
               s += cut; while(*s == ' ') ++s;
            }
            else { strcpy(part, s); s += len; }
            if(first) snprintf(lines[n], 240, "|%02d%s|08: |07%s", whocol, who, part);
            else snprintf(lines[n], 240, "  |07%s", part);
            first = 0;
            ++n;
         } while(*s && n < maxl);
      }
   }
   return n;
}

void chat_screen(void)
{
   static char lines[400][240];
   char who[48], in[240], u8[720], reply[2000];
   beats_run("enter_terminal");
   ll_utf8_to_cp437(g_pl.handle, who, sizeof(who));
   for(;;)
   {
      cJSON *conv = pl_arr("convo"), *m;
      int nl = 0, rows, start, i;
      static const LLHotkey hk[] = { { "Enter", "Send" }, { "Q", "Back" } };
      static const LLHotkey hkde[] = { { "Enter", "Senden" }, { "Q", "Zur\x81" "ck" } };
      cJSON_ArrayForEach(m, conv)
      {
         int me = strcmp(data_str(m, "role", 0), "user") == 0;
         nl += wrap_msg(me ? who : killer(), me ? 10 : 12, data_str(m, "text", 0), lines + nl, 400 - nl);
         if(nl >= 400) break;
      }
      fr_refresh(game_bbs_name(), "Chat", g_pl.de ? hkde : hk, 2);
      {
         char head[160];
         snprintf(head, sizeof(head), g_pl.de ? "|08Chat mit |12%s|08 - \"q\" zum Verlassen" : "|08Chat with |12%s|08 - type \"q\" to leave", killer());
         fr_line(head);
      }
      rows = FR_BOTTOM - fr_row() - 1;   /* leave the input line */
      start = nl > rows ? nl - rows : 0;
      for(i = start; i < nl; ++i) fr_line(lines[i]);
      fr_set_row(FR_BOTTOM);
      {
         char p[80];
         snprintf(p, sizeof(p), "|10%s|08: |15", who);
         fr_prompt(p);
      }
      if(ll_input(in, LL_NARROW ? 160 : 230, FR_WIDTH) == 0) return;
      if((in[0] == 'q' || in[0] == 'Q') && in[1] == '\0') return;
      ll_cp437_to_utf8(in, u8, sizeof(u8));
      ll_goto(FR_BOTTOM, FR_LEFT);
      {
         char t[120];
         snprintf(t, sizeof(t), "|08%s %s...%*s", killer(), g_pl.de ? "tippt" : "is typing", FR_WIDTH - 20, "");
         fr_prompt(t);
      }
      killer_answer(u8, reply, sizeof(reply));
   }
}

/* ----------------------------------------------------------------- beats */
static cJSON *chapter_obj(const char *tag)
{
   cJSON *ch = cJSON_GetObjectItemCaseSensitive(g_script, "chapters");
   return ch ? cJSON_GetObjectItemCaseSensitive(ch, tag) : NULL;
}

/* Does this beat's trigger fire now? action = player action or NULL. */
static int beat_fires(cJSON *b, const char *action)
{
   cJSON *t = cJSON_GetObjectItemCaseSensitive(b, "trigger");
   const char *type;
   if(cJSON_IsString(t)) return strcmp(t->valuestring, "auto") == 0;
   if(!cJSON_IsObject(t)) return 0;
   type = data_str(t, "type", 0);
   if(strcmp(type, "login_count") == 0)
      return g_pl.logins >= (int)cJSON_GetNumberValue(cJSON_GetObjectItem(t, "min"));
   if(strcmp(type, "interaction_count") == 0)
      return g_pl.interactions >= (int)cJSON_GetNumberValue(cJSON_GetObjectItem(t, "min"));
   if(strcmp(type, "clue_found") == 0)
      return pl_arr_has("clues", data_str(t, "clue", 0));
   if(strcmp(type, "puzzle_solved") == 0)
      return pl_arr_has("puzzles", data_str(t, "puzzle", 0));
   if(strcmp(type, "player_action") == 0)
      return action && strcmp(action, data_str(t, "action", 0)) == 0;
   if(strcmp(type, "area_visit") == 0)
   {
      char a[64];
      snprintf(a, sizeof(a), "visit:%s", data_str(t, "area", 0));
      return action && strcmp(action, a) == 0;
   }
   return 0;
}

static void beat_mail(const char *tag, const char *text)
{
   /* sender / subject as in screens.ts processBeat() */
   static const char *map[][4] = {
      { "strange_bulletin", "SYSTEM", "News Alert: Missing Persons Update", "Eilmeldung: Vermisste Personen" },
      { "killer_first_contact", "*", "I noticed you", "Du bist mir aufgefallen" },
      { "killer_escalation", "*", "We need to talk.", "Wir m\xC3\xBCssen reden." },
      { "npc_threatened", "D_COLE", "Something is wrong \xE2\x80\x94 be careful", "Etwas stimmt nicht \xE2\x80\x94 sei vorsichtig" },
      { "npc_in_danger", "SIGNAL_LOST", "I think someone is watching me", "Ich glaube, jemand beobachtet mich" },
      { "last_callers_pattern", "SYSTEM", "System Notice: Caller Log Archive", "Systemhinweis: Anruferprotokoll" },
      { "worried_user_contact", "SYSTEM", "Hey, can we talk?", "Hey, k\xC3\xB6nnen wir reden?" },
   };
   const char *from = "SYSTEM", *subj = tag;
   char body[6000];
   size_t i;
   for(i = 0; i < sizeof(map) / sizeof(map[0]); ++i)
      if(strcmp(map[i][0], tag) == 0)
      {
         from = strcmp(map[i][1], "*") == 0 ? killer() : map[i][1];
         subj = g_pl.de ? map[i][3] : map[i][2];
      }
   clean_text(text, body, sizeof(body), 0);
   mail_send(from, subj, body);
}

/* Run every beat of the current chapter whose trigger fires. */
void beats_run(const char *action)
{
   cJSON *ch = chapter_obj(g_pl.chapter), *b;
   int again = 1, pass = 0;
   if(!ch) return;
   while(again && pass++ < 4)       /* a beat's clue can trigger a later beat */
   {
   again = 0;
   cJSON_ArrayForEach(b, cJSON_GetObjectItemCaseSensitive(ch, "beats"))
   {
      const char *tag = data_str(b, "tag", 0), *txt;
      cJSON *u;
      if(pl_beat_done(tag) || !beat_fires(b, action)) continue;
      txt = data_str(b, "scriptedText", g_pl.de);
      if(!*txt && *data_str(b, "puzzle", 0) && !puzzle_solved(data_str(b, "puzzle", 0)))
      {
         /* A beat that brings a puzzle: the original leaves showing it to the
          * AI; here the puzzle arrives as mail so it can be found without AI. */
         static const char *pm[][4] = {
            { "cipher_01", "[DELETED USER]", "(no subject)", "(kein Betreff)" },
            { "riddle_01", "*", "Prove yourself", "Beweise dich" },
            { "decrypt_logs", "SYSTEM", "Encrypted system logs", "Verschl\xC3\xBCsselte Systemlogs" },
            { "trace_server", "SYSTEM", "Server trace", "Server-Trace" },
            { "assemble_evidence", "*", "Show me what you have", "Zeig mir, was du hast" },
            { "final_trace", "*", "One last step", "Ein letzter Schritt" },
         };
         const char *pt = data_str(b, "puzzle", 0), *from = "SYSTEM", *subj = pt;
         cJSON *d = puzzle_def(pt);
         size_t q;
         for(q = 0; q < sizeof(pm) / sizeof(pm[0]); ++q)
            if(!strcmp(pm[q][0], pt)) { from = strcmp(pm[q][1], "*") ? pm[q][1] : killer(); subj = g_pl.de ? pm[q][3] : pm[q][2]; }
         if(d)
         {
            char body[4000];
            snprintf(body, sizeof(body), "%s\n\n%s", data_str(d, "presentation", g_pl.de),
               g_pl.de ? "(Antwort: Journal \x2D R\xC3\xA4tsel, oder schreib sie AXIOM)" : "(Answer it from the Journal - Puzzles, or tell AXIOM)");
            mail_send(from, subj, body);
         }
      }
      if(*txt)
      {
         if(!strcmp(tag, "first_login") || !strcmp(tag, "confrontation") || !strcmp(tag, "resolution") || !strcmp(tag, "escape"))
         {
            /* effects as the story darkens: the welcome is just typed out;
             * the confrontation flashes and distorts; the escape glitches */
            fx_begin();
            if(!strcmp(tag, "confrontation")) { fx_flash(); fx_distort(); }
            else if(!strcmp(tag, "escape")) { fx_glitch(); fx_distort(); }
            else if(!strcmp(tag, "resolution")) fx_glitch();
            fr_refresh(game_bbs_name(), g_pl.de ? "Systemnachricht" : "System Message", HK_BACK, 0);
            fr_skip();
            fr_text_block_typed(txt, 18);
            fr_any_key();
         }
         else
            beat_mail(tag, txt);
      }
      if(*data_str(b, "clue", 0)) pl_arr_add("clues", data_str(b, "clue", 0));
      cJSON_ArrayForEach(u, cJSON_GetObjectItemCaseSensitive(b, "unlocks"))
         if(cJSON_IsString(u)) pl_unlock(u->valuestring);
      if(*data_str(b, "killerMood", 0)) pl_set_str("killerMood", data_str(b, "killerMood", 0));
      pl_mark_beat(tag);
      pl_save();
      again = 1;
   }
   }
}
