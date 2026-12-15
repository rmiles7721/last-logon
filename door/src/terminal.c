/* terminal.c - the Hidden Terminal (T): a fake shell over filesystem.json.
 * Port of game/hidden-terminal.ts: ls [-la], cd, cat, grep, decode, pwd,
 * whoami, clear, help, exit; Tab completes commands and names. Hidden and
 * clue-locked entries only show once the caller has the clue; reading some
 * files reveals clues; reading under /system/logs or /system/private fires
 * the systemLogs / hiddenFiles story beats.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "ll.h"

#define T(s_en, s_de) (g_pl.de ? (s_de) : (s_en))
static const LLHotkey HK[] = { { "exit", "Leave" } };

static char cwd[16][64];
static int depth = 0;

static cJSON *fs_root(void) { return cJSON_GetObjectItemCaseSensitive(g_fs, "root"); }

static int visible(cJSON *n)
{
   cJSON *h = cJSON_GetObjectItem(n, "hidden");
   const char *rc = data_str(n, "requiredClue", 0);
   if(*rc) return pl_arr_has("clues", rc);
   return !cJSON_IsTrue(h);
}

static cJSON *child(cJSON *dir, const char *name)
{
   cJSON *c;
   cJSON_ArrayForEach(c, cJSON_GetObjectItem(dir, "children"))
      if(!strcmp(data_str(c, "name", 0), name)) return c;
   return NULL;
}

/* Resolve `in` against the current directory into out[]; returns depth or -1. */
static int resolve(const char *in, char out[16][64])
{
   int d = 0, i;
   char buf[256], *tok;
   if(in[0] != '/') { for(i = 0; i < depth; ++i) strcpy(out[i], cwd[i]); d = depth; }
   snprintf(buf, sizeof(buf), "%s", in);
   for(tok = strtok(buf, "/"); tok; tok = strtok(NULL, "/"))
   {
      if(!strcmp(tok, ".")) continue;
      if(!strcmp(tok, "..")) { if(d > 0) --d; continue; }
      if(d >= 16) return -1;
      snprintf(out[d++], 64, "%s", tok);
   }
   return d;
}

static cJSON *find(char path[16][64], int d)
{
   cJSON *n = fs_root();
   int i;
   for(i = 0; i < d && n; ++i)
   {
      if(strcmp(data_str(n, "type", 0), "directory")) return NULL;
      n = child(n, path[i]);
   }
   return n;
}

static void pathstr(char path[16][64], int d, char *out, size_t n)
{
   int i;
   out[0] = '\0';
   if(d == 0) { snprintf(out, n, "/"); return; }
   for(i = 0; i < d; ++i) { strncat(out, "/", n - strlen(out) - 1); strncat(out, path[i], n - strlen(out) - 1); }
}

static void banner(void)
{
   fr_refresh(game_bbs_name(), "SYSTEM ACCESS", HK, 1);
   fr_skip();
   fr_line(LL_NARROW ? "|08Hidden Terminal v1.0" : "|08Hidden Terminal v1.0 - |12UNAUTHORIZED ACCESS");
   if(LL_NARROW) fr_line("|12UNAUTHORIZED ACCESS");
   fr_line(T("|08Type \"help\" for commands. \"exit\" to leave.", "|08\"help\" zeigt die Befehle. \"exit\" zum Verlassen."));
   fr_skip();
}

/* print a line, wrapping; "--- more ---" and a fresh screen when full */
static void out(const char *pipetext)
{
   if(fr_remaining() <= 2)
   {
      fr_set_row(FR_BOTTOM);
      fr_prompt("|08--- more ---");
      ll_key();
      banner();
   }
   fr_text_block(pipetext);
}

static void out_cp(const char *cp437)   /* already CP437 */
{
   char u8[1200];
   ll_cp437_to_utf8(cp437, u8, sizeof(u8));
   out(u8);
}

