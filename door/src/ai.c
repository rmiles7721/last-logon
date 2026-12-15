/* ai.c - the killer persona (and later NPCs) on Google Gemini, with a
 * scripted fallback when no key is set or the call fails.
 *
 * lastlogon.cfg (next to the exe):
 *   provider = gemini          (or: none)
 *   model = gemini-3.7-flash
 *   fallback_model = gemini-3.1-flash-lite
 *   api_key =                  (blank: read api_key from key_file)
 *   key_file = c:\mystic\doors\aichat\aichat.cfg
 *   timeout = 30
 * The key is only ever sent to generativelanguage.googleapis.com in the
 * x-goog-api-key header. It is never shown or written anywhere else.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include "ll.h"

char *http_post_json(const char *host, const char *path, const char *headers,
   const char *body, int timeout_s, int *status);

static char cfg_provider[32] = "gemini";
static char cfg_model[64] = "gemini-3.7-flash";
static char cfg_fallback[64] = "gemini-3.1-flash-lite";
static char cfg_key[256] = "";
static int cfg_timeout = 30;

static void trim(char *s)
{
   char *p = s;
   size_t n;
   while(*p == ' ' || *p == '\t') ++p;
   if(p != s) memmove(s, p, strlen(p) + 1);
   n = strlen(s);
   while(n && (s[n-1] == '\r' || s[n-1] == '\n' || s[n-1] == ' ' || s[n-1] == '\t')) s[--n] = '\0';
}

static int read_kv(const char *path, const char *want, char *out, size_t outlen)
{
   FILE *f = fopen(path, "r");
   char line[512];
   int found = 0;
   if(!f) return 0;
   while(fgets(line, sizeof(line), f))
   {
      char *eq;
      trim(line);
      if(line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
      if((eq = strchr(line, '=')) == NULL) continue;
      *eq = '\0';
      trim(line);
      if(strcasecmp(line, want) == 0)
      {
         char *v = eq + 1;
         trim(v);
         strncpy(out, v, outlen - 1);
         out[outlen - 1] = '\0';
         found = 1;
      }
   }
   fclose(f);
   return found;
}

void ai_init(const char *cfgpath)
{
   char keyfile[300] = "", t[32] = "";
   read_kv(cfgpath, "provider", cfg_provider, sizeof(cfg_provider));
   read_kv(cfgpath, "model", cfg_model, sizeof(cfg_model));
   read_kv(cfgpath, "fallback_model", cfg_fallback, sizeof(cfg_fallback));
   read_kv(cfgpath, "api_key", cfg_key, sizeof(cfg_key));
   if(read_kv(cfgpath, "timeout", t, sizeof(t))) cfg_timeout = atoi(t) > 0 ? atoi(t) : 30;
   if(!cfg_key[0] && read_kv(cfgpath, "key_file", keyfile, sizeof(keyfile)) && keyfile[0])
      read_kv(keyfile, "api_key", cfg_key, sizeof(cfg_key));
}

int ai_available(void)
{
   return strcasecmp(cfg_provider, "gemini") == 0 && cfg_key[0] && cfg_model[0];
}

/* ------------------------------------------------------------------ calls */
/* history: cJSON array of {role:"user"|"assistant", text}. Returns malloc'd text or NULL. */
static char *gemini(const char *model, const char *system, cJSON *history, const char *user, int json_out, int maxtok)
{
   cJSON *req = cJSON_CreateObject(), *contents, *it, *sys, *gc;
   char path[200], headers[400], *body, *resp, *result = NULL;
   int status = 0;
   if(system && *system)
   {
      sys = cJSON_AddObjectToObject(req, "systemInstruction");
      it = cJSON_AddArrayToObject(sys, "parts");
      { cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "text", system); cJSON_AddItemToArray(it, p); }
   }
   contents = cJSON_AddArrayToObject(req, "contents");
   if(history)
   {
      cJSON *h;
      cJSON_ArrayForEach(h, history)
      {
         const char *role = data_str(h, "role", 0), *txt = data_str(h, "text", 0);
         cJSON *c = cJSON_CreateObject(), *parts, *p;
         cJSON_AddStringToObject(c, "role", strcmp(role, "assistant") == 0 ? "model" : "user");
         parts = cJSON_AddArrayToObject(c, "parts");
         p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "text", txt); cJSON_AddItemToArray(parts, p);
         cJSON_AddItemToArray(contents, c);
      }
   }
   {
      cJSON *c = cJSON_CreateObject(), *parts, *p;
      cJSON_AddStringToObject(c, "role", "user");
      parts = cJSON_AddArrayToObject(c, "parts");
      p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "text", user); cJSON_AddItemToArray(parts, p);
      cJSON_AddItemToArray(contents, c);
   }
   gc = cJSON_AddObjectToObject(req, "generationConfig");
   cJSON_AddNumberToObject(gc, "maxOutputTokens", maxtok);
   cJSON_AddNumberToObject(gc, "temperature", 0.9);
   if(json_out) cJSON_AddStringToObject(gc, "responseMimeType", "application/json");
   body = cJSON_PrintUnformatted(req);
   cJSON_Delete(req);
   if(!body) return NULL;
   snprintf(path, sizeof(path), "/v1beta/models/%s:generateContent", model);
   snprintf(headers, sizeof(headers), "Content-Type: application/json\r\nx-goog-api-key: %s\r\n", cfg_key);
   {
      unsigned long t0 = ll_ms();
      resp = http_post_json("generativelanguage.googleapis.com", path, headers, body, cfg_timeout, &status);
      ll_log("ai %s: HTTP %d, %lu ms, %u bytes sent, %u bytes back", model, status, ll_ms() - t0,
         (unsigned)strlen(body), resp ? (unsigned)strlen(resp) : 0u);
   }
   memset(headers, 0, sizeof(headers));
   cJSON_free(body);
   if(resp && status == 200)
   {
      cJSON *j = cJSON_Parse(resp), *cand, *parts;
      cand = j ? cJSON_GetArrayItem(cJSON_GetObjectItem(j, "candidates"), 0) : NULL;
      parts = cand ? cJSON_GetObjectItem(cJSON_GetObjectItem(cand, "content"), "parts") : NULL;
      if(parts)
      {
         size_t tot = 0; cJSON *p;
         cJSON_ArrayForEach(p, parts) { const char *t = data_str(p, "text", 0); tot += strlen(t); }
         result = (char *)malloc(tot + 1);
         if(result)
         {
            result[0] = '\0';
            cJSON_ArrayForEach(p, parts) strcat(result, data_str(p, "text", 0));
         }
      }
      if(j) cJSON_Delete(j);
   }
   free(resp);
   return result;
}

