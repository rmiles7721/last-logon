/* npc.c - what the original's background scheduler and message bridge do
 * (scheduler.ts, message-bridge.ts), done when the caller logs in and every
 * few minutes while they play, since a door has no server running between
 * calls:
 *   - NPC first-contact mail (npcs.json initialMessages and their triggers)
 *   - NPCs answering the caller's board posts (AI or fallback lines)
 *   - NPC follow-ups in threads the caller joined (max 2 a day, 8 h apart)
 *   - AXIOM's "Where are you?" mail after 48 hours away
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>
#include "ll.h"

char *ai_npc_post(const char *handle, const char *personality, const char *role,
   const char *area, const char *subject, const char *recent);
char *ai_killer_message(const char *reason);

long g_prev_login = 0;      /* last_login before this call (main.c) */

/* ------------------------------------------------------- NPC topic table */
typedef struct { const char *handle; const char *areas[3]; const char *kw; const char *personality; const char *role; } NpcTopic;
static const NpcTopic TOPICS[] = {
   { "NIGHTOWL", { "local.general", "retro.bbs", NULL },
     "night late sleep insomnia midnight community board bbs",
     "Friendly night owl. Been on the BBS for years. Nostalgic about the early days. Talks about other users fondly. Posts late at night. Warm and welcoming.",
     "fellow_user \xE2\x80\x94 longtime BBS regular, night shift worker, always online past midnight" },
   { "BYTE_RUNNER", { "retro.hardware", "retro.software", "local.general" },
     "hardware computer vintage retro commodore amiga modem cpu chip build repair machine",
     "Enthusiastic retro computing nerd. Gets excited about old hardware. Uses lots of exclamation marks. Friendly and helpful. Always working on some restoration project.",
     "fellow_user \xE2\x80\x94 enthusiastic hardware tinkerer, always building or restoring something" },
   { "NEON_PULSE", { "tech.programming", "tech.ai", "local.general" },
     "code programming language rust python javascript ai neural algorithm software linux open source",
     "Bilingual poster from Berlin. Sometimes mixes German words into English posts when excited. Into modern tech but appreciates retro aesthetics.",
     "fellow_user \xE2\x80\x94 Berlin-based programmer, bilingual, bridges old and new tech" },
   { "DARK_MATTER", { "retro.bbs", "local.general", "local.sysop" },
     "philosophy meaning history culture society time memory death change old remember bbs scene",
     "Old-timer who has been on BBSes since the 1990s. Philosophical and sometimes melancholic. Speaks from experience. Has seen many users and boards come and go.",
     "fellow_user \xE2\x80\x94 BBS old-timer, philosophical, seen everything, sometimes eerily perceptive" },
   { "CIRCUIT_JANE", { "retro.software", "tech.programming", "local.general" },
     "game software demo graphics sound music tracker demoscene dos windows mac app",
     "Sporadic poster with dry humor. Retro software expert. Comes and goes unpredictably. Brief, sometimes cryptic responses. Knows obscure software.",
     "fellow_user \xE2\x80\x94 retro software expert, dry humor, posts infrequently but always has something interesting to say" },
};
#define NTOPICS (int)(sizeof(TOPICS) / sizeof(TOPICS[0]))

static const char *FALLBACK[][3] = {
   { "Interesting thread. Been thinking about this a lot lately.", "Couldn't sleep, so I'm reading through these posts. Good stuff.", "Been meaning to chime in on this. Glad someone brought it up." },
   { "Oh man, this is right up my alley! Great topic.", "Just saw this \xE2\x80\x94 reminds me of something I was working on last week.", "Count me in on this discussion!" },
   { "Coole Diskussion! Sorry, cool discussion :)", "This is relevant to something I've been researching.", "Following this thread with interest." },
   { "Some things are worth paying attention to.", "I've seen this pattern before. Years ago, on another board.", "Hmm. Interesting timing for this discussion." },
   { "Filed under: things that make you think.", "Well, that's one way to look at it.", "Not what I expected to read today, but here we are." },
};

