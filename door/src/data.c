/* data.c - game content converted from the original hjson (tools/convert.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ll.h"

cJSON *g_script, *g_seed, *g_npcs, *g_puzzles, *g_fs, *g_prompts, *g_config, *g_areas;

static cJSON *load_json(const char *dir, const char *name)
{
   char path[300];
   FILE *f;
   long n;
   char *buf;
   cJSON *j;
   snprintf(path, sizeof(path), "%s%s", dir, name);
   if((f = fopen(path, "rb")) == NULL) return NULL;
   fseek(f, 0, SEEK_END);
   n = ftell(f);
   fseek(f, 0, SEEK_SET);
   buf = (char *)malloc(n + 1);
   if(buf == NULL) { fclose(f); return NULL; }
   n = (long)fread(buf, 1, n, f);
   buf[n] = '\0';
   fclose(f);
   j = cJSON_Parse(buf);
   free(buf);
   return j;
}

int data_load(const char *dir)
{
   g_script = load_json(dir, "base-script.json");
   g_seed = load_json(dir, "seed-data.json");
   g_npcs = load_json(dir, "npcs.json");
   g_puzzles = load_json(dir, "puzzles.json");
   g_fs = load_json(dir, "filesystem.json");
   g_prompts = load_json(dir, "ai-prompts.json");
   g_config = load_json(dir, "default.json");
   g_areas = load_json(dir, "message-areas.json");
   return g_script != NULL;
}

/* key, or key+"De" in German when it exists. */
const char *data_str(cJSON *obj, const char *key, int de)
{
   cJSON *v;
   if(obj == NULL) return "";
   if(de)
   {
      char k2[64];
      snprintf(k2, sizeof(k2), "%sDe", key);
      v = cJSON_GetObjectItemCaseSensitive(obj, k2);
      if(cJSON_IsString(v)) return v->valuestring;
   }
   v = cJSON_GetObjectItemCaseSensitive(obj, key);
   return cJSON_IsString(v) ? v->valuestring : "";
}
