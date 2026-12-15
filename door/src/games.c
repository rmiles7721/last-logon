/* Last Logon - the Door Games menu and its five mini-games
 * (port of src/games/ (TypeScript): Matrix Rain, Number Station, Memory Sequence,
 * Hack the Firewall, Worm). Each game can hide a secret or a clue, and the
 * Matrix Rain, Number Station and Memory Sequence results feed the matching
 * puzzles (matrix_words, number_station, memory_glitch).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include "ll.h"

#define T(s_en, s_de) (g_pl.de ? (s_de) : (s_en))

/* content area inside the frame */
#define G_TOP    FR_TOP
#define G_LEFT   FR_LEFT
#define G_WIDTH  FR_WIDTH
#define G_BOTTOM (g_rows - 1)
#define G_HEIGHT (G_BOTTOM - G_TOP + 1)

static int ch_num(void)
{
   const char *c = g_pl.chapter;
   if(!strncmp(c, "chapter5", 8)) return 5;
   if(!strncmp(c, "chapter", 7) && isdigit((unsigned char)c[7])) return c[7] - '0';
   return 0;
}

static int rnd(int n) { return n > 0 ? rand() % n : 0; }

/* per-game saved state: g_pl.state.games.<tag> */
static cJSON *gstate(const char *tag)
{
   cJSON *g = cJSON_GetObjectItemCaseSensitive(g_pl.state, "games"), *s;
   if(!cJSON_IsObject(g)) { cJSON_DeleteItemFromObject(g_pl.state, "games"); g = cJSON_AddObjectToObject(g_pl.state, "games"); }
   s = cJSON_GetObjectItemCaseSensitive(g, tag);
   if(!cJSON_IsObject(s)) s = cJSON_AddObjectToObject(g, tag);
   return s;
}
static int gs_int(cJSON *s, const char *k) { cJSON *i = cJSON_GetObjectItem(s, k); return cJSON_IsNumber(i) ? i->valueint : 0; }
static void gs_set(cJSON *s, const char *k, int v)
{
   cJSON *i = cJSON_GetObjectItem(s, k);
   if(i) cJSON_SetNumberValue(i, v); else cJSON_AddNumberToObject(s, k, v);
}
static cJSON *gs_arr(cJSON *s, const char *k)
{
   cJSON *a = cJSON_GetObjectItem(s, k);
   if(!cJSON_IsArray(a)) { cJSON_DeleteItemFromObject(s, k); a = cJSON_AddArrayToObject(s, k); }
   return a;
}
static int arr_has(cJSON *a, const char *v)
{
   cJSON *i;
   cJSON_ArrayForEach(i, a) if(cJSON_IsString(i) && !strcmp(i->valuestring, v)) return 1;
   return 0;
}
static void arr_add(cJSON *a, const char *v) { if(!arr_has(a, v)) cJSON_AddItemToArray(a, cJSON_CreateString(v)); }

static void put(int r, int c, int fg, const char *s)
{
   ll_goto(r, c); ll_color(fg, 0); ll_str(s);
}
static void clear_row(int r)
{
   char b[210]; int w = G_WIDTH < 200 ? G_WIDTH : 200;
   memset(b, ' ', w); b[w] = 0;
   ll_goto(r, G_LEFT); ll_color(7, 0); ll_str(b);
}

/* word-wrapped text at the current frame row */
static void wrap_text_ind(const char *pipecol, const char *text, int indent)
{
   char line[220], word[120];
   const char *p = text;
   int w = G_WIDTH - 1 - indent, n = 0;
   line[0] = 0;
   while(*p)
   {
      int l = 0;
      while(*p == ' ') ++p;
      while(*p && *p != ' ' && l < (int)sizeof(word) - 1) word[l++] = *p++;
      word[l] = 0;
      if(!l) break;
      if(n && n + 1 + l > w)
      {
         char out[260]; snprintf(out, sizeof(out), "%s%*s%s", pipecol, indent, "", line);
         fr_line(out); n = 0; line[0] = 0;
      }
      if(n) { strcat(line, " "); ++n; }
      strncat(line, word, sizeof(line) - strlen(line) - 1); n += l;
   }
   if(n) { char out[260]; snprintf(out, sizeof(out), "%s%*s%s", pipecol, indent, "", line); fr_line(out); }
}

static void wrap_text(const char *pipecol, const char *text) { wrap_text_ind(pipecol, text, 1); }

/* clue / secret result, as processGameResult */
static void game_reward(const char *clue, const char *secret)
{
   if(clue && *clue && !pl_arr_has("clues", clue))
   {
      pl_arr_add("clues", clue);
      ll_log("game clue %s", clue);
   }
   (void)secret;
   pl_save();
   beats_run(NULL);
}

static void any_key_line(void)
{
   fr_skip();
   fr_line(T("|08 Press any key...", "|08 Taste dr\x81" "cken..."));
   ll_key();
}

/* ===================================================== 1. Matrix Rain */
static const char *MR_POOLS[6][8] = {
   { "AXIOM", "SYSTEM", "SIGNAL", "GHOST", "ECHO", "NODE", "SHADOW", "TRACE" },
   { "FRIDAY", "CIPHER", "NIGHTOWL", "VANISHED", "HIDDEN", "RIDDLE", "ROTATE", "THIRTEEN" },
   { "BASEMENT", "TERMINAL", "DCOLE", "INVESTIGATE", "MISSING", "ACCESS", "LOCKED", "BREACH" },
   { "DECRYPT", "LOGFILE", "SERVER", "TRACED", "EVIDENCE", "KILLER", "NETWORK", "ORIGIN" },
   { "CONFRONT", "CAUGHT", "ESCAPED", "TRUTH", "IDENTITY", "MOTIVE", "JUSTICE", "FINALE" },
   { "ENDGAME", "LEGACY", "AXIOM", "REMEMBER", "FOREVER", "RETURN", "SILENCE", "LOGON" },
};
static const char *MR_SECRET[6][2] = {
   { "A ghost user once typed: \"He watches from the admin panel. Always.\"",
     "Ein Geister-User schrieb einmal: \"Er beobachtet vom Admin-Panel aus. Immer.\"" },
   { "Decoded transmission: \"The ROT13 cipher was just the beginning.\"",
     "Entschl\x81sselte \x9A" "bertragung: \"Die ROT13-Chiffre war erst der Anfang.\"" },
   { "Former user SIGNAL_LOST left a note: \"Check the basement logs. The timestamps lie.\"",
     "Ex-User SIGNAL_LOST hinterlie\xE1 eine Notiz: \"Pr\x81" "f die Keller-Logs. Die Zeitstempel l\x81gen.\"" },
   { "Intercepted data fragment: \"Server origin masked by 3 proxy hops. Trace 10.13.37.x\"",
     "Abgefangenes Datenfragment: \"Server-Ursprung hinter 3 Proxys. Verfolge 10.13.37.x\"" },
   { "Final broadcast from ECHO_7: \"All evidence points to one admin. One alias. One AXIOM.\"",
     "Letzte Sendung von ECHO_7: \"Alle Beweise zeigen auf einen Admin. Ein Alias. AXIOM.\"" },
   { "System log recovered: \"Last logon recorded. No further entries. Connection terminated.\"",
     "Systemlog gerettet: \"Letzter Logon erfasst. Keine weiteren Eintr\x84ge. Verbindung beendet.\"" },
};
/* the matrix_words puzzle wants a name, a day and a place */
static const char *MR_PUZZLE_WORDS[] = { "AXIOM", "FRIDAY", "BASEMENT" };