/* --------------------------------------------------------------- commands */
static void cmd_ls(const char *args)
{
   int lng = 0, all = 0, d;
   char parg[200] = "", path[16][64], line[300], tmp[256];
   cJSON *n, *c;
   snprintf(tmp, sizeof(tmp), "%s", args);
   {
      char *t;
      for(t = strtok(tmp, " "); t; t = strtok(NULL, " "))
         if(t[0] == '-') { if(strchr(t, 'l')) lng = 1; if(strchr(t, 'a')) all = 1; }
         else snprintf(parg, sizeof(parg), "%s", t);
   }
   d = parg[0] ? resolve(parg, path) : resolve("", path);
   n = d < 0 ? NULL : find(path, d);
   if(!n || strcmp(data_str(n, "type", 0), "directory"))
   {
      snprintf(line, sizeof(line), "ls: cannot access '%s': No such directory", parg[0] ? parg : ".");
      out_cp(line);
      return;
   }
   if(all) out(lng ? "|11drwxr-xr-x  |15root  root  |11.\n|11drwxr-xr-x  |15root  root  |11.." : "|11.  ..");
   if(lng)
   {
      int cnt = 0;
      cJSON_ArrayForEach(c, cJSON_GetObjectItem(n, "children")) if(visible(c)) ++cnt;
      snprintf(line, sizeof(line), "|08total %d", cnt);
      out(line);
   }
   {
      int any = 0;
      cJSON_ArrayForEach(c, cJSON_GetObjectItem(n, "children"))
      {
         int dir = !strcmp(data_str(c, "type", 0), "directory");
         if(!visible(c)) continue;
         any = 1;
         if(lng && !LL_NARROW)
         {
            const char *ct = data_str(c, "content", 0);
            snprintf(line, sizeof(line), "|08%s  %s|15root  |08%6d Mar 15  2026  %s%s%s",
               dir ? "drwxr-xr-x" : "-rw-r--r--", cJSON_IsTrue(cJSON_GetObjectItem(c, "hidden")) ? "|04axiom " : "|15root  ",
               dir ? 4096 : (int)strlen(ct), dir ? "|11" : "|07", data_str(c, "name", 0), dir ? "/" : "");
         }
         else
            snprintf(line, sizeof(line), "%s%s%s", dir ? "|11" : "|07", data_str(c, "name", 0), dir ? "/" : "");
         out(line);
      }
      if(!any) out("(empty directory)");
   }
}

static void cmd_cd(const char *args)
{
   char path[16][64], line[300];
   int d, i;
   cJSON *n;
   if(!*args) { depth = 0; return; }
   d = resolve(args, path);
   n = d < 0 ? NULL : find(path, d);
   if(!n || strcmp(data_str(n, "type", 0), "directory")) { snprintf(line, sizeof(line), "cd: %s: No such directory", args); out_cp(line); return; }
   if(!visible(n)) { snprintf(line, sizeof(line), "cd: %s: Permission denied", args); out_cp(line); return; }
   for(i = 0; i < d; ++i) strcpy(cwd[i], path[i]);
   depth = d;
}

static void fire_area(char path[16][64], int d)
{
   if(d >= 2 && !strcmp(path[0], "system") && !strcmp(path[1], "logs")) beats_run("visit:systemLogs");
   if(d >= 2 && !strcmp(path[0], "system") && !strcmp(path[1], "private")) beats_run("visit:hiddenFiles");
}

static void cmd_cat(const char *args)
{
   char path[16][64], line[300];
   int d;
   cJSON *n;
   const char *content, *rc;
   if(!*args) { out("cat: missing operand"); return; }
   d = resolve(args, path);
   n = d < 0 ? NULL : find(path, d);
   if(!n) { snprintf(line, sizeof(line), "cat: %s: No such file or directory", args); out_cp(line); return; }
   if(!strcmp(data_str(n, "type", 0), "directory")) { snprintf(line, sizeof(line), "cat: %s: Is a directory", args); out_cp(line); return; }
   if(!visible(n)) { snprintf(line, sizeof(line), "cat: %s: Permission denied", args); out_cp(line); return; }
   content = data_str(n, "content", g_pl.de);
   if(!*content) out("(empty file)");
   else
   {
      /* line by line so long files page */
      const char *s = content;
      while(*s)
      {
         const char *e = strchr(s, '\n');
         size_t l = e ? (size_t)(e - s) : strlen(s);
         char one[1200];
         if(l >= sizeof(one)) l = sizeof(one) - 1;
         memcpy(one, s, l); one[l] = '\0';
         out(one[0] ? one : " ");
         s += l + (e ? 1 : 0);
         if(!e) break;
      }
   }
   rc = data_str(n, "revealsClue", 0);
   if(*rc && !pl_arr_has("clues", rc))
   {
      pl_arr_add("clues", rc);
      pl_save();
      out(" ");
      out(T("|10[CLUE DISCOVERED]", "|10[HINWEIS ENTDECKT]"));
      beats_run(NULL);
   }
   fire_area(path, d);
}