static char *call_ai(const char *system, cJSON *history, const char *user, int json_out, int maxtok)
{
   char *r;
   if(!ai_available()) { ll_log("ai off (no key or provider none): scripted reply"); return NULL; }
   r = gemini(cfg_model, system, history, user, json_out, maxtok);
   if(!r && cfg_fallback[0] && strcmp(cfg_fallback, cfg_model) != 0)
      r = gemini(cfg_fallback, system, history, user, json_out, maxtok);
   return r;
}

/* --------------------------------------------------------- killer prompt */
static void join_arr(cJSON *a, char *out, size_t len, const char *none)
{
   cJSON *it; out[0] = '\0';
   cJSON_ArrayForEach(it, a)
      if(cJSON_IsString(it))
      {
         if(out[0]) strncat(out, ", ", len - strlen(out) - 1);
         strncat(out, it->valuestring, len - strlen(out) - 1);
      }
   if(!out[0]) strncpy(out, none, len - 1);
}

static char *interpolate(const char *tpl, const char *keys[], const char *vals[], int n)
{
   size_t cap = strlen(tpl) * 2 + 4096, o = 0;
   char *out = (char *)malloc(cap);
   const char *p = tpl;
   if(!out) return NULL;
   while(*p)
   {
      if(*p == '{')
      {
         int i, hit = 0;
         for(i = 0; i < n; ++i)
         {
            size_t kl = strlen(keys[i]);
            if(strncmp(p + 1, keys[i], kl) == 0 && p[1 + kl] == '}')
            {
               size_t vl = strlen(vals[i]);
               if(o + vl + 1 >= cap) { cap = (o + vl) * 2 + 64; out = (char *)realloc(out, cap); }
               memcpy(out + o, vals[i], vl); o += vl; p += kl + 2; hit = 1; break;
            }
         }
         if(hit) continue;
      }
      if(o + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
      out[o++] = *p++;
   }
   out[o] = '\0';
   return out;
}

char *ai_killer_system(void)
{
   char clues[1024], puzzles[1024], feats[1024], trust[16], susp[16], sess[16];
   const char *keys[] = { "killerAlias", "currentMood", "chapter", "language", "cluesFound", "puzzlesSolved",
      "killerTrust", "suspicionLevel", "totalSessions", "unlockedFeatures", "storySummary", "activeNPCs" };
   const char *vals[12];
   char *base, *full;
   cJSON *pers = cJSON_GetObjectItem(cJSON_GetObjectItem(g_script, "killer"), "personality"), *t;
   size_t len;
   join_arr(cJSON_GetObjectItem(g_pl.state, "clues"), clues, sizeof(clues), "none");
   join_arr(cJSON_GetObjectItem(g_pl.state, "puzzles"), puzzles, sizeof(puzzles), "none");
   join_arr(g_pl.features, feats, sizeof(feats), "basic");
   snprintf(trust, sizeof(trust), "%d", pl_int("killerTrust", 0));
   snprintf(susp, sizeof(susp), "%d", pl_int("suspicion", 0));
   snprintf(sess, sizeof(sess), "%d", g_pl.logins);
   vals[0] = pl_str("killerAlias", "AXIOM"); vals[1] = pl_str("killerMood", "charming");
   vals[2] = g_pl.chapter; vals[3] = g_pl.de ? "German" : "English";
   vals[4] = clues; vals[5] = puzzles; vals[6] = trust; vals[7] = susp; vals[8] = sess; vals[9] = feats;
   vals[10] = pl_str("summary", "No interactions yet.");
   vals[11] = "NIGHTOWL (regular user), BYTE_RUNNER (regular user), DARK_MATTER (old-timer), NEON_PULSE, CIRCUIT_JANE";
   base = interpolate(data_str(g_prompts, "killerSystemPrompt", 0), keys, vals, 12);
   if(!base) return NULL;
   len = strlen(base) + 4096;
   full = (char *)malloc(len);
   if(!full) return base;
   strcpy(full, base);
   free(base);
   if(pers)
   {
      char traits[512];
      join_arr(cJSON_GetObjectItem(pers, "traits"), traits, sizeof(traits), "");
      strcat(full, "\n\n## Personality Traits\n"); strcat(full, traits);
      t = cJSON_GetObjectItem(pers, "motivation");
      if(cJSON_IsString(t)) { strcat(full, "\n\n## Motivation\n"); strncat(full, t->valuestring, 1000); }
      t = cJSON_GetObjectItem(pers, "communication");
      if(cJSON_IsString(t)) { strcat(full, "\n\n## Communication Style\n"); strncat(full, t->valuestring, 1000); }
   }
   strcat(full, "\n\nThe player is a caller on a real BBS, playing this as a door game. Their BBS handle is ");
   strncat(full, g_pl.handle, 40);
   strcat(full, ". Never ask for or repeat real-world personal information.");
   return full;
}

/* Scripted lines when there is no AI (or it failed). */
static const char *FALLBACK_EN[] = {
   "|15Interesting.|08 You type like someone who thinks they're being careful.",
   "|07I read every word you send me, you know. |08Every. Word.",
   "|12Patience.|07 The board reveals itself to those who look.",
   "|07Hm. |08Not what I expected from you. Try again.",
   "|11You're still here.|07 Good. Most of them stop logging on.",
   "|07I'm busy right now. |08Read the bulletins. Then we'll talk."
};
static const char *FALLBACK_DE[] = {
   "|15Interessant.|08 Du tippst wie jemand, der glaubt, vorsichtig zu sein.",
   "|07Ich lese jedes Wort, das du mir schickst. |08Jedes. Wort.",
   "|12Geduld.|07 Das Board offenbart sich denen, die hinsehen.",
   "|07Hm. |08Nicht das, was ich von dir erwartet habe. Versuch es nochmal.",
   "|11Du bist noch da.|07 Gut. Die meisten loggen sich irgendwann nicht mehr ein.",
   "|07Ich bin gerade beschaeftigt. |08Lies die Bulletins. Dann reden wir."
};

const char *ai_fallback_line(void)
{
   int i = (int)(time(NULL) % 6);
   return g_pl.de ? FALLBACK_DE[i] : FALLBACK_EN[i];
}

/* The killer's chat reply. Fills a JSON object with text/mood/deltas. */
cJSON *ai_killer_reply(const char *player_text)
{
   char *system, *full, *raw;
   cJSON *conv = cJSON_GetObjectItem(g_pl.state, "convo"), *hist, *it, *res = NULL;
   int n, start, i = 0;
   system = ai_killer_system();
   if(!system) return NULL;
   full = (char *)malloc(strlen(system) + 1200);
   if(!full) { free(system); return NULL; }
   strcpy(full, system);
   free(system);
   {
      /* puzzles the player may be discussing (buildPendingPuzzlesPrompt) */
      static const char *ORDER[] = { "prologue", "chapter1", "chapter2", "chapter3", "chapter4", NULL };
      int cur = 0, i, any = 0;
      cJSON *p;
      for(i = 0; ORDER[i]; ++i) if(!strcmp(ORDER[i], g_pl.chapter)) cur = i;
      if(!strncmp(g_pl.chapter, "chapter5", 8)) cur = 4;
      cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(g_puzzles, "puzzles"))
      {
         const char *tag = data_str(p, "tag", 0), *pc = data_str(p, "chapter", 0);
         int pi = 99;
         char tok[300], ans[300], ln[700];
         for(i = 0; ORDER[i]; ++i) if(!strcmp(ORDER[i], pc)) pi = i;
         if(pi > cur || pl_arr_has("puzzles", tag)) continue;
         if(!any)
         {
            char *nf = (char *)realloc(full, strlen(full) + 2000);
            if(!nf) break;
            full = nf;
            strcat(full, "\n\n## Player Discoveries (Puzzle Recognition)\nIf the player mentions something that shows they decoded or discovered one of these,\n"
               "include \"puzzleSolved\": \"<tag>\" in your JSON response. React in character.\n\n");
            any = 1;
         }
         join_arr(cJSON_GetObjectItem(p, "fuzzyTokens"), tok, sizeof(tok), "");
         {
            cJSON *a = cJSON_GetObjectItem(p, "answers"), *x; int n = 0;
            ans[0] = '\0';
            cJSON_ArrayForEach(x, a) if(cJSON_IsString(x) && n++ < 3)
            { if(ans[0]) strncat(ans, ", ", sizeof(ans) - strlen(ans) - 1); strncat(ans, x->valuestring, sizeof(ans) - strlen(ans) - 1); }
         }
         snprintf(ln, sizeof(ln), "- %s: Key tokens: [%s]%s%s%s\n", tag, tok, ans[0] ? " Answers: [" : "", ans, ans[0] ? "]" : "");
         {
            char *nf = (char *)realloc(full, strlen(full) + strlen(ln) + 1400);
            if(!nf) break;
            full = nf;
            strcat(full, ln);
         }
      }
   }
   strcat(full, "\n\n## Response Format\nYou MUST respond with a JSON object (and nothing else) containing:\n"
      "- \"text\": your reply (1-4 lines, max 76 chars per line, may use BBS pipe codes, \\n between lines)\n"
      "- \"mood\": one of charming, playful, condescending, irritated, threatening, impressed, manic\n"
      "- \"trustDelta\": optional number -20..20\n- \"suspicionDelta\": optional number -20..20\n"
      "- \"puzzleSolved\": optional puzzle tag if the player's message shows they decoded/discovered a puzzle answer\n"
      "Example: {\"text\": \"|15Well well well... you're still here.|08\\nI respect persistence.\", \"mood\": \"impressed\", \"trustDelta\": 5}");
   /* last 15 messages of history */
   hist = cJSON_CreateArray();
   n = cJSON_GetArraySize(conv);
   start = n > 15 ? n - 15 : 0;
   cJSON_ArrayForEach(it, conv) { if(i++ >= start) cJSON_AddItemToArray(hist, cJSON_Duplicate(it, 1)); }
   raw = call_ai(full, hist, player_text, 1, 600);
   cJSON_Delete(hist);
   free(full);
   if(raw)
   {
      char *s = strchr(raw, '{'), *e = strrchr(raw, '}');
      if(s && e && e > s) { e[1] = '\0'; res = cJSON_Parse(s); }
      if(!res || !cJSON_IsString(cJSON_GetObjectItem(res, "text")))
      {
         if(res) cJSON_Delete(res);
         res = cJSON_CreateObject();
         cJSON_AddStringToObject(res, "text", raw);
      }
      free(raw);
   }
   return res;
}

