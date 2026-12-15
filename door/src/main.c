/* main.c - Last Logon, OpenDoors door edition (Phase 1 skeleton).
 *
 * Usage:  lastlogon -D <drop file> [-COLS 40|80|132[xROWS]] [-ROWS n]     (DOOR32.SYS, DOOR.SYS, DORINFOx.DEF,
 *                                       CHAIN.TXT, EXITINFO.BBS, CALLINFO.BBS,
 *                                       SFDOORS.DAT, TRIBBS.SYS, PCBOARD.SYS,
 *                                       DOORDROP.INI, ...)
 *         DOORDROP_INI=<path> lastlogon (DOORDROP.INI named by the host)
 *         BBSDEV_DRP=<path> lastlogon   (BBSDEV.DRP)
 *         lastlogon -L                  (local play)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ll.h"
#ifdef ODPLAT_WIN32
#include <direct.h>
#define MKDIR(d) _mkdir(d)
#else
#include <sys/stat.h>
#define MKDIR(d) mkdir(d, 0775)
#endif

#ifdef ODPLAT_WIN32
#define SEP "\\"
#else
#define SEP "/"
#endif

static const LLHotkey HK_ANY[] = { { "Q", "Back" } };

/* ---------------------------------------------------------------- menus */
typedef struct { const char *key; const char *label; const char *labelDe; const char *feature; } MenuItem;
static const MenuItem MENU[] = {
   { "E", "Mail", "Post", NULL },
   { "M", "Messages", "Nachrichten", "messages" },
   { "O", "One-Liners", "Einzeiler", "oneliners" },
   { "W", "Who's Online", "Wer ist online", "whoIsOnline" },
   { "U", "User Profile", "Benutzerprofil", "userProfile" },
   { "L", "Last Callers", "Letzte Anrufer", "lastCallers" },
   { "B", "Bulletins", "Bulletins", "bulletins" },
   { "V", "Voting", "Abstimmung", "bulletins" },
   { "D", "Games", "Spiele", "doorGames" },
   { "C", "Chat", "Chat", "terminal" },
   { "T", "Terminal", "Terminal", "hiddenTerminal" },
   { "J", "Journal", "Tagebuch", NULL },
   { "S", "Stats", "Statistik", NULL },
};
#define NMENU (int)(sizeof(MENU) / sizeof(MENU[0]))

static const char *bbs_name(void)
{
   return game_bbs_name();
}
static const char *tagline(void)
{
   cJSON *g = g_config ? cJSON_GetObjectItemCaseSensitive(g_config, "general") : NULL;
   const char *n = data_str(g, "tagline", 0);
   return *n ? n : "Where the 90s never ended";
}

/* ------------------------------------------------------------ story beats */
static cJSON *chapter_obj(const char *tag)
{
   cJSON *ch = cJSON_GetObjectItemCaseSensitive(g_script, "chapters");
   return ch ? cJSON_GetObjectItemCaseSensitive(ch, tag) : NULL;
}

/* In-character mail when a chapter opens (screens.ts showChapterTransition). */
static void chapter_mail(void)
{
   static const char *m[][3] = {
      { "chapter1", "Your access has been updated",
        "I've noticed you spending time on the board.\n\nI like that. Most people just pass through.\n\n"
        "I've opened up a few more areas for you. Bulletins, caller logs.\n"
        "Take a look around. There's more here than meets the eye.\n\n\xE2\x80\x94 The SysOp" },
      { "chapter2", "I've expanded your privileges",
        "You've been paying attention. Good.\n\nMost users never look past the surface. You're different.\n\n"
        "I've given you access to some... additional tools.\nTerminal access. The file system. Some games.\n\n"
        "Use them wisely. Or don't. I'll be watching either way.\n\n\xE2\x80\x94 AXIOM" },
      { "chapter3", "You've earned deeper access",
        "You're getting closer to something.\n\nI can tell by the way you navigate. The files you read.\n"
        "The questions you ask.\n\nFull access. Everything is open to you now.\n"
        "But be careful what you dig up. Some things are buried for a reason.\n\n\xE2\x80\x94 AXIOM" },
      { "chapter4", "Full system access granted",
        "No more walls. No more locked doors.\n\nYou have everything you need now.\n"
        "The question is: what will you do with it?\n\n\xE2\x80\x94 AXIOM" },
   };
   size_t i;
   for(i = 0; i < sizeof(m) / sizeof(m[0]); ++i)
      if(strcmp(m[i][0], g_pl.chapter) == 0)
      {
         char *ai = NULL;
         /* German players: let the sysop write it in German when the AI is on */
         if(g_pl.de) ai = ai_killer_message("Kapitelwechsel: der Spieler hat neue Bereiche freigeschaltet");
         mail_send(pl_str("killerAlias", "AXIOM"), m[i][1], ai ? ai : m[i][2]);
         free(ai);
         pl_save();
      }
}

