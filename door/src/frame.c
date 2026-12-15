/* frame.c - port of the original ScreenFrame: double-line border around the
 * whole screen (40, 80 or 132+ columns, 24+ rows), breadcrumb in the top
 * border, hotkey bar in the bottom border, content inside with 1 space margin.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ll.h"

/* CP437 double-line box characters */
#define D_TL "\xC9"
#define D_TR "\xBB"
#define D_BL "\xC8"
#define D_BR "\xBC"
#define D_H  "\xCD"
#define D_V  "\xBA"

#define C_BORDER 3      /* dark cyan */
#define C_CRUMB 11
#define C_SEP 8
#define C_BRACKET 8
#define C_KEY 15
#define C_LABEL 7

static int row = FR_TOP;
static int mail = 0;
static char crumb_a[48], crumb_b[48];

static void hline(int n)
{
   char buf[208];
   if(n <= 0) return;
   if(n > 207) n = 207;
   memset(buf, 0xCD, n);
   buf[n] = '\0';
   ll_str(buf);
}

static void draw_top(void)
{
   int used, room = g_cols - 6 - (mail ? 8 : 0);
   if((int)strlen(crumb_a) > room) crumb_a[room > 0 ? room : 0] = '\0';
   if(crumb_b[0] && (int)(strlen(crumb_a) + 3 + strlen(crumb_b)) > room)
   {
      int left = room - (int)strlen(crumb_a) - 3;
      if(left < 4) crumb_b[0] = '\0'; else crumb_b[left] = '\0';
   }
   ll_goto(1, 1);
   ll_color(C_BORDER, 0);
   ll_str(D_TL D_H " ");
   ll_color(C_CRUMB, 0);
   ll_str(crumb_a);
   used = 4 + (int)strlen(crumb_a);
   if(crumb_b[0])
   {
      ll_color(C_SEP, 0);
      ll_str(" > ");
      ll_color(C_CRUMB, 0);
      ll_str(crumb_b);
      used += 3 + (int)strlen(crumb_b);
   }
   ll_str(" ");
   ++used;
   ll_color(C_BORDER, 0);
   if(mail)
   {
      hline(g_cols - used - 1 - 8);
      ll_color(14, 0);
      ll_str(" \x0F");
      ll_color(15, 0);
      ll_str(" MAIL ");
      ll_color(C_BORDER, 0);
   }
   else
      hline(g_cols - used - 1);
   ll_str(D_TR);
}

static int keys_len(const LLHotkey *keys, int nkeys, int labels)
{
   int i, n = 0;
   for(i = 0; i < nkeys; ++i)
      n += (i ? 3 : 0) + 2 + (int)strlen(keys[i].key) + (labels ? (int)strlen(keys[i].label) : 0);
   return n;
}

static void draw_bottom(const LLHotkey *keys, int nkeys)
{
   int i, used = 3, labels = 1, room = g_cols - 6;
   ll_goto(g_rows, 1);
   ll_color(C_BORDER, 0);
   ll_str(D_BL D_H);
   /* Narrow screens: drop the labels, then keys, until the bar fits. */
   if(keys_len(keys, nkeys, 1) > room) labels = 0;
   while(nkeys > 0 && keys_len(keys, nkeys, labels) > room) --nkeys;
   if(nkeys > 0)
   {
      ll_str(" ");
      ++used;
      for(i = 0; i < nkeys; ++i)
      {
         if(i)
         {
            ll_color(C_BORDER, 0);
            ll_str(" " D_H " ");
            used += 3;
         }
         ll_color(C_BRACKET, 0); ll_str("[");
         ll_color(C_KEY, 0); ll_str(keys[i].key);
         ll_color(C_BRACKET, 0); ll_str("]");
         used += 2 + (int)strlen(keys[i].key);
         if(labels)
         {
            ll_color(C_LABEL, 0); ll_str(keys[i].label);
            used += (int)strlen(keys[i].label);
         }
      }
      ll_str(" ");
      ++used;
      ll_color(C_BORDER, 0);
   }
   /* Leave the last column of the last row empty: writing there scrolls many terminals. */
   hline(g_cols - used - 1);
}

