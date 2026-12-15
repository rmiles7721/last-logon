/* puzzle.c - puzzles, answer recognition and the journal (Phase 5).
 * Ported from game/puzzles/puzzle-engine.ts, puzzle-recognizer.ts and the
 * journal/puzzle screens of game/screens.ts.
 *
 * As in the original, answers are recognised wherever the caller writes
 * them: chat with AXIOM, mail replies, board posts and the terminal's
 * "decode" command. The original also has a puzzle screen (puzzleMenu) that
 * its menu never calls; here it is reachable from the Journal, so the story
 * can be finished without the AI too.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "ll.h"

cJSON *ai_evaluate_answer(const char *tag, const char *type, const char *answer);
char *ai_puzzle_hint(const char *tag, const char *description, int attempts, int hints);

#define T(s_en, s_de) (g_pl.de ? (s_de) : (s_en))
static const LLHotkey HK_BACK[] = { { "Q", "Back" } };

static const char *CHAPTERS[] = { "prologue", "chapter1", "chapter2", "chapter3", "chapter4",
   "chapter5_caught", "chapter5_escaped", NULL };

static int chapter_index(const char *c)
{
   int i;
   for(i = 0; CHAPTERS[i]; ++i) if(!strcmp(CHAPTERS[i], c)) return i;
   return 99;
}

cJSON *puzzle_def(const char *tag)
{
   cJSON *p;
   cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(g_puzzles, "puzzles"))
      if(!strcmp(data_str(p, "tag", 0), tag)) return p;
   return NULL;
}

int puzzle_solved(const char *tag) { return pl_arr_has("puzzles", tag); }

/* lower case, only a-z 0-9 and single spaces (normalizeAnswer) */
static void normalize(const char *in, char *out, size_t n)
{
   size_t o = 0;
   int sp = 0;
   while(*in == ' ') ++in;
   for(; *in && o + 1 < n; ++in)
   {
      unsigned char c = (unsigned char)tolower((unsigned char)*in);
      if((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) { out[o++] = (char)c; sp = 0; }
      else if(isspace(c) && !sp && o) { out[o++] = ' '; sp = 1; }
   }
   while(o && out[o-1] == ' ') --o;
   out[o] = '\0';
}

static int answers_match(cJSON *def, const char *norm)
{
   cJSON *a;
   char na[300];
   cJSON_ArrayForEach(a, cJSON_GetObjectItem(def, "answers"))
      if(cJSON_IsString(a)) { normalize(a->valuestring, na, sizeof(na)); if(!strcmp(na, norm)) return 1; }
   return 0;
}

static int token_count(cJSON *def, const char *norm, int *total)
{
   cJSON *t;
   int n = 0;
   *total = 0;
   cJSON_ArrayForEach(t, cJSON_GetObjectItem(def, "fuzzyTokens"))
      if(cJSON_IsString(t))
      {
         char lt[100]; size_t i;
         ++*total;
         for(i = 0; t->valuestring[i] && i < sizeof(lt) - 1; ++i) lt[i] = (char)tolower((unsigned char)t->valuestring[i]);
         lt[i] = '\0';
         if(strstr(norm, lt)) ++n;
      }
   return n;
}

/* validateAnswer: 1 correct, 2 partial, 0 wrong */
static int validate(cJSON *def, const char *answer)
{
   char norm[600];
   const char *v = data_str(def, "validator", 0);
   int hit, total;
   normalize(answer, norm, sizeof(norm));
   if(!strcmp(v, "exact")) return answers_match(def, norm);
   if(!strcmp(v, "fuzzy") || !strcmp(v, "rot13"))
   {
      if(answers_match(def, norm)) return 1;
      hit = token_count(def, norm, &total);
      return (total && hit == total) ? 1 : hit ? 2 : 0;
   }
   if(!strcmp(v, "numeric"))
   {
      cJSON *a;
      double x = atof(answer);
      cJSON_ArrayForEach(a, cJSON_GetObjectItem(def, "answers"))
         if(cJSON_IsString(a) && atof(a->valuestring) == x && x != 0) return 1;
      return 0;
   }
   if(!strcmp(v, "contains"))
   {
      hit = token_count(def, norm, &total);
      return (total && hit == total) ? 1 : hit ? 2 : 0;
   }
   return 0;
}

/* checkTextAgainstPendingPuzzles: tag of a puzzle this text solves, or NULL */
const char *puzzle_check_text(const char *text)
{
   cJSON *p;
   int cur = chapter_index(g_pl.chapter);
   if(!text || strlen(text) < 2) return NULL;
   cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(g_puzzles, "puzzles"))
   {
      const char *tag = data_str(p, "tag", 0);
      int r;
      if(puzzle_solved(tag) || !strcmp(data_str(p, "validator", 0), "ai")) continue;
      if(chapter_index(data_str(p, "chapter", 0)) > cur) continue;
      r = validate(p, text);
      if(r == 1) return tag;
      if(r == 2)
      {
         char norm[600]; int total;
         normalize(text, norm, sizeof(norm));
         if(token_count(p, norm, &total) >= 2) return tag;
      }
   }
   return NULL;
}