static int contains_ci(const char *hay, const char *needle)
{
   size_t n = strlen(needle);
   for(; *hay; ++hay)
      if(strncasecmp(hay, needle, n) == 0) return 1;
   return 0;
}

static int pick_npc(const char *area, const char *text, int hour)
{
   int score[NTOPICS], i, best = -1, order[NTOPICS], n = 0;
   for(i = 0; i < NTOPICS; ++i)
   {
      int a;
      char kw[200], *t;
      score[i] = 0;
      for(a = 0; a < 3; ++a) if(TOPICS[i].areas[a] && !strcmp(TOPICS[i].areas[a], area)) score[i] += 3;
      snprintf(kw, sizeof(kw), "%s", TOPICS[i].kw);
      for(t = strtok(kw, " "); t; t = strtok(NULL, " ")) if(contains_ci(text, t)) ++score[i];
      if(i == 0 && (hour >= 18 || hour < 3)) score[i] += 2;
      if(i == 2 && hour >= 6 && hour <= 14) score[i] += 1;
   }
   for(i = 0; i < NTOPICS; ++i) if(score[i] > 0) order[n++] = i;
   if(n == 0) return 0;     /* NIGHTOWL answers anything */
   /* sort by score, high first */
   {
      int a, b;
      for(a = 0; a < n; ++a) for(b = a + 1; b < n; ++b)
         if(score[order[b]] > score[order[a]]) { int t = order[a]; order[a] = order[b]; order[b] = t; }
   }
   best = order[0];
   if(n > 1 && rand() % 100 < 40) best = order[rand() % (n < 3 ? n : 3)];
   return best;
}

static int hour_of(time_t t) { return localtime(&t)->tm_hour; }

static int npc_should_respond(int hour)
{
   int p = (hour >= 18 || hour < 3) ? 90 : (hour >= 6 && hour < 18) ? 60 : 30;
   return rand() % 100 < p;
}

static const char *base_subject(const char *s)
{
   return strncasecmp(s, "Re: ", 4) == 0 ? s + 4 : s;
}

/* Post an NPC reply to the thread `subject` in `area`, dated `when`. */
static void npc_reply(const char *area, const char *subject, time_t when, int hour)
{
   cJSON *posts = pl_arr("posts"), *p, *np;
   char recent[3000] = "", subj[200], textbuf[400];
   const char *last_body = "";
   int who;
   char *text;
   const char *bs = base_subject(subject);
   /* thread context: last 5 of the caller's/NPC posts in that thread */
   {
      cJSON *list[64]; int n = 0, i;
      cJSON_ArrayForEach(p, posts)
         if(!strcmp(data_str(p, "area", 0), area) && !strcmp(base_subject(data_str(p, "subject", 0)), bs) && n < 64)
            list[n++] = p;
      for(i = n > 5 ? n - 5 : 0; i < n; ++i)
      {
         char one[700];
         snprintf(one, sizeof(one), "[%s]: %.600s\n\n", data_str(list[i], "from", 0), data_str(list[i], "body", 0));
         if(strlen(recent) + strlen(one) < sizeof(recent)) strcat(recent, one);
         last_body = data_str(list[i], "body", 0);
      }
   }
   snprintf(textbuf, sizeof(textbuf), "%s %.300s", subject, last_body);
   who = pick_npc(area, textbuf, hour);
   ll_flush();
   text = ai_npc_post(TOPICS[who].handle, TOPICS[who].personality, TOPICS[who].role, area, subject, recent);
   if(!text || !*text)
   {
      free(text);
      text = (char *)malloc(300);
      if(!text) return;
      snprintf(text, 300, "%s\n\n\xE2\x80\x94 %s", FALLBACK[who][rand() % 3], TOPICS[who].handle);
   }
   snprintf(subj, sizeof(subj), "Re: %s", bs);
   np = cJSON_CreateObject();
   cJSON_AddStringToObject(np, "area", area);
   cJSON_AddStringToObject(np, "from", TOPICS[who].handle);
   cJSON_AddStringToObject(np, "to", "All");
   cJSON_AddStringToObject(np, "subject", subj);
   cJSON_AddStringToObject(np, "body", text);
   cJSON_AddNumberToObject(np, "time", (double)when);
   cJSON_AddBoolToObject(np, "npc", 1);
   cJSON_AddItemToArray(posts, np);
   free(text);
}