/* A short unprompted message from the killer (mail, chapter changes...). */
char *ai_killer_message(const char *reason)
{
   char *system = ai_killer_system(), *r, prompt[600];
   if(!system) return NULL;
   snprintf(prompt, sizeof(prompt), g_pl.de
      ? "Schreibe eine kurze, beunruhigende Mail an den Spieler. Grund: %s. Maximal 6 Zeilen, je hoechstens 70 Zeichen. Nur der Text, ohne Betreff. Unterschreibe als %s."
      : "Write a short, unsettling mail to the player. Reason: %s. At most 6 lines of at most 70 chars. Only the body text, no subject. Sign as %s.",
      reason, pl_str("killerAlias", "AXIOM"));
   r = call_ai(system, NULL, prompt, 0, 400);
   free(system);
   return r;
}

/* An NPC's reply on a public board (ai-engine.ts generateNPCPost).
 * recent: "[FROM]: body" lines of the thread. Returns malloc'd text or NULL. */
char *ai_npc_post(const char *handle, const char *personality, const char *role,
   const char *area, const char *subject, const char *recent)
{
   const char *keys[] = { "npcHandle", "npcPersonality", "npcRole", "areaTag", "threadSubject",
      "recentMessages", "chapter", "language", "playerHandle" };
   const char *vals[9];
   char *system, *r, prompt[400];
   vals[0] = handle; vals[1] = personality; vals[2] = role; vals[3] = area; vals[4] = subject;
   vals[5] = recent; vals[6] = g_pl.chapter; vals[7] = g_pl.de ? "German" : "English"; vals[8] = g_pl.handle;
   system = interpolate(data_str(g_prompts, "npcBoardPostPrompt", 0), keys, vals, 9);
   if(!system) return NULL;
   snprintf(prompt, sizeof(prompt), g_pl.de
      ? "Schreibe eine kurze Antwort als %s auf den Thread \"%s\" im %s Board."
      : "Write a short reply as %s to the thread \"%s\" in the %s board.", handle, subject, area);
   r = call_ai(system, NULL, prompt, 0, 300);
   free(system);
   return r;
}