/* applyPuzzleSolvedEffects */
int puzzle_apply(const char *tag, const char *channel)
{
   cJSON *def = puzzle_def(tag), *on, *u, *ch, *b;
   if(!def || puzzle_solved(tag)) return 0;
   pl_arr_add("puzzles", tag);
   on = cJSON_GetObjectItem(def, "onSolve");
   if(on)
   {
      cJSON *t;
      if(*data_str(on, "clue", 0)) pl_arr_add("clues", data_str(on, "clue", 0));
      cJSON_ArrayForEach(u, cJSON_GetObjectItem(on, "unlocks")) if(cJSON_IsString(u)) pl_unlock(u->valuestring);
      t = cJSON_GetObjectItem(on, "trustDelta");
      if(cJSON_IsNumber(t))
      {
         int v = pl_int("killerTrust", 0) + t->valueint;
         pl_set_int("killerTrust", v < -100 ? -100 : v > 100 ? 100 : v);
      }
      if(*data_str(on, "killerResponse", 0)) pl_set_str("killerMood", data_str(on, "killerResponse", 0));
   }
   /* the beat that carries this puzzle in the current chapter */
   ch = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(g_script, "chapters"), g_pl.chapter);
   cJSON_ArrayForEach(b, cJSON_GetObjectItemCaseSensitive(ch, "beats"))
      if(!strcmp(data_str(b, "puzzle", 0), tag)) pl_mark_beat(data_str(b, "tag", 0));
   ll_log("puzzle %s solved via %s", tag, channel);
   pl_save();
   return 1;
}

/* Recognise an answer in free text; tell the caller when one is found. */
int puzzle_listen(const char *text_utf8, const char *channel, int announce)
{
   const char *tag = puzzle_check_text(text_utf8);
   if(!tag) return 0;
   puzzle_apply(tag, channel);
   if(announce)
   {
      fr_need(2);
      fr_line(T("|10[DISCOVERY LOGGED]", "|10[ENTDECKUNG PROTOKOLLIERT]"));
   }
   return 1;
}

/* ------------------------------------------------------------ puzzle screen */
static cJSON *pstate(const char *tag)
{
   cJSON *ps = cJSON_GetObjectItemCaseSensitive(g_pl.state, "puzzleState"), *s;
   if(!cJSON_IsObject(ps)) { cJSON_DeleteItemFromObject(g_pl.state, "puzzleState"); ps = cJSON_AddObjectToObject(g_pl.state, "puzzleState"); }
   s = cJSON_GetObjectItemCaseSensitive(ps, tag);
   if(!s) { s = cJSON_AddObjectToObject(ps, tag); cJSON_AddNumberToObject(s, "a", 0); cJSON_AddNumberToObject(s, "h", 0); }
   return s;
}

static int pget(cJSON *s, const char *k) { return (int)cJSON_GetNumberValue(cJSON_GetObjectItem(s, k)); }
static void pset(cJSON *s, const char *k, int v) { cJSON_SetNumberValue(cJSON_GetObjectItem(s, k), v); }

/* Fallback check for the AI-judged puzzles when no AI is configured. */
static int offline_ai_check(const char *tag, const char *answer)
{
   static const char *DECRYPT[] = { "access", "node", "server", "location", "confirmed", "backup", "midnight", NULL };
   static const char *EVIDENCE[] = { "server", "location", "192", "victim", "basement", "friday", "notes", "axiom", "maintenance", NULL };
   const char **w = !strcmp(tag, "decrypt_logs") ? DECRYPT : EVIDENCE;
   char norm[600];
   int n = 0, need = !strcmp(tag, "decrypt_logs") ? 2 : 3;
   normalize(answer, norm, sizeof(norm));
   for(; *w; ++w) if(strstr(norm, *w)) ++n;
   return n >= need;
}