/* Advance a chapter when its required beats are done and enough logins. */
static void check_progression(void)
{
   cJSON *ch = chapter_obj(g_pl.chapter), *prog, *req, *r, *next, *f;
   const char *to;
   int ok = 1;
   if(!ch) return;
   prog = cJSON_GetObjectItemCaseSensitive(ch, "progression");
   if(!prog) return;
   to = data_str(prog, "advanceTo", 0);
   if(!*to) return;
   req = cJSON_GetObjectItemCaseSensitive(prog, "requires");
   cJSON_ArrayForEach(r, req) if(cJSON_IsString(r) && !pl_beat_done(r->valuestring)) ok = 0;
   r = cJSON_GetObjectItemCaseSensitive(prog, "minLogins");
   /* engagement = logins or completed beats, whichever is higher (game-layer.ts) */
   if(cJSON_IsNumber(r) && (g_pl.logins > cJSON_GetArraySize(g_pl.beats) ? g_pl.logins : cJSON_GetArraySize(g_pl.beats)) < r->valueint) ok = 0;
   if(!ok) return;
   /* branching ending: the killer escapes unless suspicion reached 60 */
   if(*data_str(prog, "alternateAdvanceTo", 0) && !strcmp(data_str(prog, "alternateCondition", 0), "timeout_or_wrong")
      && pl_int("suspicion", 0) < 60)
      to = data_str(prog, "alternateAdvanceTo", 0);
   ll_log("chapter %s -> %s", g_pl.chapter, to);
   if(!strcmp(to, "complete"))
   {
      strncpy(g_pl.chapter, "complete", sizeof(g_pl.chapter) - 1);
      pl_save();
      fx_begin(); fx_distort();
      fr_refresh(bbs_name(), "...", HK_ANY, 0);
      fr_skip(); fr_skip(); fr_skip();
      { int r = fr_row(); ll_goto(r, FR_LEFT + (FR_WIDTH - 13) / 2); fx_creepy("T H E   E N D", 12); fr_set_row(r + 1); }
      fr_skip();
      fr_center(g_pl.de ? "|07Die Geschichte der Neon Underground ist erz\x84hlt." : "|07The story of The Neon Underground has been told.");
      fr_center(g_pl.de ? "|08Danke f\x81r's Spielen." : "|08Thanks for playing.");
      fr_any_key();
      return;
   }
   next = chapter_obj(to);
   if(!next) return;
   strncpy(g_pl.chapter, to, sizeof(g_pl.chapter) - 1);
   f = cJSON_GetObjectItemCaseSensitive(next, "features");
   cJSON_ArrayForEach(r, f) if(cJSON_IsString(r)) pl_unlock(r->valuestring);
   pl_save();
   /* from chapter 2 on the sysop knows about you: the screen glitches and flashes */
   fx_begin();
   if(strcmp(to, "chapter1")) { fx_glitch(); fx_flash(); }
   fr_refresh(bbs_name(), "...", HK_ANY, 0);
   fr_skip(); fr_skip(); fr_skip();
   {
      char line[700];
      snprintf(line, sizeof(line), "|08- - -  |12%s  |08- - -", data_str(next, "title", g_pl.de));
      fr_uline(""); fr_center("");
      { char cp[200]; ll_utf8_to_cp437(line, cp, sizeof(cp)); fr_center(cp); }
      fr_skip();
      snprintf(line, sizeof(line), "|07%s", data_str(next, "description", g_pl.de));
      fr_text_block_typed(line, 18);
   }
   fr_any_key();
   chapter_mail();
   beats_run(NULL);
}