/* evaluateFreeFormAnswer: {correct, feedback, partialCredit} or NULL */
cJSON *ai_evaluate_answer(const char *tag, const char *type, const char *answer)
{
   const char *keys[] = { "puzzleTag", "puzzleType", "answerCriteria", "playerAnswer", "language", "storyContext", "killerAlias" };
   const char *vals[7];
   char crit[1200], clues[900], *prompt, *raw;
   cJSON *res = NULL;
   join_arr(cJSON_GetObjectItem(g_pl.state, "clues"), clues, sizeof(clues), "none");
   snprintf(crit, sizeof(crit), "Based on the story context and clues found: %s", clues);
   vals[0] = tag; vals[1] = type; vals[2] = crit; vals[3] = answer; vals[4] = g_pl.de ? "German" : "English";
   vals[5] = pl_str("summary", "No interactions yet."); vals[6] = pl_str("killerAlias", "AXIOM");
   prompt = interpolate(data_str(g_prompts, "evaluateAnswerPrompt", 0), keys, vals, 7);
   if(!prompt) return NULL;
   raw = call_ai(NULL, NULL, prompt, 1, 300);
   free(prompt);
   if(raw)
   {
      char *s = strchr(raw, '{'), *e = strrchr(raw, '}');
      if(s && e && e > s) { e[1] = '\0'; res = cJSON_Parse(s); }
      free(raw);
   }
   return res;
}

/* generatePuzzleHint */
char *ai_puzzle_hint(const char *tag, const char *description, int attempts, int hints)
{
   const char *keys[] = { "puzzleTag", "puzzleDescription", "attempts", "hintsUsed", "language", "killerAlias" };
   const char *vals[6];
   char a[16], h[16], *prompt, *r;
   snprintf(a, sizeof(a), "%d", attempts); snprintf(h, sizeof(h), "%d", hints);
   vals[0] = tag; vals[1] = description; vals[2] = a; vals[3] = h; vals[4] = g_pl.de ? "German" : "English";
   vals[5] = pl_str("killerAlias", "AXIOM");
   prompt = interpolate(data_str(g_prompts, "puzzleHintPrompt", 0), keys, vals, 6);
   if(!prompt) return NULL;
   r = call_ai(NULL, NULL, prompt, 0, 200);
   free(prompt);
   return r;
}