static void run_puzzle(const char *tag)
{
   cJSON *def = puzzle_def(tag), *st;
   if(!def) return;
   for(;;)
   {
      int max = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(def, "maxAttempts")), attempts, hints, left, r;
      int nh = cJSON_GetArraySize(cJSON_GetObjectItem(def, g_pl.de && cJSON_GetObjectItem(def, "hintsDe") ? "hintsDe" : "hints"));
      char line[200], in[240], u8[720];
      static const LLHotkey hk[] = { { "H", "Hint" }, { "Q", "Back" } };
      static const LLHotkey hkde[] = { { "H", "Hinweis" }, { "Q", "Zur\x81" "ck" } };
      st = pstate(tag);
      attempts = pget(st, "a"); hints = pget(st, "h");
      fr_refresh(game_bbs_name(), T("Puzzle", "R\x84tsel"), g_pl.de ? hkde : hk, 2);
      if(puzzle_solved(tag))
      {
         fr_skip();
         fr_line(T("|10You have already solved this puzzle.", "|10Dieses R\x84tsel hast du bereits gel\x94st."));
         fr_any_key();
         return;
      }
      fr_text_block(data_str(def, "presentation", g_pl.de));
      fr_skip();
      if(max <= 0) max = 5;
      left = max - attempts;
      if(left <= 0)
      {
         fr_line(T("|12Maximum attempts reached. Come back later.", "|12Maximale Versuche erreicht. Komm sp\x84ter wieder."));
         fr_any_key();
         return;
      }
      snprintf(line, sizeof(line), g_pl.de ? "|08Versuche \x81" "brig: %d | Hinweise: %d/%d  (H = Hinweis, Enter = zur\x81" "ck)"
         : "|08Attempts left: %d | Hints: %d/%d  (H = hint, Enter = back)", left, hints, nh);
      fr_need(4);
      fr_text_block(line);
      fr_need(3);
      fr_prompt("|11> |15");
      if(ll_input(in, FR_WIDTH - 3 < 200 ? FR_WIDTH - 3 : 200, FR_WIDTH - 3) == 0) return;
      fr_skip();
      if((in[0] == 'q' || in[0] == 'Q') && !in[1]) return;
      if((in[0] == 'h' || in[0] == 'H') && !in[1])
      {
         cJSON *hl = cJSON_GetObjectItem(def, g_pl.de && cJSON_GetObjectItem(def, "hintsDe") ? "hintsDe" : "hints");
         fr_need(4);
         if(hints < nh)
         {
            snprintf(line, sizeof(line), "%s: %s", T("|14Hint", "|14Hinweis"), cJSON_GetArrayItem(hl, hints)->valuestring);
            fr_text_block(line);
         }
         else
         {
            char *h;
            fr_line(T("|08Generating hint...", "|08Hinweis wird erzeugt..."));
            ll_flush();
            h = ai_puzzle_hint(tag, data_str(def, "presentation", 0), attempts, hints);
            fr_text_block(h ? h : T("|08No hint available.", "|08Kein Hinweis verf\x81gbar."));
            free(h);
            od_clear_keybuffer();
         }
         pset(st, "h", hints + 1);
         pl_save();
         fr_any_key();
         continue;
      }
      ll_cp437_to_utf8(in, u8, sizeof(u8));
      pset(st, "a", attempts + 1);
      ++g_pl.interactions;
      if(!strcmp(data_str(def, "validator", 0), "ai"))
      {
         cJSON *res;
         fr_line(T("|08Evaluating...", "|08Wird gepr\x81" "ft..."));
         ll_flush();
         res = ai_evaluate_answer(tag, data_str(def, "type", 0), u8);
         od_clear_keybuffer();
         if(res)
         {
            r = cJSON_IsTrue(cJSON_GetObjectItem(res, "correct"));
            fr_need(3);
            fr_text_block(data_str(res, "feedback", 0));
            cJSON_Delete(res);
         }
         else
            r = offline_ai_check(tag, u8);
      }
      else
      {
         r = validate(def, u8);
         if(r == 2)
         {
            fr_need(3);
            fr_line(T("|14You're on the right track...", "|14Du bist auf dem richtigen Weg..."));
            r = 0;
         }
      }
      fr_skip();
      fr_need(3);
      if(r == 1)
      {
         puzzle_apply(tag, "puzzle");
         fr_line(T("|10\xCD\xCD\xCD PUZZLE SOLVED \xCD\xCD\xCD", "|10\xCD\xCD\xCD R\x8ETSEL GEL\x99ST \xCD\xCD\xCD"));
         fr_any_key();
         return;
      }
      fr_line(T("|12That is not correct.", "|12Das ist nicht korrekt."));
      if(attempts + 1 >= max)
      {
         cJSON *of = cJSON_GetObjectItem(def, "onFail"), *t;
         if(*data_str(of, "killerResponse", 0)) pl_set_str("killerMood", data_str(of, "killerResponse", 0));
         t = cJSON_GetObjectItem(of, "trustDelta");
         if(cJSON_IsNumber(t)) pl_set_int("killerTrust", pl_int("killerTrust", 0) + t->valueint);
      }
      pl_save();
      fr_any_key();
   }
}

