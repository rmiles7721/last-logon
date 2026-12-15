/* player.c - one save file per caller: players/<id>.json.
 * The id comes from od_get_user_id(): DOORDROP.INI USER_KEY / BBSDEV.DRP key,
 * else "<user number>:<name>" from the classic drop files.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ll.h"

LLPlayer g_pl;
static char save_path[400];

static void safe_name(const char *in, char *out, size_t len)
{
   size_t o = 0;
   for(; *in && o + 1 < len; ++in)
   {
      char c = *in;
      if((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')
         out[o++] = c;
      else
         out[o++] = '_';
   }
   out[o] = '\0';
}

static const char *jstr(cJSON *o, const char *k, const char *def)
{
   cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
   return cJSON_IsString(v) ? v->valuestring : def;
}

static long jnum(cJSON *o, const char *k, long def)
{
   cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
   return cJSON_IsNumber(v) ? (long)v->valuedouble : def;
}

int pl_load(const char *dir, const char *id, const char *handle)
{
   char fname[120];
   FILE *f;
   int isnew = 1;
   memset(&g_pl, 0, sizeof(g_pl));
   strncpy(g_pl.id, id, sizeof(g_pl.id) - 1);
   strncpy(g_pl.handle, handle, sizeof(g_pl.handle) - 1);
   safe_name(id, fname, sizeof(fname));
   snprintf(save_path, sizeof(save_path), "%s%s.json", dir, fname);
   if((f = fopen(save_path, "rb")) != NULL)
   {
      long n;
      char *buf;
      fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
      buf = (char *)malloc(n + 1);
      if(buf)
      {
         n = (long)fread(buf, 1, n, f); buf[n] = '\0';
         g_pl.state = cJSON_Parse(buf);
         free(buf);
      }
      fclose(f);
   }
   if(g_pl.state && cJSON_IsObject(g_pl.state))
   {
      isnew = 0;
      g_pl.de = (int)jnum(g_pl.state, "de", 0);
      g_pl.created = jnum(g_pl.state, "created", (long)time(NULL));
      g_pl.last_login = jnum(g_pl.state, "lastLogin", 0);
      g_pl.logins = (int)jnum(g_pl.state, "logins", 0);
      g_pl.interactions = (int)jnum(g_pl.state, "interactions", 0);
      strncpy(g_pl.chapter, jstr(g_pl.state, "chapter", "prologue"), sizeof(g_pl.chapter) - 1);
   }
   else
   {
      if(g_pl.state) cJSON_Delete(g_pl.state);
      g_pl.state = cJSON_CreateObject();
      g_pl.created = (long)time(NULL);
      strcpy(g_pl.chapter, "prologue");
   }
   g_pl.features = cJSON_GetObjectItemCaseSensitive(g_pl.state, "features");
   if(!cJSON_IsArray(g_pl.features))
   {
      cJSON_DeleteItemFromObject(g_pl.state, "features");
      g_pl.features = cJSON_AddArrayToObject(g_pl.state, "features");
   }
   g_pl.beats = cJSON_GetObjectItemCaseSensitive(g_pl.state, "beats");
   if(!cJSON_IsArray(g_pl.beats))
   {
      cJSON_DeleteItemFromObject(g_pl.state, "beats");
      g_pl.beats = cJSON_AddArrayToObject(g_pl.state, "beats");
   }
   return isnew;
}

static void set_num(const char *k, double v)
{
   cJSON *it = cJSON_GetObjectItemCaseSensitive(g_pl.state, k);
   if(it) cJSON_SetNumberValue(it, v); else cJSON_AddNumberToObject(g_pl.state, k, v);
}

static void set_str(const char *k, const char *v)
{
   cJSON_DeleteItemFromObject(g_pl.state, k);
   cJSON_AddStringToObject(g_pl.state, k, v);
}

void pl_save(void)
{
   char tmp[420];
   char *text;
   FILE *f;
   set_str("id", g_pl.id);
   set_str("handle", g_pl.handle);
   set_num("de", g_pl.de);
   set_num("created", (double)g_pl.created);
   set_num("lastLogin", (double)g_pl.last_login);
   set_num("logins", g_pl.logins);
   set_num("interactions", g_pl.interactions);
   set_str("chapter", g_pl.chapter);
   text = cJSON_Print(g_pl.state);
   if(text == NULL) return;
   /* write a temp file, then replace, so a dropped carrier can't leave half a save */
   snprintf(tmp, sizeof(tmp), "%s.tmp", save_path);
   if((f = fopen(tmp, "wb")) != NULL)
   {
      fputs(text, f);
      fclose(f);
      remove(save_path);
      rename(tmp, save_path);
   }
   cJSON_free(text);
}

static int arr_has(cJSON *arr, const char *s)
{
   cJSON *it;
   cJSON_ArrayForEach(it, arr)
      if(cJSON_IsString(it) && strcmp(it->valuestring, s) == 0) return 1;
   return 0;
}

int pl_has_feature(const char *f) { return arr_has(g_pl.features, f); }
void pl_unlock(const char *f) { if(!arr_has(g_pl.features, f)) cJSON_AddItemToArray(g_pl.features, cJSON_CreateString(f)); }
int pl_beat_done(const char *t) { return arr_has(g_pl.beats, t); }
void pl_mark_beat(const char *t) { if(!arr_has(g_pl.beats, t)) cJSON_AddItemToArray(g_pl.beats, cJSON_CreateString(t)); }

/* ---- generic state helpers (Phase 2) ---- */
int pl_int(const char *k, int def)
{
   cJSON *it = cJSON_GetObjectItemCaseSensitive(g_pl.state, k);
   return cJSON_IsNumber(it) ? it->valueint : def;
}
const char *pl_str(const char *k, const char *def)
{
   cJSON *it = cJSON_GetObjectItemCaseSensitive(g_pl.state, k);
   return (cJSON_IsString(it) && it->valuestring[0]) ? it->valuestring : def;
}
void pl_set_int(const char *k, int v) { set_num(k, v); }
void pl_set_str(const char *k, const char *v) { set_str(k, v); }
cJSON *pl_arr(const char *k)
{
   cJSON *a = cJSON_GetObjectItemCaseSensitive(g_pl.state, k);
   if(!cJSON_IsArray(a))
   {
      cJSON_DeleteItemFromObject(g_pl.state, k);
      a = cJSON_AddArrayToObject(g_pl.state, k);
   }
   return a;
}
int pl_arr_has(const char *k, const char *v) { return arr_has(pl_arr(k), v); }
void pl_arr_add(const char *k, const char *v) { cJSON *a = pl_arr(k); if(!arr_has(a, v)) cJSON_AddItemToArray(a, cJSON_CreateString(v)); }