typedef struct { int row, len, active; int speed, acc; } MRCol;

static void matrix_rain(void)
{
   static const char RAIN[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789@#$%&*+=<>?/|~";
   cJSON *st = gstate("matrix_rain"), *caught = gs_arr(st, "captured");
   int chapter = ch_num(), ch = chapter > 5 ? 5 : chapter;
   const char *pool[16]; int npool = 0, i;
   MRCol cols[200];
   int W = G_WIDTH, RH = G_HEIGHT - 3, STATUS = G_TOP + RH;
   char typed[24] = ""; int ntyped = 0;
   const char *hw = NULL; int hw_r = 0, hw_c = 0, hw_t = 0, next_word;
   int caps = 0, streak = 0, running = 1, reveal = 0;
   static const LLHotkey hk[] = { { "ESC", "Exit" } };

   for(i = 0; i < 8; ++i) if(!arr_has(caught, MR_POOLS[ch][i])) pool[npool++] = MR_POOLS[ch][i];
   if(chapter >= 1 && !puzzle_solved("matrix_words"))
      for(i = 0; i < 3; ++i)
      {
         int k, dup = 0;
         for(k = 0; k < npool; ++k) if(!strcmp(pool[k], MR_PUZZLE_WORDS[i])) dup = 1;
         if(!dup && !arr_has(caught, MR_PUZZLE_WORDS[i])) pool[npool++] = MR_PUZZLE_WORDS[i];
      }

   fr_refresh(T("Games", "Spiele"), "Matrix Rain", hk, 1);
   if(W > 200) W = 200;
   for(i = 0; i < W; ++i)
   {
      cols[i].active = rnd(3) == 0;
      cols[i].row = -rnd(RH);
      cols[i].len = 3 + rnd(RH / 2 > 1 ? RH / 2 : 2);
      cols[i].speed = 30 + rnd(70); cols[i].acc = 0;
   }
   next_word = 30 + rnd(30);
   ll_cursor(0);
   for(;;)
   {
      char status[200];
      int k;
      /* status */
      ll_goto(STATUS, G_LEFT); ll_color(2, 0);
      { char d[210]; memset(d, 0xC4, W); d[W] = 0; ll_str(d); }
      snprintf(status, sizeof(status), LL_NARROW ? "|03>|15%-12s |08Cap:|11%d |08Str:|14%d"
         : "|03 Type: |15%-20s |08 Captures: |11%d|08/%d  Streak: |14%d", typed, caps,
         LL_NARROW ? streak : cJSON_GetArraySize(caught), streak);
      clear_row(STATUS + 2); ll_goto(STATUS + 2, G_LEFT); ll_pipe(status);

      for(;;)
      {
         /* rain */
         for(i = 0; i < W; ++i)
         {
            MRCol *c = &cols[i];
            if(!c->active)
            {
               if(rnd(60) == 0) { c->active = 1; c->row = -rnd(RH / 2 + 1); c->len = 3 + rnd(RH / 2 > 1 ? RH / 2 : 2); c->speed = 30 + rnd(70); }
               continue;
            }
            c->acc += c->speed;
            if(c->acc < 100) continue;
            c->acc -= 100;
            c->row++;
            if(c->row - c->len > RH) { c->active = 0; continue; }
            if(c->row >= 0 && c->row < RH) { char s[2] = { RAIN[rnd(sizeof(RAIN) - 1)], 0 }; put(G_TOP + c->row, G_LEFT + i, 15, s); }
            if(c->row - 1 >= 0 && c->row - 1 < RH) { char s[2] = { RAIN[rnd(sizeof(RAIN) - 1)], 0 }; put(G_TOP + c->row - 1, G_LEFT + i, 10, s); }
            if(c->row - 2 >= 0 && c->row - 2 < RH) { char s[2] = { RAIN[rnd(sizeof(RAIN) - 1)], 0 }; put(G_TOP + c->row - 2, G_LEFT + i, 2, s); }
            if(c->row - c->len >= 0 && c->row - c->len < RH) put(G_TOP + c->row - c->len, G_LEFT + i, 7, " ");
         }
         /* hidden word */
         if(!hw && npool > 0 && --next_word <= 0)
         {
            hw = pool[rnd(npool)];
            hw_c = rnd(W - (int)strlen(hw) > 1 ? W - (int)strlen(hw) : 1);
            hw_r = 1 + rnd(RH - 2 > 1 ? RH - 2 : 1);
            hw_t = 40;                         /* ~4 seconds */
         }
         if(hw)
         {
            if(--hw_t > 0) put(G_TOP + hw_r, G_LEFT + hw_c, 14, hw);
            else
            {
               char b[40]; memset(b, ' ', strlen(hw)); b[strlen(hw)] = 0;
               put(G_TOP + hw_r, G_LEFT + hw_c, 7, b);
               hw = NULL; next_word = 50 + rnd(50);
            }
         }
         k = ll_key_wait(100);
         if(k) break;
      }
      if(k == LLK_ESC) break;
      if(k == LLK_ENTER)
      {
         if(ntyped && hw && !strcmp(typed, hw))
         {
            char msg[80];
            ++caps; ++streak;
            arr_add(caught, hw);
            gs_set(st, "total", gs_int(st, "total") + 1);
            if(streak > gs_int(st, "best")) gs_set(st, "best", streak);
            snprintf(msg, sizeof(msg), T("|10 CAPTURED: %s!", "|10 GEFANGEN: %s!"), hw);
            clear_row(STATUS + 1); ll_goto(STATUS + 1, G_LEFT); ll_pipe(msg);
            for(i = 0; i < npool; ++i) if(pool[i] == hw) { pool[i] = pool[--npool]; break; }
            { char b[40]; memset(b, ' ', strlen(hw)); b[strlen(hw)] = 0; put(G_TOP + hw_r, G_LEFT + hw_c, 7, b); }
            hw = NULL; next_word = 30 + rnd(30);
            if(caps >= 3 && !gs_int(st, "secret")) { gs_set(st, "secret", 1); reveal = 1; }
         }
         else if(ntyped)
         {
            char msg[80];
            streak = 0;
            snprintf(msg, sizeof(msg), T("|12 Wrong: \"%s\"", "|12 Falsch: \"%s\""), typed);
            clear_row(STATUS + 1); ll_goto(STATUS + 1, G_LEFT); ll_pipe(msg);
         }
         ntyped = 0; typed[0] = 0;
      }
      else if((k == 8 || k == 127) && ntyped) typed[--ntyped] = 0;
      else if(k >= 'A' && k <= 'Z' && ntyped < 12) { typed[ntyped++] = (char)k; typed[ntyped] = 0; }
      (void)running;
   }
   ll_cursor(1);

   /* captured words feed the matrix_words puzzle (a name, a day, a place) */
   {
      char all[400] = ""; cJSON *w;
      cJSON_ArrayForEach(w, caught) { strncat(all, w->valuestring, sizeof(all) - strlen(all) - 2); strcat(all, " "); }
      if(*all) puzzle_listen(all, "game", 0);
   }
   if(reveal)
   {
      fr_refresh(T("Games", "Spiele"), "Matrix Rain", NULL, 0);
      fr_skip();
      fr_line(T("|14 === SECRET TRANSMISSION INTERCEPTED ===", "|14 === GEHEIME \x9A" "BERTRAGUNG ABGEFANGEN ==="));
      fr_skip();
      wrap_text("|10", MR_SECRET[ch][g_pl.de]);
      game_reward(chapter >= 2 ? "matrix_rain_secret" : NULL, MR_SECRET[ch][0]);
      any_key_line();
   }
   pl_save();
}

/* ===================================================== 2. Number Station */
typedef struct { const char *nums; const char *answer; const char *clue; const char *hint[2]; const char *story[2]; } Broadcast;
static const Broadcast NS[5][3] = {
   { { "8 5 12 12 15|23 15 18 12 4", "HELLO WORLD", NULL, { "Each number is a letter: A=1, B=2, C=3...", "Jede Zahl ist ein Buchstabe: A=1, B=2, C=3..." },
       { "The station has been broadcasting since the BBS went online. Someone is listening.", "Der Sender sendet seit das BBS online ging. Jemand h\x94rt zu." } },
     { "7 8 15 19 20", "GHOST", NULL, { "A=1, B=2... 7=G, 8=H...", "A=1, B=2... 7=G, 8=H..." },
       { "ECHO_7 used to listen to this station every night. Then one day, the broadcasts changed.", "ECHO_7 h\x94rte diesen Sender jede Nacht. Dann \x84nderten sich die Sendungen." } },
     { NULL } },
   { { "13 9 19 19 9 14 7|21 19 5 18 19", "MISSING USERS", "news_disappearances", { "Two words. A=1, Z=26. The first word has 7 letters.", "Zwei W\x94rter (englisch). A=1, Z=26. Das erste hat 7 Buchstaben." },
       { "Three users went silent in the last month. Their accounts are still active. Someone is logging in as them.", "Drei User sind letzten Monat verstummt. Ihre Accounts sind noch aktiv. Jemand loggt sich als sie ein." } },
     { NULL } },
   { { "8 5 12 16|13 5", "HELP ME", "trapped_user", { "Two words. Someone is trapped.", "Zwei W\x94rter (englisch). Jemand ist gefangen." },
       { "A second voice cuts in under the numbers. Then silence. Someone is trapped in this system.", "Eine zweite Stimme unter den Zahlen. Dann Stille. Jemand ist in diesem System gefangen." } },
     { "2 1 19 5 13 5 14 20|12 15 7 19", "BASEMENT LOGS", "hidden_system_access", { "Two words. These are hidden deep in the system.", "Zwei W\x94rter (englisch). Tief im System versteckt." },
       { "The admin keeps a second set of logs. Below the official system log, there is another layer.", "Der Admin f\x81hrt ein zweites Log. Unter dem offiziellen Systemlog gibt es eine weitere Ebene." } },
     { NULL } },
   { { "20 18 1 3 5|19 5 18 22 5 18", "TRACE SERVER", "server_location", { "Two words. This is what investigators need to do.", "Zwei W\x94rter (englisch). Das m\x81ssen Ermittler tun." },
       { "The server bounces through three proxies. But the original IP leaked once in an old error log.", "Der Server l\x84uft \x81" "ber drei Proxys. Doch die echte IP tauchte einmal in einem alten Fehlerlog auf." } },
     { NULL } },
   { { "1 24 9 15 13|9 19|7 21 9 12 20 25", "AXIOM IS GUILTY", "killer_identity", { "Three words. The truth about the sysop.", "Drei W\x94rter (englisch). Die Wahrheit \x81" "ber den Sysop." },
       { "The evidence is overwhelming. Every trail leads back to one person. One alias. AXIOM.", "Die Beweise sind erdr\x81" "ckend. Jede Spur f\x81hrt zu einer Person. Ein Alias. AXIOM." } },
     { NULL } },
};

static void static_line(int r, int w)
{
   static const char ST[] = ".-~=+*^#@!?<>{}[]|/\\";
   char b[210]; int i;
   if(w > 200) w = 200;
   for(i = 0; i < w; ++i) b[i] = rnd(10) < 3 ? ' ' : ST[rnd(sizeof(ST) - 1)];
   b[w] = 0;
   put(r, G_LEFT + 1, 8, b);
}

static void number_station(void)
{
   cJSON *st = gstate("number_station"), *solved = gs_arr(st, "solved");
   const Broadcast *avail[12]; int na = 0, c, i, r, attempts = 0;
   int chapter = ch_num();
   const Broadcast *b;
   char line[200], ans[48];
   static const LLHotkey hk[] = { { "ESC", "Exit" } };

   for(c = 0; c <= (chapter > 4 ? 4 : chapter); ++c)
      for(i = 0; i < 3 && NS[c][i].nums; ++i)
         if(!arr_has(solved, NS[c][i].answer)) avail[na++] = &NS[c][i];
   fr_refresh(T("Games", "Spiele"), T("Number Station", "Zahlensender"), hk, 1);
   if(!na)
   {
      fr_skip();
      fr_line(T("|08 The station is silent.", "|08 Der Sender schweigt."));
      fr_line(T("|08 All broadcasts have been decoded.", "|08 Alle Sendungen sind entschl\x81sselt."));
      snprintf(line, sizeof(line), T("|10 Total decodes: |15%d", "|10 Entschl\x81sselt: |15%d"), gs_int(st, "solves"));
      fr_skip(); fr_line(line);
      any_key_line();
      return;
   }
   /* the puzzle broadcast first, if its puzzle is open */
   b = avail[rnd(na)];
   for(i = 0; i < na; ++i) if(!strcmp(avail[i]->answer, "HELP ME") && !puzzle_solved("number_station")) b = avail[i];

   r = G_TOP;
   put(r++, G_LEFT, 8, LL_NARROW ? " NUMBERS STATION 4625 kHz" : " NUMBERS STATION - FREQUENCY 4625 kHz");
   {
      char ts[40]; time_t now = time(NULL);
      strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", localtime(&now));
      snprintf(line, sizeof(line), "|08 Timestamp: |03%s", ts);
      ll_goto(r++, G_LEFT); ll_pipe(line);
   }
   ++r;
   ll_cursor(0);
   for(i = 0; i < 3; ++i) { static_line(r, G_WIDTH - 2); if(ll_key_wait(200) == LLK_ESC) { ll_cursor(1); return; } }
   clear_row(r);
   put(++r, G_LEFT, 14, " >>> BROADCAST BEGIN <<<");
   r += 2;
   {
      const char *p = b->nums;
      char num[200] = ""; int col = G_LEFT + 1, first_group = 1;
      while(*p)
      {
         if(*p == '|')
         {
            ++p; ++r;
            static_line(r, 30); ++r;
            if(ll_key_wait(800) == LLK_ESC) { ll_cursor(1); return; }
            col = G_LEFT + 1;
            continue;
         }
         if(*p == ' ') { ++p; continue; }
         {
            int n = 0, l;
            while(isdigit((unsigned char)*p)) n = n * 10 + (*p++ - '0');
            snprintf(num, sizeof(num), "%2d ", n);
            l = (int)strlen(num);
            if(col + l > G_LEFT + G_WIDTH) { ++r; col = G_LEFT + 1; }
            put(r, col, 11, num); col += l;
            if(ll_key_wait(450) == LLK_ESC) { ll_cursor(1); return; }
         }
         (void)first_group;
      }
   }
   r += 2;
   put(r, G_LEFT, 14, " >>> BROADCAST END <<<");
   r += 2;
   static_line(r, G_WIDTH - 2);
   r += 2;
   ll_cursor(1);

   while(attempts < 5)
   {
      if(r > G_BOTTOM - 3)
      {
         fr_refresh(T("Games", "Spiele"), T("Number Station", "Zahlensender"), hk, 1);
         r = G_TOP;
         snprintf(line, sizeof(line), "|08 %s", b->nums);
         for(i = 0; line[i]; ++i) if(line[i] == '|' && line[i+1] != '0') line[i] = '/';
         ll_goto(r, G_LEFT); ll_pipe(line);
         r += 2;
      }
      snprintf(line, sizeof(line), T("|03 Decode |08[%d left]|03: |15", "|03 L\x94sung |08[noch %d]|03: |15"), 5 - attempts);
      clear_row(r); ll_goto(r, G_LEFT); ll_pipe(line);
      ll_input(ans, 30, 30);
      if(!*ans) break;
      ++attempts;
      gs_set(st, "attempts", gs_int(st, "attempts") + 1);
      for(i = 0; ans[i]; ++i) ans[i] = (char)toupper((unsigned char)ans[i]);
      {
         /* collapse spaces */
         char a2[48]; int o = 0, sp = 1;
         for(i = 0; ans[i]; ++i)
         {
            if(ans[i] == ' ') { if(!sp) a2[o++] = ' '; sp = 1; continue; }
            a2[o++] = ans[i]; sp = 0;
         }
         while(o && a2[o-1] == ' ') --o;
         a2[o] = 0;
         strcpy(ans, a2);
      }
      if(!strcmp(ans, b->answer))
      {
         arr_add(solved, b->answer);
         gs_set(st, "solves", gs_int(st, "solves") + 1);
         fr_refresh(T("Games", "Spiele"), T("Number Station", "Zahlensender"), NULL, 0);
         fr_skip();
         fr_line(T("|10 === TRANSMISSION DECODED ===", "|10 === SENDUNG ENTSCHL\x9A" "SSELT ==="));
         fr_skip();
         snprintf(line, sizeof(line), "|15 %s", b->answer); fr_line(line);
         fr_skip();
         wrap_text("|10", b->story[g_pl.de]);
         {
            char low[48];
            for(i = 0; b->answer[i]; ++i) low[i] = (char)tolower((unsigned char)b->answer[i]);
            low[i] = 0;
            puzzle_listen(low, "game", 1);
         }
         game_reward(b->clue, b->story[0]);
         any_key_line();
         return;
      }
      put(r + 1, G_LEFT, 12, T(" Incorrect decode.", " Falsch entschl\x81sselt."));
      if(attempts >= 2)
      {
         snprintf(line, sizeof(line), "|08 Hint: |14%s", b->hint[g_pl.de]);
         ll_goto(r + 2, G_LEFT); ll_pipe(line);
      }
      r += 3;
   }
   pl_save();
}

/* ===================================================== 3. Memory Sequence */
typedef struct { int level; const char *text; const char *clue; } Glitch;
static const Glitch MG[5][3] = {
   { { 5, "ECHO_7 WAS HERE", NULL }, { 8, "THE SYSOP SEES ALL", NULL }, { 12, "CHECK /var/log/hidden", NULL } },
   { { 5, "NIGHTOWL KNOWS", NULL }, { 8, "ROT13: NKVBZ VF JNGPUVAT", NULL }, { 12, "DISAPPEARANCES: 3 USERS THIS MONTH", NULL } },
   { { 5, "D_COLE IS INVESTIGATING", "police_investigation" }, { 8, "ACCESS LEVEL 255 = GOD MODE", NULL }, { 12, "BASEMENT SERVER ROOM: 47.3812 N, 8.5417 E", NULL } },
   /* level 12 points at the terminal's /system/private notes (memory_glitch puzzle) */
   { { 5, "ENCRYPTED LOGS DECRYPTED", NULL }, { 8, "SERVER IP: 10.13.37.1 BEHIND 3 PROXIES", "server_location" }, { 12, "/system/private/notes.txt", NULL } },
   { { 5, "EVIDENCE ASSEMBLED", NULL }, { 8, "AXIOM = SYSOP = KILLER", NULL }, { 12, "FINAL FILE: /home/axiom/.secrets/manifest.txt", "killer_identity" } },
};
static const struct { int fg; char key; const char *name[2]; } ME[4] = {
   { 12, 'W', { "Red", "Rot" } }, { 10, 'A', { "Green", "Gr\x81n" } },
   { 9, 'S', { "Blue", "Blau" } }, { 14, 'D', { "Yellow", "Gelb" } },
};

static void mem_blocks(const int pr[4], const int pc[4], int active)
{
   int i;
   for(i = 0; i < 4; ++i)
   {
      char b[8];
      memset(b, i == active ? 0xDB : 0xB0, 5); b[5] = 0;
      put(pr[i], pc[i] - 2, i == active ? ME[i].fg : 8, b);
   }
}

static void memory_sequence(void)
{
   cJSON *st = gstate("memory_sequence"), *seen = gs_arr(st, "glitches");
   int chapter = ch_num(), gch = chapter > 4 ? 4 : chapter;
   int pr[4], pc[4], cr = G_TOP + 7, cc = G_LEFT + G_WIDTH / 2, off = LL_NARROW ? 9 : 12;
   int seq[64], n = 0, level = 1, over = 0, i, step;
   int row_status = G_TOP + 13, row_turn = G_TOP + 15, row_prog = G_TOP + 16;
   const char *got_secret = NULL, *got_clue = NULL;
   char line[220], secret[200] = "";
   static const LLHotkey hk[] = { { "W", "Red" }, { "A", "Green" }, { "S", "Blue" }, { "D", "Yellow" }, { "ESC", "Exit" } };
   static const LLHotkey hk_n[] = { { "WASD", "" }, { "ESC", "Exit" } };

   gs_set(st, "games", gs_int(st, "games") + 1);
   /* W A S D = up, left, down, right */
   pr[0] = cr - 3; pc[0] = cc;
   pr[1] = cr;     pc[1] = cc - off;
   pr[2] = cr + 3; pc[2] = cc;
   pr[3] = cr;     pc[3] = cc + off;

   fr_refresh(T("Games", "Spiele"), T("Memory Sequence", "Ged\x84" "chtnis"), LL_NARROW ? hk_n : hk, LL_NARROW ? 2 : 5);
   put(G_TOP, G_LEFT, 11, T(" MEMORY SEQUENCE", " GED\x8E" "CHTNIS-SEQUENZ"));
   put(G_TOP + 1, G_LEFT, 8, LL_NARROW ? T(" Watch, then repeat: W A S D", " Merken, dann nachmachen: W A S D")
      : T(" Watch the sequence, then repeat it with W A S D (or the arrow keys).",
          " Sieh dir die Folge an und wiederhole sie mit W A S D (oder Pfeiltasten)."));
   mem_blocks(pr, pc, -1);
   for(i = 0; i < 4; ++i) { char l[8]; snprintf(l, sizeof(l), "[%c]", ME[i].key); put(pr[i] + 1, pc[i] - 1, 8, l); }

   while(!over && n < 64)
   {
      const Glitch *g = NULL;
      snprintf(line, sizeof(line), T("|08 Level: |15%d  |08High score: |14%d", "|08 Level: |15%d  |08Rekord: |14%d"), level, gs_int(st, "high"));
      clear_row(row_status); ll_goto(row_status, G_LEFT); ll_pipe(line);
      seq[n++] = rnd(4);
      if(ll_key_wait(600) == LLK_ESC) break;
      for(i = 0; i < 3; ++i) if(MG[gch][i].level == level && !arr_has(seen, MG[gch][i].text)) g = &MG[gch][i];
      if(g)
      {
         /* glitch: the screen corrupts and shows the message for a moment */
         int t;
         ll_cursor(0);
         for(t = 0; t < 4; ++t) { static_line(G_TOP + 3 + rnd(8), G_WIDTH - 2); ll_key_wait(80); }
         clear_row(G_TOP + 12);
         snprintf(line, sizeof(line), "|12\xAF\xAF |15%s |12\xAE\xAE", g->text);
         ll_goto(G_TOP + 12, G_LEFT); ll_pipe(line);
         ll_key_wait(2500);
         clear_row(G_TOP + 12);
         /* redraw the board */
         for(t = G_TOP + 3; t <= G_TOP + 11; ++t) clear_row(t);
         mem_blocks(pr, pc, -1);
         for(i = 0; i < 4; ++i) { char l[8]; snprintf(l, sizeof(l), "[%c]", ME[i].key); put(pr[i] + 1, pc[i] - 1, 8, l); }
         arr_add(seen, g->text);
         if(g->clue) got_clue = g->clue;
         snprintf(secret, sizeof(secret), T("Memory glitch at level %d: \"%s\"", "Ged\x84" "chtnis-Glitch auf Level %d: \"%s\""), level, g->text);
         got_secret = secret;
         {
            char low[120];
            for(i = 0; g->text[i] && i < 119; ++i) low[i] = (char)tolower((unsigned char)g->text[i]);
            low[i] = 0;
            puzzle_listen(low, "game", 0);
         }
      }
      ll_cursor(0);
      for(i = 0; i < n; ++i)
      {
         int d = 600 - level * 30; if(d < 200) d = 200;
         mem_blocks(pr, pc, seq[i]); ll_key_wait(d);
         mem_blocks(pr, pc, -1); ll_key_wait(150);
      }
      snprintf(line, sizeof(line), T("|11 Your turn! |08(%d steps)", "|11 Du bist dran! |08(%d Schritte)"), n);
      clear_row(row_turn); ll_goto(row_turn, G_LEFT); ll_pipe(line);
      for(step = 0; step < n; ++step)
      {
         int k, pick = -1;
         char prog[220]; int o = 0, max = (G_WIDTH - 2) / 2;
         o += snprintf(prog + o, sizeof(prog) - o, " ");
         for(i = 0; i < n && i < max; ++i)
            o += snprintf(prog + o, sizeof(prog) - o, i < step ? "|10\xFE " : i == step ? "|15? " : "|08\xFE ");
         clear_row(row_prog); ll_goto(row_prog, G_LEFT); ll_pipe(prog);
         do {
            k = ll_key();
            if(k == LLK_ESC || k == 'Q') { over = 1; break; }
            if(k == 'W' || k == LLK_UP || k == 'R') pick = 0;
            else if(k == 'A' || k == LLK_LEFT || k == 'G') pick = 1;
            else if(k == 'S' || k == LLK_DOWN || k == 'B') pick = 2;
            else if(k == 'D' || k == LLK_RIGHT || k == 'Y') pick = 3;
         } while(pick < 0);
         if(over) break;
         mem_blocks(pr, pc, pick); ll_key_wait(180); mem_blocks(pr, pc, -1);
         if(pick != seq[step])
         {
            snprintf(line, sizeof(line), T("|12 Wrong! Expected [%c]", "|12 Falsch! Richtig war [%c]"), ME[seq[step]].key);
            clear_row(row_turn); ll_goto(row_turn, G_LEFT); ll_pipe(line);
            mem_blocks(pr, pc, seq[step]); ll_key_wait(600); mem_blocks(pr, pc, -1);
            over = 1;
            break;
         }
      }
      if(!over)
      {
         snprintf(line, sizeof(line), T("|10 Level %d complete!", "|10 Level %d geschafft!"), level);
         clear_row(row_turn); ll_goto(row_turn, G_LEFT); ll_pipe(line);
         ++level;
      }
   }
   ll_cursor(1);
   {
      int score = level - 1;
      if(score > gs_int(st, "high")) gs_set(st, "high", score);
      if(score >= 15 && !arr_has(seen, "LEVEL_15_SECRET"))
      {
         arr_add(seen, "LEVEL_15_SECRET");
         got_secret = T("Memory mastery achieved. Hidden file path revealed: /home/axiom/.secrets/manifest.txt",
                        "Ged\x84" "chtnis gemeistert. Versteckter Pfad: /home/axiom/.secrets/manifest.txt");
         if(!got_clue) got_clue = "hidden_file_path";
      }
      fr_refresh(T("Games", "Spiele"), T("Memory Sequence", "Ged\x84" "chtnis"), NULL, 0);
      fr_skip();
      fr_line(T("|11 MEMORY SEQUENCE - RESULTS", "|11 GED\x8E" "CHTNIS - ERGEBNIS"));
      fr_skip();
      snprintf(line, sizeof(line), T("|08 Level reached: |15%d", "|08 Erreicht:  |15%d"), score); fr_line(line);
      snprintf(line, sizeof(line), T("|08 High score:    |14%d", "|08 Rekord:    |14%d"), gs_int(st, "high")); fr_line(line);
      snprintf(line, sizeof(line), T("|08 Total games:   |07%d", "|08 Spiele:    |07%d"), gs_int(st, "games")); fr_line(line);
      snprintf(line, sizeof(line), T("|08 Glitches seen: |12%d", "|08 Glitches:  |12%d"), cJSON_GetArraySize(seen)); fr_line(line);
      if(got_secret)
      {
         fr_skip();
         fr_line(T("|14 >> GLITCH DATA CAPTURED <<", "|14 >> GLITCH-DATEN GESICHERT <<"));
         wrap_text("|10", got_secret);
      }
      game_reward(got_clue, got_secret);
      any_key_line();
   }
}

/* ===================================================== 4. Hack the Firewall */
static const char *FW_FRAG[5][10] = {
   { "THE", "SYSTEM", "IS", "NOT", "WHAT", "IT", "SEEMS", "WATCH", "THE", "LOGS" },
   { "USERS", "ARE", "VANISHING", "CHECK", "THE", "CALLER", "LOG", "FOR", "MISSING", "NAMES" },
   { "HIDDEN", "TERMINAL", "ACCESS", "BELOW", "THE", "MAIN", "SYSTEM", "REQUIRES", "LEVEL", "255" },
   { "SERVER", "ORIGIN", "TRACED", "TO", "LOCAL", "NETWORK", "PROXY", "CHAIN", "BROKEN", "FOUND" },
   { "ALL", "EVIDENCE", "POINTS", "TO", "AXIOM", "THE", "SYSOP", "IS", "THE", "KILLER" },
};
static const char *FW_MSG[5] = {
   "THE SYSTEM IS NOT WHAT IT SEEMS. WATCH THE LOGS.",
   "USERS ARE VANISHING. CHECK THE CALLER LOG FOR MISSING NAMES.",
   "HIDDEN TERMINAL ACCESS BELOW THE MAIN SYSTEM REQUIRES LEVEL 255.",
   "SERVER ORIGIN TRACED TO LOCAL NETWORK. PROXY CHAIN BROKEN. FOUND.",
   "ALL EVIDENCE POINTS TO AXIOM. THE SYSOP IS THE KILLER.",
};
static const char *FW_CLUE[5] = { NULL, "news_disappearances", "hidden_system_access", "server_location", "killer_identity" };

typedef struct { int row, col, speed, acc, enc, frag, fg, active; const char *glyph; } Packet;

static void firewall(void)
{
   static const char *PG[] = { "<>", "[]", "{}", "()", "<#>", "[*]", "{!}", "(@)" };
   static const int PC[] = { 11, 10, 9, 13, 14, 15 };
   cJSON *st = gstate("firewall"), *fr;
   int chapter = ch_num(), ck = chapter > 4 ? 4 : chapter;
   char key[4]; snprintf(key, sizeof(key), "c%d", ck);
   int W = G_WIDTH, PH = G_HEIGHT - 4, TARGET = W / 2, STATUS = G_TOP + PH + 1;
   Packet pk[64]; int np = 0, i, j;
   int score = 0, enc_caps = 0, missed = 0, MAXMISS = 15, tick = 0, spawn = 25, speedmul = 100;
   int nunique = 0; const char *uniq[10];
   char line[220];
   static const LLHotkey hk[] = { { "SPACE", "Capture" }, { "ESC", "Exit" } };

   fr = gs_arr(gstate("firewall_frags"), key);
   for(i = 0; i < 10; ++i)
   {
      int d = 0;
      for(j = 0; j < nunique; ++j) if(!strcmp(uniq[j], FW_FRAG[ck][i])) d = 1;
      if(!d) uniq[nunique++] = FW_FRAG[ck][i];
   }
   fr_refresh(T("Games", "Spiele"), T("Hack the Firewall", "Firewall hacken"), hk, 2);
   for(i = 0; i < PH; ++i) put(G_TOP + i, G_LEFT + TARGET - 1, 3, "|||");
   ll_cursor(0);
   for(;;)
   {
      int k, have = cJSON_GetArraySize(fr);
      ++tick;
      if(tick % 200 == 0) { speedmul += 10; if(spawn > 10) --spawn; }
      if(tick % spawn == 0 && np < 64)
      {
         Packet *p = &pk[np++];
         int frag = -1;
         if(rnd(4) == 0)
         {
            const char *left[10]; int nl = 0;
            for(i = 0; i < nunique; ++i) if(!arr_has(fr, uniq[i])) left[nl++] = uniq[i];
            if(nl) { const char *f = left[rnd(nl)]; for(i = 0; i < 10; ++i) if(!strcmp(FW_FRAG[ck][i], f)) { frag = i; break; } }
         }
         p->row = G_TOP + 1 + rnd(PH - 2 > 1 ? PH - 2 : 1);
         p->col = 0; p->acc = 0; p->active = 1;
         p->speed = (40 + rnd(60)) * speedmul / 100;
         p->enc = frag >= 0; p->frag = frag;
         p->glyph = p->enc ? "???" : PG[rnd(8)];
         p->fg = p->enc ? 12 : PC[rnd(6)];
      }
      for(i = 0; i < np; ++i)
      {
         Packet *p = &pk[i];
         int c, gl = (int)strlen(p->glyph);
         if(!p->active) continue;
         p->acc += p->speed;
         if(p->acc < 100) continue;
         p->acc -= 100;
         for(c = 0; c < gl; ++c)
         {
            int rc = p->col + c;
            if(rc < 0 || rc >= W) continue;
            put(p->row, G_LEFT + rc, 3, (rc >= TARGET - 1 && rc <= TARGET + 1) ? "|" : " ");
         }
         p->col++;
         if(p->col + gl < W) put(p->row, G_LEFT + p->col, p->fg, p->glyph);
         if(p->col >= W - gl) { p->active = 0; if(++missed >= MAXMISS) break; }
      }
      if(missed >= MAXMISS) break;
      for(i = j = 0; i < np; ++i) if(pk[i].active) pk[j++] = pk[i];
      np = j;
      if(tick % 5 == 1)
      {
         snprintf(line, sizeof(line), LL_NARROW ? "|08Sc:|15%d |08Dec:|14%d/%d |08Miss:|12%d/%d"
            : "|08 Score: |15%d  |08Decrypted: |14%d/%d  |08Missed: |12%d/%d",
            score, have, nunique, missed, MAXMISS);
         clear_row(STATUS); ll_goto(STATUS, G_LEFT); ll_pipe(line);
      }
      k = ll_key_wait(60);
      if(k == LLK_ESC || k == 'Q') break;
      if(k == ' ' || k == LLK_ENTER)
      {
         for(i = 0; i < np; ++i)
         {
            Packet *p = &pk[i];
            int end = p->col + (int)strlen(p->glyph);
            if(!p->active || !(p->col <= TARGET + 1 && end >= TARGET - 1)) continue;
            p->active = 0;
            score += p->enc ? 50 : 10;
            ll_goto(p->row, G_LEFT + (p->col > 0 ? p->col : 0)); ll_color(15, 2); ll_str(" HIT "); ll_color(7, 0);
            if(p->enc && p->frag >= 0 && !arr_has(fr, FW_FRAG[ck][p->frag]))
            {
               ++enc_caps;
               arr_add(fr, FW_FRAG[ck][p->frag]);
               snprintf(line, sizeof(line), T("|14 DECRYPTED: |15%s", "|14 ENTSCHL\x9A" "SSELT: |15%s"), FW_FRAG[ck][p->frag]);
               clear_row(STATUS + 1); ll_goto(STATUS + 1, G_LEFT); ll_pipe(line);
            }
            break;
         }
      }
      if(cJSON_GetArraySize(fr) >= nunique) break;
   }
   ll_cursor(1);
   gs_set(gstate("firewall"), "high", score > gs_int(st, "high") ? score : gs_int(st, "high"));
   fr_refresh(T("Games", "Spiele"), T("Hack the Firewall", "Firewall hacken"), NULL, 0);
   fr_skip();
   fr_line(T("|11 FIREWALL BREACH REPORT", "|11 FIREWALL-BERICHT"));
   fr_skip();
   snprintf(line, sizeof(line), T("|08 Score: |15%d   |08High: |14%d", "|08 Punkte: |15%d   |08Rekord: |14%d"), score, gs_int(st, "high")); fr_line(line);
   snprintf(line, sizeof(line), T("|08 Fragments: |14%d/%d", "|08 Fragmente: |14%d/%d"), cJSON_GetArraySize(fr), nunique); fr_line(line);
   if(cJSON_GetArraySize(fr) >= nunique)
   {
      char dk[16]; snprintf(dk, sizeof(dk), "done_c%d", ck);
      fr_skip();
      fr_line(T("|14 === MESSAGE ASSEMBLED ===", "|14 === NACHRICHT ZUSAMMENGESETZT ==="));
      wrap_text("|10", FW_MSG[ck]);
      if(!gs_int(st, dk)) { gs_set(st, dk, 1); game_reward(FW_CLUE[ck], FW_MSG[ck]); }
   }
   else if(enc_caps)
   {
      cJSON *w; char all[200] = "";
      fr_skip();
      fr_line(T("|08 Fragments so far:", "|08 Bisherige Fragmente:"));
      cJSON_ArrayForEach(w, fr) { strncat(all, w->valuestring, sizeof(all) - strlen(all) - 2); strcat(all, " "); }
      wrap_text("|07", all);
   }
   pl_save();
   any_key_line();
}

/* ===================================================== 5. Worm */
static const struct { const char *word; const char *story[2]; const char *clue; } WM[5][2] = {
   { { "AXIOM", { "The sysop goes by AXIOM. A strange name for someone running a BBS.", "Der Sysop nennt sich AXIOM. Ein seltsamer Name f\x81r einen BBS-Betreiber." }, NULL },
     { "GHOST", { "Ghost users linger in the system. Their accounts are active but nobody is home.", "Geister-User h\x84ngen im System. Ihre Accounts sind aktiv, aber niemand ist da." }, NULL } },
   { { "CIPHER", { "AXIOM loves ciphers. Everything is a puzzle to him. Even the disappearances.", "AXIOM liebt Chiffren. Alles ist ein R\x84tsel f\x81r ihn. Sogar das Verschwinden." }, NULL },
     { "FRIDAY", { "Disappearances always happen on Fridays. The last three users all logged off on a Friday night.", "Das Verschwinden passiert immer freitags. Die letzten drei User loggten sich an einem Freitagabend aus." }, NULL } },
   { { "ACCESS", { "Access level 255 opens everything. The admin can see all. Read all. Delete all.", "Level 255 \x94" "ffnet alles. Der Admin sieht alles. Liest alles. L\x94scht alles." }, "hidden_system_access" },
     { "DCOLE", { "D_COLE has been asking questions. An investigator masquerading as a regular user.", "D_COLE stellt Fragen. Ein Ermittler, getarnt als normaler User." }, NULL } },
   { { "SERVER", { "The server is local. Not in some data center. In a basement. In a house.", "Der Server ist lokal. Nicht in einem Rechenzentrum. In einem Keller. In einem Haus." }, "server_location" },
     { "TRACED", { "The proxy chain has been traced. Three hops, all leading back to the same subnet.", "Die Proxy-Kette ist verfolgt. Drei Hops, alle ins selbe Subnetz." }, NULL } },
   { { "KILLER", { "AXIOM is the killer. The evidence is undeniable. The question is: can you prove it?", "AXIOM ist der M\x94rder. Die Beweise sind eindeutig. Die Frage ist: Kannst du es beweisen?" }, "killer_identity" },
     { "TRUTH", { "The truth was hidden in plain sight. Every message, every log, every puzzle pointed here.", "Die Wahrheit lag offen da. Jede Nachricht, jedes Log, jedes R\x84tsel zeigte hierher." }, NULL } },
};

static void worm(void)
{
   cJSON *st = gstate("worm"), *done = gs_arr(st, "words");
   int chapter = ch_num(), ck = chapter > 4 ? 4 : chapter, pick;
   const char *word;
   int FT = G_TOP + 1, FL = G_LEFT, FW = G_WIDTH, FH = G_HEIGHT - 2;
   int bx[400], by[400], blen = 3, dir = 3, ndir = 3, i, li = 0, fx, fy, score = 0, over = 0, won = 0;
   int delay = LL_NARROW ? 220 : 160;
   char line[220], got[16] = "";
   static const LLHotkey hk[] = { { "Arrows/WASD", "Move" }, { "ESC", "Exit" } };
   static const LLHotkey hk_n[] = { { "WASD", "Move" }, { "ESC", "Exit" } };

   gs_set(st, "games", gs_int(st, "games") + 1);
   pick = (!arr_has(done, WM[ck][0].word) && (arr_has(done, WM[ck][1].word) || rnd(2) == 0)) ? 0 : 1;
   if(arr_has(done, WM[ck][pick].word) && !arr_has(done, WM[ck][!pick].word)) pick = !pick;
   word = WM[ck][pick].word;

   fr_refresh(T("Games", "Spiele"), "Worm", LL_NARROW ? hk_n : hk, 2);
   /* walls */
   {
      char top[210]; int w = FW < 200 ? FW : 200;
      memset(top, 0xC4, w); top[w] = 0; top[0] = (char)0xDA; top[w-1] = (char)0xBF;
      put(FT, FL, 3, top);
      top[0] = (char)0xC0; top[w-1] = (char)0xD9;
      put(FT + FH - 1, FL, 3, top);
      for(i = 1; i < FH - 1; ++i) { put(FT + i, FL, 3, "\xB3"); put(FT + i, FL + w - 1, 3, "\xB3"); }
      FW = w;
   }
   for(i = 0; i < blen; ++i) { bx[i] = FW / 2 - i; by[i] = FH / 2; }
#define PLACE_FOOD() do { int ok; do { ok = 1; fx = 1 + rnd(FW - 2); fy = 1 + rnd(FH - 2); \
      for(i = 0; i < blen; ++i) if(bx[i] == fx && by[i] == fy) ok = 0; } while(!ok); \
      { char s[2] = { word[li], 0 }; put(FT + fy, FL + fx, 14, s); } } while(0)
   PLACE_FOOD();
   for(i = 0; i < blen; ++i) put(FT + by[i], FL + bx[i], i ? 2 : 10, i ? "o" : "@");
   ll_cursor(0);
   while(!over)
   {
      int k = ll_key_wait(delay), nx, ny, ate;
      snprintf(line, sizeof(line), LL_NARROW ? "|08Spell:|14%s |08Got:|15%s |08Pts:|11%d"
         : "|08 Spell: |14%s   |08Collected: |15%-10s |08Score: |11%d", word, got, score);
      clear_row(G_TOP); ll_goto(G_TOP, G_LEFT); ll_pipe(line);
      if(k == LLK_ESC || k == 'Q') break;
      if((k == LLK_UP || k == 'W' || k == '8') && dir != 1) ndir = 0;
      else if((k == LLK_DOWN || k == 'S' || k == '2') && dir != 0) ndir = 1;
      else if((k == LLK_LEFT || k == 'A' || k == '4') && dir != 3) ndir = 2;
      else if((k == LLK_RIGHT || k == 'D' || k == '6') && dir != 2) ndir = 3;
      dir = ndir;
      nx = bx[0] + (dir == 3) - (dir == 2);
      ny = by[0] + (dir == 1) - (dir == 0);
      if(nx <= 0 || nx >= FW - 1 || ny <= 0 || ny >= FH - 1) { put(FT + ny, FL + nx, 12, "X"); over = 1; break; }
      for(i = 0; i < blen - 1; ++i) if(bx[i] == nx && by[i] == ny) over = 1;
      if(over) { put(FT + ny, FL + nx, 12, "X"); break; }
      ate = (nx == fx && ny == fy);
      if(!ate) put(FT + by[blen-1], FL + bx[blen-1], 7, " ");
      else if(blen < 399) ++blen;
      for(i = blen - 1; i > 0; --i) { bx[i] = bx[i-1]; by[i] = by[i-1]; }
      bx[0] = nx; by[0] = ny;
      put(FT + by[1], FL + bx[1], 2, "o");
      put(FT + ny, FL + nx, 10, "@");
      if(ate)
      {
         size_t gl = strlen(got);
         got[gl] = word[li]; got[gl+1] = 0;
         score += 10;
         ++li;
         if(!word[li]) { won = 1; break; }
         if(delay > 90) delay -= 5;
         PLACE_FOOD();
      }
   }