/* --------------------------------------------------- NPC first-contact mail */
static void npc_initial_mail(void)
{
   cJSON *npc, *m;
   cJSON_ArrayForEach(npc, cJSON_GetObjectItemCaseSensitive(g_npcs, "npcs"))
   {
      const char *handle = data_str(npc, "handle", 0);
      cJSON_ArrayForEach(m, cJSON_GetObjectItem(npc, "initialMessages"))
      {
         cJSON *t = cJSON_GetObjectItem(m, "trigger");
         const char *type = data_str(t, "type", 0);
         char key[120];
         int fire = 0;
         snprintf(key, sizeof(key), "%s:%.20s", handle, data_str(m, "subject", 0));
         if(!t || pl_arr_has("npcSent", key)) continue;
         if(!strcmp(type, "login_count")) fire = g_pl.logins >= (int)cJSON_GetNumberValue(cJSON_GetObjectItem(t, "min"));
         else if(!strcmp(type, "interaction_count")) fire = g_pl.interactions >= (int)cJSON_GetNumberValue(cJSON_GetObjectItem(t, "min"));
         else if(!strcmp(type, "clue_found")) fire = pl_arr_has("clues", data_str(t, "clue", 0));
         else if(!strcmp(type, "puzzle_solved")) fire = pl_arr_has("puzzles", data_str(t, "puzzle", 0));
         if(!fire) continue;
         mail_send(handle, data_str(m, "subject", 0), data_str(m, "body", g_pl.de));
         pl_arr_add("npcSent", key);
         pl_save();
      }
   }
}

static int story_over(void)
{
   return !strcmp(g_pl.chapter, "chapter5_caught") || !strcmp(g_pl.chapter, "chapter5_escaped")
      || !strcmp(g_pl.chapter, "complete");
}

/* ---------------------------------------------------- AXIOM: where are you? */
static void inactivity_mail(void)
{
   time_t now = time(NULL);
   long hours;
   const char *trigger;
   char *msg;
   if(!g_prev_login || !strcmp(g_pl.chapter, "prologue") || story_over()) return;
   hours = (long)(now - (time_t)g_prev_login) / 3600;
   if(hours < 48) return;
   trigger = hours > 168 ? "long_absence" : hours > 72 ? "medium_absence" : "short_absence";
   ll_flush();
   msg = ai_killer_message(trigger);
   if(!msg)
   {
      const char *en = hours > 168 ? "A week. You left me alone for a WEEK.\n\nI kept your seat warm. I kept everything warm.\n\n\xE2\x80\x94 AXIOM"
         : "You've been quiet. I don't like quiet.\n\nCome back. We're not finished.\n\n\xE2\x80\x94 AXIOM";
      const char *de = hours > 168 ? "Eine Woche. Du hast mich eine WOCHE allein gelassen.\n\nIch habe deinen Platz warm gehalten.\n\n\xE2\x80\x94 AXIOM"
         : "Du warst still. Ich mag keine Stille.\n\nKomm zur\xC3\xBC" "ck. Wir sind nicht fertig.\n\n\xE2\x80\x94 AXIOM";
      mail_send(pl_str("killerAlias", "AXIOM"), g_pl.de ? "Wo bist du?" : "Where are you?", g_pl.de ? de : en);
   }
   else
   {
      mail_send(pl_str("killerAlias", "AXIOM"), g_pl.de ? "Wo bist du?" : "Where are you?", msg);
      free(msg);
   }
   pl_save();
}