void fr_refresh(const char *a, const char *b, const LLHotkey *keys, int nkeys)
{
   int r;
   strncpy(crumb_a, a ? a : "", sizeof(crumb_a) - 1);
   strncpy(crumb_b, b ? b : "", sizeof(crumb_b) - 1);
   ll_color(7, 0);
   ll_cls();
   ll_color(C_BORDER, 0);
   for(r = 2; r < g_rows; ++r)
   {
      ll_goto(r, 1); ll_str(D_V);
      ll_goto(r, g_cols); ll_str(D_V);
   }
   draw_top();
   draw_bottom(keys, nkeys);
   ll_color(7, 0);
   row = FR_TOP;
}

void fr_set_mail(int on)
{
   if(on != mail) { mail = on; draw_top(); }
}

int fr_row(void) { return row; }
void fr_set_row(int r) { row = r; }
int fr_remaining(void) { return FR_BOTTOM - row + 1; }

/* Copy at most `width` visible characters (pipe codes don't count). */
static void clip(const char *in, char *out, size_t outlen, int width)
{
   size_t o = 0;
   int vis = 0;
   while(*in && o + 1 < outlen)
   {
      if(in[0] == '|' && in[1] >= '0' && in[1] <= '9' && in[2] >= '0' && in[2] <= '9')
      {
         if(o + 4 >= outlen) break;
         out[o++] = *in++; out[o++] = *in++; out[o++] = *in++;
         continue;
      }
      if(vis >= width) break;
      out[o++] = *in++;
      ++vis;
   }
   out[o] = '\0';
}

static int type_ms = 0;   /* > 0: fr_line types its text out (fr_text_block_typed) */

void fr_line(const char *pipetext)
{
   char buf[1200];
   if(row > FR_BOTTOM) return;
   clip(pipetext, buf, sizeof(buf), FR_WIDTH);
   ll_goto(row, FR_LEFT);
   ll_color(7, 0);
   if(type_ms > 0) { fx_type(buf, type_ms); fx_pause(120); }
   else ll_pipe(buf);
   ll_color(7, 0);
   ++row;
}

void fr_uline(const char *utf8)
{
   char buf[1024];
   ll_utf8_to_cp437(utf8, buf, sizeof(buf));
   fr_line(buf);
}

void fr_skip(void) { if(row <= FR_BOTTOM) ++row; }

void fr_center(const char *pipetext)
{
   char buf[1200];
   int pad = (FR_WIDTH - ll_pipe_len(pipetext)) / 2;
   if(pad < 0) pad = 0;
   memset(buf, ' ', pad);
   buf[pad] = '\0';
   strncat(buf, pipetext, sizeof(buf) - pad - 1);
   fr_line(buf);
}

/* Art is up to 76 columns, centred by its widest line. On narrow screens art/<name>.c40.ans is used
 * when it exists (36 wide), otherwise nothing is drawn (callers fall back to
 * text). */