#undef PLACE_FOOD
   ll_cursor(1);
   if(score > gs_int(st, "high")) gs_set(st, "high", score);
   ll_key_wait(600);
   fr_refresh(T("Games", "Spiele"), "Worm", NULL, 0);
   fr_skip();
   if(won)
   {
      fr_line(T("|10 === WORD COMPLETE ===", "|10 === WORT VOLLST\x8E" "NDIG ==="));
      snprintf(line, sizeof(line), "|15 %s", word); fr_line(line);
      fr_skip();
      wrap_text("|10", WM[ck][pick].story[g_pl.de]);
      if(!arr_has(done, word)) { arr_add(done, word); game_reward(WM[ck][pick].clue, WM[ck][pick].story[0]); }
   }
   else
   {
      fr_line(T("|12 GAME OVER", "|12 SPIEL VORBEI"));
      snprintf(line, sizeof(line), T("|08 Collected: |15%s|08 of |14%s", "|08 Gesammelt: |15%s|08 von |14%s"), *got ? got : "-", word);
      fr_line(line);
   }
   snprintf(line, sizeof(line), T("|08 Score: |11%d   |08High: |14%d", "|08 Punkte: |11%d   |08Rekord: |14%d"), score, gs_int(st, "high"));
   fr_skip(); fr_line(line);
   pl_save();
   any_key_line();
}