/* --------------------------------------------------------------- screens */
static void welcome(int isnew)
{
   static const LLHotkey hk[] = { { "L", "Login" }, { "N", "New User" }, { "Q", "Quit" } };
   char line[200];
   int k;
   fr_refresh(bbs_name(), "Welcome", hk, 3);
   if(!fr_art("welcome.ans"))
   {
      fr_skip();
      snprintf(line, sizeof(line), "|11%s", bbs_name()); fr_center(line);
      snprintf(line, sizeof(line), "|08< %s >", tagline()); fr_center(line);
   }
   fr_skip();
   if(LL_NARROW)
   {
      fr_center("|08Est. 1994  |03\xB3|08  Dial-up 14.4k");
      fr_center("|08ANSI Terminal");
   }
   else
      fr_center("|08Est. 1994  |03\xB3|08  Dial-up 14.4k  |03\xB3|08  ANSI Terminal");
   fr_skip();
   fr_prompt("|11Select|08: ");
   k = fr_wait(isnew ? "LNQ" : "LNQ");
   if(k == 'Q') { od_exit(0, FALSE); }
   (void)k;
}

static void choose_language(void)
{
   int k;
   fr_refresh(bbs_name(), "Language / Sprache", NULL, 0);
   fr_skip(); fr_skip();
   if(LL_NARROW)
   {
      fr_center("|11Choose your language");
      fr_center("|11W\x84hle deine Sprache");
   }
   else
      fr_center("|11Choose your language |08/ |11W\x84hle deine Sprache");
   fr_skip();
   fr_center("|08[|15E|08] |07English     |08[|15D|08] |07Deutsch");
   fr_skip();
   fr_prompt("|11> ");
   k = fr_wait("ED");
   g_pl.de = (k == 'D');
}

static void login_screen(int isnew)
{
   char line[200];
   fr_refresh(bbs_name(), isnew ? (g_pl.de ? "Neuer User" : "New User") : "Login", HK_ANY, 0);
   fr_art(isnew ? "newuser.ans" : "login.ans");
   fr_skip();
   snprintf(line, sizeof(line), "|07%s|15%s", g_pl.de ? "Handle: " : "Handle: ", g_pl.handle);
   fr_line(line);
   fr_line(g_pl.de ? "|07Passwort: |08********" : "|07Password: |08********");
   fr_skip();
   if(isnew)
      fr_text_block(g_pl.de ? "|10Account angelegt. Willkommen im System." : "|10Account created. Welcome to the board.");
   else
   {
      char when[64] = "";
      if(g_pl.last_login)
      {
         time_t t = (time_t)g_pl.last_login;
         strftime(when, sizeof(when), "%Y-%m-%d %H:%M", localtime(&t));
      }
      if(LL_NARROW)
      {
         fr_line("|10Login OK.");
         snprintf(line, sizeof(line), g_pl.de ? "|08Letzter Anruf: |07%s" : "|08Last call: |07%s", when);
         fr_line(line);
         snprintf(line, sizeof(line), g_pl.de ? "|08Anruf #|07%d" : "|08Call #|07%d", g_pl.logins);
         fr_line(line);
      }
      else
      {
         snprintf(line, sizeof(line), g_pl.de ? "|10Login OK. |08Letzter Anruf: |07%s  |08Anruf #|07%d"
            : "|10Login OK. |08Last call: |07%s  |08Call #|07%d", when, g_pl.logins);
         fr_line(line);
      }
   }
   ll_pause_ms(1200);
}

static void stub(const MenuItem *m)
{
   char line[200];
   fr_refresh(bbs_name(), g_pl.de ? m->labelDe : m->label, HK_ANY, 1);
   fr_skip(); fr_skip();
   snprintf(line, sizeof(line), "|08-= |11%s |08=-", g_pl.de ? m->labelDe : m->label);
   fr_center(line);
   fr_skip();
   fr_center(g_pl.de ? "|07Dieser Bereich ist noch offline." : "|07This area is still offline.");
   if(LL_NARROW)
      fr_center(g_pl.de ? "|08(kommt sp\x84ter)" : "|08(coming in a later version)");
   else
      fr_center(g_pl.de ? "|08(kommt in einer sp\x84teren Version)" : "|08(coming in a later version of the door)");
   fr_any_key();
}