static void cmd_grep(const char *args)
{
   char pat[100] = "", file[200] = "", path[16][64], line[300];
   int d, hits = 0;
   cJSON *n;
   const char *sp = strchr(args, ' ');
   if(!sp) { out("grep: Usage: grep <pattern> <file>"); return; }
   snprintf(pat, sizeof(pat), "%.*s", (int)(sp - args), args);
   while(*sp == ' ') ++sp;
   snprintf(file, sizeof(file), "%s", sp);
   {
      size_t i; for(i = 0; pat[i]; ++i) pat[i] = (char)tolower((unsigned char)pat[i]);
   }
   d = resolve(file, path);
   n = d < 0 ? NULL : find(path, d);
   if(!n) { snprintf(line, sizeof(line), "grep: %s: No such file or directory", file); out_cp(line); return; }
   if(!strcmp(data_str(n, "type", 0), "directory")) { snprintf(line, sizeof(line), "grep: %s: Is a directory", file); out_cp(line); return; }
   if(!visible(n)) { snprintf(line, sizeof(line), "grep: %s: Permission denied", file); out_cp(line); return; }
   {
      const char *s = data_str(n, "content", 0);
      while(*s)
      {
         const char *e = strchr(s, '\n');
         size_t l = e ? (size_t)(e - s) : strlen(s), i;
         char one[1200], low[1200];
         if(l >= sizeof(one)) l = sizeof(one) - 1;
         memcpy(one, s, l); one[l] = '\0';
         for(i = 0; i <= l; ++i) low[i] = (char)tolower((unsigned char)one[i]);
         if(strstr(low, pat)) { out(one); ++hits; }
         s += l + (e ? 1 : 0);
         if(!e) break;
      }
   }
   if(!hits) { snprintf(line, sizeof(line), "grep: no matches for '%s'", pat); out_cp(line); }
}

/* --------------------------------------------------------- tab completion */
static const char *CMDS[] = { "ls", "cd", "cat", "grep", "decode", "pwd", "whoami", "help", "exit", "quit", "clear", NULL };

/* complete buf in place; returns 1 if changed */
static int complete(char *buf, int max)
{
   char *sp = strrchr(buf, ' ');
   if(!sp)
   {
      const char *hit = NULL; int n = 0, i;
      for(i = 0; CMDS[i]; ++i) if(!strncmp(CMDS[i], buf, strlen(buf))) { hit = CMDS[i]; ++n; }
      if(n == 1) { snprintf(buf, max, "%s ", hit); return 1; }
      return 0;
   }
   {
      char arg[200], dirpart[200], *slash, path[16][64];
      const char *partial, *hit = NULL;
      int d, n = 0, hitdir = 0;
      cJSON *dir, *c;
      snprintf(arg, sizeof(arg), "%s", sp + 1);
      slash = strrchr(arg, '/');
      if(slash) { snprintf(dirpart, sizeof(dirpart), "%.*s", (int)(slash - arg + 1), arg); partial = slash + 1; }
      else { dirpart[0] = '\0'; partial = arg; }
      d = resolve(dirpart[0] ? dirpart : "", path);
      dir = d < 0 ? NULL : find(path, d);
      if(!dir) return 0;
      cJSON_ArrayForEach(c, cJSON_GetObjectItem(dir, "children"))
         if(visible(c) && !strncmp(data_str(c, "name", 0), partial, strlen(partial)))
         { hit = data_str(c, "name", 0); hitdir = !strcmp(data_str(c, "type", 0), "directory"); ++n; }
      if(n != 1) return 0;
      sp[1] = '\0';
      snprintf(sp + 1, max - (int)(sp + 1 - buf), "%s%s%s", dirpart, hit, hitdir ? "/" : "");
      return 1;
   }
}