/* puzzleMenu: unsolved puzzles of the current chapter whose beat has come up */
static void puzzle_menu(void)
{
   cJSON *ch = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(g_script, "chapters"), g_pl.chapter), *b;
   const char *tags[10];
   int n = 0, k, i;
   char line[200];
   cJSON_ArrayForEach(b, cJSON_GetObjectItemCaseSensitive(ch, "beats"))
   {
      const char *p = data_str(b, "puzzle", 0);
      if(*p && !puzzle_solved(p) && n < 9) tags[n++] = p;
   }
   fr_refresh(game_bbs_name(), T("Puzzles", "R\x84tsel"), HK_BACK, 1);
   fr_skip();
   if(n == 0)
   {
      fr_line(T("|08No active puzzles at the moment.", "|08Im Moment keine offenen R\x84tsel."));
      fr_any_key();
      return;
   }
   for(i = 0; i < n; ++i)
   {
      cJSON *d = puzzle_def(tags[i]);
      snprintf(line, sizeof(line), "  |03[|15%d|03] |07%s |08(%s)", i + 1, tags[i], d ? data_str(d, "difficulty", 0) : "?");
      fr_line(line);
   }
   fr_skip();
   fr_prompt("|11> |15");
   {
      char keys[12] = "Q";
      for(i = 0; i < n; ++i) keys[1 + i] = (char)('1' + i);
      keys[1 + n] = '\0';
      k = fr_wait(keys);
   }
   if(k == 'Q') return;
   run_puzzle(tags[k - '1']);
}

/* ---------------------------------------------------------------- journal */
void journal_screen(void)
{
   for(;;)
   {
      static const LLHotkey hk[] = { { "P", "Puzzles" }, { "Q", "Back" } };
      static const LLHotkey hkde[] = { { "P", "R\x84tsel" }, { "Q", "Zur\x81" "ck" } };
      cJSON *clues = pl_arr("clues"), *c, *defs = cJSON_GetObjectItemCaseSensitive(g_script, "clues");
      int i = 0, k, sub = !strcmp(g_pl.chapter, "chapter5_caught") && !pl_beat_done("resolution");
      char line[300], stars[8];
      fr_refresh(game_bbs_name(), T("Journal", "Tagebuch"), g_pl.de ? hkde : hk, 2);
      fr_skip();
      fr_center(T("|11INVESTIGATION JOURNAL", "|11ERMITTLUNGSJOURNAL"));
      fr_skip();
      fr_line(T("|14Clues Found:", "|14Gefundene Hinweise:"));
      if(cJSON_GetArraySize(clues) == 0) fr_line(T("|08  (none yet)", "|08  (noch keine)"));
      cJSON_ArrayForEach(c, clues)
      {
         cJSON *d = cJSON_GetObjectItemCaseSensitive(defs, c->valuestring);
         int w = d ? (int)cJSON_GetNumberValue(cJSON_GetObjectItem(d, "evidenceWeight")) : 1, j;
         if(fr_remaining() <= 6) break;
         if(w < 1) w = 1;
         if(w > 5) w = 5;
         for(j = 0; j < 5; ++j) stars[j] = j < w ? '*' : (char)0xFA;
         stars[5] = '\0';
         snprintf(line, sizeof(line), "|03[%02d] |11%s |08(%s)", ++i, c->valuestring, stars);
         fr_line(line);
         {
            char desc[300];
            snprintf(desc, sizeof(desc), "|07     %s", d ? data_str(d, "description", g_pl.de) : c->valuestring);
            fr_uline(desc);
         }
      }
      fr_skip();
      fr_line(T("|14Puzzles Solved:", "|14Gel\x94ste R\x84tsel:"));
      if(cJSON_GetArraySize(pl_arr("puzzles")) == 0) fr_line(T("|08  (none yet)", "|08  (noch keine)"));
      cJSON_ArrayForEach(c, pl_arr("puzzles"))
      {
         if(fr_remaining() <= 3) break;
         snprintf(line, sizeof(line), "|10  \xFB |07%s", c->valuestring);
         fr_line(line);
      }
      fr_set_row(FR_BOTTOM);
      if(sub)
         fr_prompt(T("|08[|14P|08]uzzles  [|14E|08]vidence to police  [|14Q|08]uit: ",
                     "|08[|14P|08] R\x84tsel  [|14E|08] Beweise an Polizei  [|14Q|08]: "));
      else
         fr_prompt(T("|08[|14P|08]uzzles  [|14Q|08]uit: ", "|08[|14P|08] R\x84tsel  [|14Q|08]: "));
      k = fr_wait(sub ? "PEQ\r" : "PQ\r");
      if(k == 'P') { puzzle_menu(); continue; }
      if(k == 'E') { beats_run("submit_evidence"); return; }
      return;
   }
}