static void goodbye(void)
{
   fr_refresh(bbs_name(), "Goodbye", NULL, 0);
   fr_art("goodbye.ans");
   fr_skip();
   /* once the sysop has noticed you (chapter 2 on), leaving glitches */
   if(strcmp(g_pl.chapter, "prologue") && strcmp(g_pl.chapter, "chapter1")) fx_disconnect();
   fr_center(g_pl.de ? "|08NO CARRIER" : "|08NO CARRIER");
   ll_pause_ms(1500);
}

static void main_menu(void)
{
   for(;;)
   {
      const MenuItem *vis[NMENU];
      char keys[NMENU + 2], line[200];
      LLHotkey hk[6];
      int nvis = 0, i, nhk = 0, k;
      for(i = 0; i < NMENU; ++i)
         if(MENU[i].feature == NULL || pl_has_feature(MENU[i].feature))
            vis[nvis++] = &MENU[i];
      for(i = 0; i < nvis; ++i)
      {
         keys[i] = vis[i]->key[0];
         if(strchr("EMJS", keys[i]) && nhk < 5) { hk[nhk].key = vis[i]->key; hk[nhk].label = g_pl.de ? vis[i]->labelDe : vis[i]->label; ++nhk; }
      }
      keys[nvis] = 'G'; keys[nvis + 1] = '\0';
      hk[nhk].key = "G"; hk[nhk].label = "Goodbye"; ++nhk;

      fr_refresh(bbs_name(), g_pl.de ? "Hauptmen\x81" : "Main Menu", hk, nhk);
      fr_skip();
      fr_center(g_pl.de ? "|11H A U P T M E N \x9A" : "|11M A I N   M E N U");
      fr_skip();
      {
         int ncol = LL_NARROW ? 1 : (g_cols >= 120 ? 3 : 2), c;
         int colw = LL_NARROW ? FR_WIDTH - 2 : 25;
         int lead = LL_NARROW ? 1 : (FR_WIDTH - (ncol * (colw + 4) + (ncol - 1) * 3)) / 2;
         if(lead < 1) lead = 1;
         for(i = 0; i < nvis; i += ncol)
         {
            int o = snprintf(line, sizeof(line), "%*s", lead, "");
            for(c = 0; c < ncol && i + c < nvis; ++c)
            {
               char l1[40];
               ll_utf8_to_cp437(g_pl.de ? vis[i+c]->labelDe : vis[i+c]->label, l1, sizeof(l1));
               o += snprintf(line + o, sizeof(line) - o, "%s|03[|15%s|03] |07%-*s", c ? "   " : "",
                  vis[i+c]->key, colw, l1);
            }
            fr_line(line);
         }
      }
      if(LL_NARROW)
         fr_line(g_pl.de ? " |03[|15G|03] |08Auf Wiedersehen" : " |03[|15G|03] |08Goodbye/Logoff");
      else
         fr_center(g_pl.de ? "|03[|15G|03] |08Auf Wiedersehen/Logoff" : "|03[|15G|03] |08Goodbye/Logoff");
      fr_skip();
      {
         char t[16]; time_t now = time(NULL);
         strftime(t, sizeof(t), "%H:%M:%S", localtime(&now));
         if(LL_NARROW)
            snprintf(line, sizeof(line), "|08Node |11%d |08\xB3 |11%s", od_control.od_node, g_pl.handle);
         else
            snprintf(line, sizeof(line), "|08Node: |11%d  |08\xB3  User: |11%s  |08\xB3  %s",
               od_control.od_node, g_pl.handle, t);
         fr_line(line);
      }
      fr_skip();
      fr_prompt(g_pl.de ? "|11Befehl|08: " : "|11Command|08: ");
      k = fr_wait(keys);
      if(k == 'G') { goodbye(); return; }
      for(i = 0; i < nvis; ++i)
         if(vis[i]->key[0] == k)
         {
            switch(k)
            {
               case 'E': mail_screen(); break;
               case 'M': bbs_messages(); break;
               case 'O': bbs_oneliners(); break;
               case 'W': bbs_who(); break;
               case 'U': bbs_profile(); break;
               case 'L': bbs_last_callers(); break;
               case 'B': bbs_bulletins(); break;
               case 'V': bbs_voting(); break;
               case 'C': chat_screen(); break;
               case 'S': bbs_system_stats(); break;
               case 'J': journal_screen(); break;
               case 'T': hidden_terminal(); break;
               case 'D': games_menu(); break;
               default: stub(vis[i]); break;
            }
            /* area_visit beat triggers, as in bbs.ts mainMenuLoop */
            {
               static const char *amap[][2] = { { "M", "messages" }, { "O", "oneliners" }, { "W", "whoIsOnline" },
                  { "U", "userProfile" }, { "L", "lastCallers" }, { "B", "bulletins" }, { "S", "systemStats" } };
               size_t a;
               for(a = 0; a < sizeof(amap) / sizeof(amap[0]); ++a)
                  if(amap[a][0][0] == k)
                  {
                     char act[64];
                     snprintf(act, sizeof(act), "visit:%s", amap[a][1]);
                     beats_run(act);
                  }
            }
            break;
         }
      ++g_pl.interactions;
      pl_save();
      beats_run(NULL);
      check_progression();
      npc_tick(0);
      fr_set_mail(mail_unread() > 0);
   }
}