/* ===================================================== menu */
static const struct { char key; const char *name; const char *desc[2]; int min; void (*run)(void); } GAMES[] = {
   { '1', "Matrix Rain", { "Watch the rain. Spot the words.", "Beobachte den Regen. Finde die W\x94rter." }, 0, matrix_rain },
   { '2', "Number Station", { "Decode the broadcasts. A=1, B=2...", "Entschl\x81ssle die Sendungen. A=1, B=2..." }, 1, number_station },
   { '3', "Memory Sequence", { "Simon says... the glitches say more.", "Simon sagt... die Glitches sagen mehr." }, 2, memory_sequence },
   { '4', "Hack the Firewall", { "Capture packets. Decrypt the message.", "Fange Pakete. Entschl\x81ssle die Nachricht." }, 2, firewall },
   { '5', "Worm", { "Eat letters, spell secrets.", "Friss Buchstaben, buchstabiere Geheimnisse." }, 3, worm },
};
#define NGAMES (int)(sizeof(GAMES) / sizeof(GAMES[0]))

void games_menu(void)
{
   srand((unsigned)time(NULL) ^ (unsigned)ll_ms());
   for(;;)
   {
      int chapter = ch_num(), i, k;
      char keys[NGAMES + 2] = "", line[220];
      int nk = 0;
      static const LLHotkey hk[] = { { "Q", "Back" } };
      fr_refresh(game_bbs_name(), T("Games", "Spiele"), hk, 1);
      fr_skip();
      fr_center(T("|11D O O R   G A M E S", "|11T \x9A R - S P I E L E"));
      fr_skip();
      fr_center(LL_NARROW ? T("|08Each game hides secrets.", "|08Jedes Spiel hat Geheimnisse.") : T("|08Each game hides secrets. Play carefully.", "|08Jedes Spiel verbirgt Geheimnisse."));
      fr_skip();
      for(i = 0; i < NGAMES; ++i)
      {
         if(chapter < GAMES[i].min) continue;
         keys[nk++] = GAMES[i].key;
         if(LL_NARROW)
         {
            snprintf(line, sizeof(line), " |03[|15%c|03] |10%s", GAMES[i].key, GAMES[i].name); fr_line(line);
            wrap_text_ind("|08", GAMES[i].desc[g_pl.de], 5);
         }
         else
         {
            snprintf(line, sizeof(line), " |03[|15%c|03] |10%-20s|08%s", GAMES[i].key, GAMES[i].name, GAMES[i].desc[g_pl.de]);
            fr_line(line);
         }
      }
      if(nk < NGAMES)
      {
         fr_skip();
         fr_line(T("|08 --- LOCKED ---", "|08 --- GESPERRT ---"));
         for(i = 0; i < NGAMES; ++i)
         {
            if(chapter >= GAMES[i].min) continue;
            if(LL_NARROW) snprintf(line, sizeof(line), "|08 [%c] %s", GAMES[i].key, GAMES[i].name);
            else snprintf(line, sizeof(line), "|08 [%c] %-20s%s", GAMES[i].key, GAMES[i].name, T("(Requires further progression)", "(Erst sp\x84ter verf\x81gbar)"));
            fr_line(line);
         }
      }
      keys[nk++] = 'Q'; keys[nk] = 0;
      fr_set_row(FR_BOTTOM);
      fr_prompt(T("|11Select game|08: ", "|11Spiel w\x84hlen|08: "));
      k = fr_wait(keys);
      if(k == 'Q') return;
      for(i = 0; i < NGAMES; ++i)
         if(GAMES[i].key == k)
         {
            char act[64];
            ll_log("game %s", GAMES[i].name);
            GAMES[i].run();
            snprintf(act, sizeof(act), "game:%c", k);
            (void)act;
            break;
         }
   }
}