int fr_art(const char *name)
{
   char path[260], line[1024], pad[100] = "";
   FILE *f;
   int used = 0, indent = 0;
   const char sep =
#ifdef ODPLAT_WIN32
      '\\';
#else
      '/';
#endif
   if(LL_NARROW)
   {
      char base[200];
      const char *dot = strrchr(name, '.');
      size_t bl = dot ? (size_t)(dot - name) : strlen(name);
      if(bl >= sizeof(base)) bl = sizeof(base) - 1;
      memcpy(base, name, bl); base[bl] = '\0';
      snprintf(path, sizeof(path), "art%c%s.c40.ans", sep, base);
   }
   else
   {
      snprintf(path, sizeof(path), "art%c%s", sep, name);
   }
   if((f = fopen(path, "rb")) == NULL) return 0;
   if(!LL_NARROW)
   {
      /* centre the art by its widest line */
      int w = 0;
      while(fgets(line, sizeof(line), f) != NULL)
      {
         size_t n = strlen(line);
         while(n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = '\0';
         if(ll_pipe_len(line) > w) w = ll_pipe_len(line);
      }
      rewind(f);
      indent = (FR_WIDTH - w) / 2;
      if(indent < 0) indent = 0;
      if(indent > 98) indent = 98;
      memset(pad, ' ', indent); pad[indent] = '\0';
   }
   while(fgets(line, sizeof(line), f) != NULL && fr_remaining() > 0)
   {
      size_t n = strlen(line);
      char out[1200];
      while(n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = '\0';
      snprintf(out, sizeof(out), "%s%s", pad, line);
      fr_line(out);
      ++used;
   }
   fclose(f);
   return used;
}

/* A line made only of one repeated drawing character (====, ----, ─── ...):
 * cut it to the width instead of wrapping it. */
static int is_rule(const char *p)
{
   unsigned char c = 0;
   int n = 0;
   for(; *p && *p != '\n'; ++p)
   {
      if(p[0] == '|' && p[1] >= '0' && p[1] <= '9' && p[2] >= '0' && p[2] <= '9') { p += 2; continue; }
      if(*p == ' ') continue;
      if(!c) c = (unsigned char)*p;
      else if((unsigned char)*p != c) return 0;
      ++n;
   }
   return n >= 8 && (c == '=' || c == '-' || c == '*' || c == '~' || c == '_' || c >= 0xB0);
}

/* Multi-line UTF-8 text (\n separated) with pipe codes, wrapped at the
 * content width. A colour code carries over to the next line. */
void fr_text_block(const char *utf8)
{
   char buf[8192];
   char *p, *nl;
   ll_utf8_to_cp437(utf8, buf, sizeof(buf));
   /* Text written for 76 columns has hard breaks at full lines; on narrower
    * screens join a long line with the next one so the words reflow. */
   if(FR_WIDTH < 76)
   {
      char *q = buf;
      while((q = strchr(q, '\n')) != NULL)
      {
         char *ls = q;
         int vis = 0;
         while(ls > buf && ls[-1] != '\n') --ls;
         { char save = *q; *q = '\0'; vis = ll_pipe_len(ls); *q = save; }
         {
            /* first visible character of this line and of the next one */
            const char *a = ls, *b = q + 1;
            while(a[0] == '|' && a[1] >= '0' && a[1] <= '9' && a[2] >= '0' && a[2] <= '9') a += 3;
            while(b[0] == '|' && b[1] >= '0' && b[1] <= '9' && b[2] >= '0' && b[2] <= '9') b += 3;
            if(vis > FR_WIDTH && !is_rule(ls) && *b && *b != '\n' && *b != ' ' && *b != '-' && *b != '=' && *b != '>' && *a != '>') *q = ' ';
         }
         ++q;
      }
   }
   p = buf;
   for(;;)
   {
      nl = strchr(p, '\n');
      if(nl) *nl = '\0';
      while(ll_pipe_len(p) > FR_WIDTH && !is_rule(p))
      {
         /* wrap at the last space that keeps the visible part in width */
         char *s = p, *cut = NULL;
         int vis = 0;
         while(*s && vis <= FR_WIDTH)
         {
            if(s[0] == '|' && s[1] >= '0' && s[1] <= '9' && s[2] >= '0' && s[2] <= '9') { s += 3; continue; }
            if(*s == ' ') cut = s;
            ++vis; ++s;
         }
         if(cut == NULL) cut = s;
         { char save = *cut; *cut = '\0'; fr_need(2); fr_line(p); *cut = save; }
         p = (*cut == ' ') ? cut + 1 : cut;
      }
      fr_need(2);
      fr_line(p);
      if(!nl) break;
      p = nl + 1;
   }
}

void fr_text_block_typed(const char *utf8, int ms)
{
   fx_begin();
   type_ms = ms;
   fr_text_block(utf8);
   type_ms = 0;
}

/* Content area full: "more" prompt, clear the inside of the frame, start at the top. */
void fr_more(void)
{
   int r;
   char blank[208];
   ll_goto(FR_BOTTOM, FR_LEFT);
   ll_pipe(g_pl.de ? "|08[ |07Weiter: Taste |08]" : "|08[ |07More: press a key |08]");
   ll_key();
   memset(blank, ' ', FR_WIDTH + 2); blank[FR_WIDTH + 2] = '\0';
   ll_color(7, 0);
   for(r = FR_TOP; r <= FR_BOTTOM; ++r) { ll_goto(r, 2); ll_str(blank); }
   row = FR_TOP;
}

/* Make sure n more content rows are free (pages if not). */
void fr_need(int n)
{
   if(fr_remaining() < n) fr_more();
}

void fr_prompt(const char *pipetext)
{
   ll_goto(row, FR_LEFT);
   ll_pipe(pipetext);
   ll_color(15, 0);
}

int fr_wait(const char *valid)
{
   for(;;)
   {
      int k = ll_key();
      if(k < 256 && k && strchr(valid, k)) return k;
      if(k == LLK_ESC && strchr(valid, 'Q')) return 'Q';
   }
}

void fr_any_key(void)
{
   ll_goto(FR_BOTTOM, FR_LEFT);
   ll_pipe(g_pl.de ? "|08[ |07Taste dr\x81" "cken |08]" : "|08[ |07Press any key |08]");
   ll_key();
}

/* ------------------------------------------------------------- lightbar
 * Lightbar list as in the original (bbs.ts lightbarList): Up/Down/PgUp/PgDn
 * move the bar, Enter picks the item under it. Number entry still works for
 * callers who prefer it: type the item's number and Enter. Letters in
 * `keys` are returned at once. The list starts at the current row; the
 * prompt is drawn on the last content row.
 * Returns '\r' (picked *sel), '#' (number in *num), or a key from `keys`. */
static void strip_pipes(const char *in, char *out, size_t n)
{
   size_t o = 0;
   while(*in && o + 1 < n)
   {
      if(in[0] == '|' && in[1] >= '0' && in[1] <= '9' && in[2] >= '0' && in[2] <= '9') { in += 3; continue; }
      out[o++] = *in++;
   }
   out[o] = '\0';
}

int fr_lightbar(int count, int *sel, int rows, LLRenderItem render, void *ctx,
   const char *prompt, const char *keys, int *num)
{
   int first_row = row, top, i, numlen = 0;
   char nbuf[8];
   if(count <= 0) { fr_set_row(FR_BOTTOM); fr_prompt(prompt); return fr_wait(keys); }
   if(rows < 1) rows = 1;
   if(*sel < 0) *sel = 0;
   if(*sel >= count) *sel = count - 1;
   top = *sel - rows + 1;
   if(top < 0) top = 0;
   for(;;)
   {
      char line[600], plain[600], bar[620];
      int r;
      if(*sel < top) top = *sel;
      if(*sel >= top + rows) top = *sel - rows + 1;
      for(r = 0; r < rows; ++r)
      {
         char blank[210];
         int w = FR_WIDTH < 200 ? FR_WIDTH : 200;
         i = top + r;
         row = first_row + r;
         memset(blank, ' ', w); blank[w] = '\0';
         ll_goto(row, FR_LEFT); ll_color(7, 0); ll_str(blank);
         if(i >= count) continue;
         render(i, line, sizeof(line), ctx);
         if(i == *sel)
         {
            strip_pipes(line, plain, sizeof(plain));
            snprintf(bar, sizeof(bar), "|15|19%-*.*s|16", FR_WIDTH, FR_WIDTH, plain);
            fr_line(bar);
         }
         else
            fr_line(line);
      }
      row = first_row + rows;
      if(count > rows && row < FR_BOTTOM)
      {
         char pg[80];
         snprintf(pg, sizeof(pg), g_pl.de ? "|08 Seite %d/%d" : "|08 Page %d/%d", *sel / rows + 1, (count + rows - 1) / rows);
         fr_line(pg);
      }
      row = FR_BOTTOM;
      fr_prompt(prompt);
      if(numlen) { nbuf[numlen] = '\0'; ll_str(nbuf); }
      for(;;)
      {
         int k = ll_key();
         if(k == LLK_UP) { if(*sel > 0) { --*sel; break; } continue; }
         if(k == LLK_DOWN) { if(*sel < count - 1) { ++*sel; break; } continue; }
         if(k == LLK_PGUP) { *sel -= rows; if(*sel < 0) *sel = 0; break; }
         if(k == LLK_PGDN) { *sel += rows; if(*sel >= count) *sel = count - 1; break; }
         if(k >= '0' && k <= '9' && numlen < 5) { nbuf[numlen++] = (char)k; ll_out((char *)&nbuf[numlen - 1], 1); ll_flush(); continue; }
         if((k == 8 || k == 127) && numlen > 0) { --numlen; ll_str("\b \b"); continue; }
         if(k == '\r')
         {
            if(numlen) { nbuf[numlen] = '\0'; *num = atoi(nbuf); return '#'; }
            return '\r';
         }
         if(numlen == 0 && k < 256 && k && strchr(keys, k)) return k;
         if(numlen == 0 && k == LLK_ESC && strchr(keys, 'Q')) return 'Q';
      }
   }
}