/* line input with Tab completion */
static int read_cmd(char *buf, int max)
{
   int n = 0;
   buf[0] = '\0';
   for(;;)
   {
      int k = ll_key_raw();
      if(k == '\r') break;
      if(k == '\t' || k == 9)
      {
         if(complete(buf, max))
         {
            while(n-- > 0) ll_str("\b \b");
            n = (int)strlen(buf);
            ll_str(buf);
         }
         continue;
      }
      if((k == 8 || k == 127) && n > 0) { buf[--n] = '\0'; ll_str("\b \b"); continue; }
      if(k == LLK_ESC) { while(n > 0) { buf[--n] = '\0'; ll_str("\b \b"); } continue; }
      if(k >= 32 && k < 127 && n < max - 1)
      {
         char c = (char)k;
         buf[n++] = c; buf[n] = '\0';
         ll_out(&c, 1);
      }
   }
   return n;
}

void hidden_terminal(void)
{
   char in[80], p[200], line[300];
   depth = 0;
   ll_log("terminal opened");
   banner();
   for(;;)
   {
      char *cmd, *args;
      if(fr_remaining() <= 3) banner();
      pathstr(cwd, depth, p, sizeof(p));
      snprintf(line, sizeof(line), "|10root|08@|11underground|08:|11%s|15$ ", p);
      fr_prompt(line);
      read_cmd(in, LL_NARROW ? FR_WIDTH - (int)strlen(p) - 18 > 8 ? FR_WIDTH - (int)strlen(p) - 18 : 20 : 60);
      fr_skip();
      cmd = in;
      while(*cmd == ' ') ++cmd;
      if(!*cmd) continue;
      args = strchr(cmd, ' ');
      if(args) { *args++ = '\0'; while(*args == ' ') ++args; } else args = cmd + strlen(cmd);
      { char *c; for(c = cmd; *c; ++c) *c = (char)tolower((unsigned char)*c); }
      ++g_pl.interactions;
      if(!strcmp(cmd, "exit") || !strcmp(cmd, "quit") || !strcmp(cmd, "q")) break;
      else if(!strcmp(cmd, "help"))
      {
         out(T("|07Available commands:", "|07Befehle:"));
         out("|11  ls [path]      |07- list directory");
         out("|11  cd <path>      |07- change directory");
         out("|11  cat <file>     |07- show a file");
         out("|11  grep <pat> <f> |07- search in a file");
         out("|11  decode <text>  |07- analyze decoded text");
         out("|11  pwd  whoami  clear  exit");
         out(T("|08  Tab completes commands and names.", "|08  Tab erg\x84nzt Befehle und Namen."));
      }
      else if(!strcmp(cmd, "ls")) cmd_ls(args);
      else if(!strcmp(cmd, "cd")) cmd_cd(args);
      else if(!strcmp(cmd, "cat")) cmd_cat(args);
      else if(!strcmp(cmd, "grep")) cmd_grep(args);
      else if(!strcmp(cmd, "pwd")) out(p);
      else if(!strcmp(cmd, "whoami")) out("|12root|08 (how did you get root access?)");
      else if(!strcmp(cmd, "clear")) banner();
      else if(!strcmp(cmd, "decode"))
      {
         char u8[300];
         if(!*args) { out("|08Usage: decode <text>"); continue; }
         snprintf(line, sizeof(line), "|08Analyzing: |15%s", args);
         out_cp(line);
         ll_cp437_to_utf8(args, u8, sizeof(u8));
         if(puzzle_check_text(u8))
         {
            puzzle_listen(u8, "terminal", 0);
            out("|10[PATTERN MATCH - DATA CORRELATES WITH SYSTEM ANOMALY]");
            out(T("|10[DISCOVERY LOGGED]", "|10[ENTDECKUNG PROTOKOLLIERT]"));
            beats_run(NULL);
         }
         else out("|08No recognizable pattern found.");
      }
      else
      {
         snprintf(line, sizeof(line), "|08%s: command not found", cmd);
         out_cp(line);
      }
      pl_save();
   }
}