/* ------------------------------------------------------------------ main */
static int opt_cols = 0, opt_rows = 0;

/* -COLS n / -ROWS n (or -COLS 132x37): screen size from the BBS menu. */
static void cmd_opt(char *kw, char *val)
{
   while(*kw == '-' || *kw == '/') ++kw;
   if(strcasecmp(kw, "COLS") == 0 || strcasecmp(kw, "W") == 0)
   {
      char *x = strpbrk(val, "xX");
      opt_cols = atoi(val);
      if(x) opt_rows = atoi(x + 1);
   }
   else if(strcasecmp(kw, "ROWS") == 0)
      opt_rows = atoi(val);
}

static void before_exit(void)
{
   ll_log("exit");
   ll_flush();
   if(g_pl.state) pl_save();
}

#ifdef ODPLAT_WIN32
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpszCmdLine, int nCmdShow)
#else
int main(int argc, char *argv[])
#endif
{
   int isnew;
   const char *id, *handle;
#ifdef ODPLAT_WIN32
   (void)hPrevInstance; (void)nCmdShow;
   od_control.od_cmd_show = nCmdShow;
   od_control.od_cmd_line_handler = cmd_opt;
   od_parse_cmd_line(lpszCmdLine);
#else
   od_control.od_cmd_line_handler = cmd_opt;
   od_parse_cmd_line(argc, argv);
#endif
   strcpy(od_control.od_prog_name, "Last Logon");
   strcpy(od_control.od_prog_version, LL_VERSION);
   strcpy(od_control.od_prog_copyright, "(c) Daniel Kreuzhofer (MIT); door port");
   od_control.od_before_exit = before_exit;
   od_control.od_clear_on_exit = TRUE;
   od_control.od_no_ra_codes = TRUE;     /* our output is plain ANSI, sent as-is */
   od_init();
   ll_tcp_nodelay();

   if(!od_control.user_ansi)
   {
      od_printf("\r\nLast Logon needs an ANSI terminal.\r\n");
      od_exit(0, FALSE);
   }
   ll_screen_size(opt_cols, opt_rows);
   if(!data_load("data" SEP))
   {
      od_printf("\r\nLast Logon: game data missing (data folder).\r\n");
      od_exit(1, FALSE);
   }

   id = od_get_user_id();
   handle = od_control.user_handle[0] ? od_control.user_handle : od_control.user_name;
   if(!id || !*id) id = handle;
   MKDIR("players");
   isnew = pl_load("players" SEP, id, handle);
   ll_log("start v%s: drop file type %d, %dx%d, ansi %d, %s", LL_VERSION, (int)od_control.od_info_type,
      g_cols, g_rows, (int)od_control.user_ansi, isnew ? "new player" : "returning player");

   welcome(isnew);
   if(isnew) choose_language();
   login_screen(isnew);
   /* connectionEffect: at the start of a new game, and for returning players
    * past the prologue (game-init.ts, bbs.ts) - here with a dial-up handshake */
   if(isnew || strcmp(g_pl.chapter, "prologue")) fx_connect();
   g_prev_login = g_pl.last_login;
   g_pl.last_login = (long)time(NULL);
   ++g_pl.logins;
   pl_save();
   ai_init("lastlogon.cfg");
   bbs_record_call();
   beats_run(NULL);
   check_progression();
   npc_tick(1);
   fr_set_mail(mail_unread() > 0);
   bbs_new_scan();
   main_menu();
   pl_save();
   od_exit(0, FALSE);
   return 0;
}