/* ------------------------------------------------------ board activity tick */
static void board_activity(int at_login)
{
   cJSON *posts = pl_arr("posts"), *p;
   time_t now = time(NULL);
   long last_npc = (long)pl_int("lastNpcReply", 0);
   int answered = 0;
   if(!strcmp(g_pl.chapter, "prologue") || story_over()) return;
   /* replies to the caller's own posts: each post gets one chance, when it
    * is at least 3 minutes old (the original checks every 3 minutes) */
   {
      cJSON *todo[32]; int n = 0, i;
      cJSON_ArrayForEach(p, posts)
      {
         time_t t = (time_t)cJSON_GetNumberValue(cJSON_GetObjectItem(p, "time"));
         if(cJSON_IsTrue(cJSON_GetObjectItem(p, "npc")) || cJSON_IsTrue(cJSON_GetObjectItem(p, "npcChecked"))) continue;
         if(now - t < 180) continue;
         if(n < 32) todo[n++] = p;
      }
      for(i = n - 1; i >= 0; --i)        /* newest first, like the original */
      {
         time_t t = (time_t)cJSON_GetNumberValue(cJSON_GetObjectItem(todo[i], "time"));
         cJSON_AddBoolToObject(todo[i], "npcChecked", 1);
         if(answered) continue;
         if(!at_login && last_npc && now - last_npc < 15 * 60) continue;      /* cooldown */
         if(!npc_should_respond(hour_of(t))) continue;
         {
            time_t when = t + 180 + rand() % 1500;
            if(when > now) when = now;
            npc_reply(data_str(todo[i], "area", 0), data_str(todo[i], "subject", 0), when, hour_of(t));
            pl_set_int("lastNpcReply", (int)now);
            answered = 1;
         }
      }
   }
   /* follow-ups: threads with 2+ posts in the last 48 h that the caller joined */
   {
      cJSON *fu = pl_arr("npcFollowUps");
      int today = 0;
      time_t lastfu = 0;
      char tday[16], d2[16];
      cJSON *x;
      strftime(tday, sizeof(tday), "%Y-%m-%d", localtime(&now));
      cJSON_ArrayForEach(x, fu)
      {
         time_t ft = (time_t)cJSON_GetNumberValue(x);
         strftime(d2, sizeof(d2), "%Y-%m-%d", localtime(&ft));
         if(!strcmp(d2, tday)) ++today;
         if(ft > lastfu) lastfu = ft;
      }
      if(today < 2 && (!lastfu || now - lastfu >= 8 * 3600))
      {
         /* candidate threads */
         const char *ta[32], *ts[32]; int cnt[32], mine[32], nt = 0, i;
         cJSON_ArrayForEach(p, posts)
         {
            time_t t = (time_t)cJSON_GetNumberValue(cJSON_GetObjectItem(p, "time"));
            const char *a = data_str(p, "area", 0), *s = base_subject(data_str(p, "subject", 0));
            if(now - t > 48 * 3600) continue;
            for(i = 0; i < nt; ++i) if(!strcmp(ta[i], a) && !strcmp(ts[i], s)) break;
            if(i == nt) { if(nt >= 32) continue; ta[nt] = a; ts[nt] = s; cnt[nt] = 0; mine[nt] = 0; ++nt; }
            ++cnt[i];
            if(!cJSON_IsTrue(cJSON_GetObjectItem(p, "npc"))) mine[i] = 1;
         }
         {
            int cand[32], nc = 0;
            for(i = 0; i < nt; ++i) if(cnt[i] >= 2 && mine[i]) cand[nc++] = i;
            if(nc && !answered)
            {
               int c = cand[rand() % nc];
               npc_reply(ta[c], ts[c], now, hour_of(now));
               cJSON_AddItemToArray(fu, cJSON_CreateNumber((double)now));
               while(cJSON_GetArraySize(fu) > 10) cJSON_DeleteItemFromArray(fu, 0);
            }
         }
      }
   }
   pl_save();
}

/* Called at login (after the call is counted) and from the main menu. */
void npc_tick(int at_login)
{
   static time_t last = 0;
   time_t now = time(NULL);
   if(!at_login && last && now - last < 180) { npc_initial_mail(); return; }
   last = now;
   srand((unsigned)now ^ (unsigned)g_pl.logins * 7919u);
   if(at_login) inactivity_mail();
   npc_initial_mail();
   board_activity(at_login);
}
