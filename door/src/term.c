/* term.c - colour, cursor, pipe codes and key input over OpenDoors. */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include "ll.h"
#include "cp437tab.h"

static int cur_fg = 7, cur_bg = 0;

/* ------------------------------------------------------------ output buffer
 * Everything the door draws is collected here as plain ANSI and sent in one
 * piece when the door waits for a key (or the buffer fills). Sending each
 * colour change and cursor move on its own made hundreds of tiny socket
 * writes per screen, which Windows delays (Nagle/delayed ACK): the lag. */
static char obuf[32768];
static int olen = 0;
static int sent_fg = -1, sent_bg = -1;

void ll_flush(void)
{
   if(olen == 0) return;
   obuf[olen] = '\0';
   od_disp_emu(obuf, TRUE);
   olen = 0;
}

void ll_out(const char *s, int n)
{
   if(n < 0) n = (int)strlen(s);
   while(n > 0)
   {
      int room = (int)sizeof(obuf) - 1 - olen, k;
      if(room <= 0) { ll_flush(); continue; }
      k = n < room ? n : room;
      memcpy(obuf + olen, s, k);
      olen += k; s += k; n -= k;
   }
}

void ll_str(const char *s) { ll_out(s, -1); }

static const int ansi_col[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };

void ll_color(int fg, int bg)
{
   char seq[24];
   cur_fg = fg & 15;
   cur_bg = bg & 7;
   if(cur_fg == sent_fg && cur_bg == sent_bg) return;
   snprintf(seq, sizeof(seq), "\x1b[0;%s3%d;4%dm", cur_fg > 7 ? "1;" : "",
      ansi_col[cur_fg & 7], ansi_col[cur_bg]);
   ll_str(seq);
   sent_fg = cur_fg; sent_bg = cur_bg;
}

void ll_goto(int row, int col)
{
   char seq[24];
   snprintf(seq, sizeof(seq), "\x1b[%d;%dH", row, col);
   ll_str(seq);
}

void ll_cls(void)
{
   sent_fg = sent_bg = -1;
   ll_color(7, 0);
   ll_str("\x1b[2J\x1b[H");
}

void ll_cursor(int on)
{
   ll_str(on ? "\x1b[?25h" : "\x1b[?25l");
}

/* |00-|15 foreground, |16-|23 background (original pipe-code scheme). */
void ll_pipe(const char *s)
{
   char run[256];
   size_t n = 0;
   while(*s)
   {
      if(s[0] == '|' && isdigit((unsigned char)s[1]) && isdigit((unsigned char)s[2]))
      {
         int code = (s[1] - '0') * 10 + (s[2] - '0');
         if(n) { ll_out(run, (int)n); n = 0; }
         if(code < 16) ll_color(code, cur_bg);
         else if(code < 24) ll_color(cur_fg, code - 16);
         s += 3;
         continue;
      }
      run[n++] = *s++;
      if(n == sizeof(run) - 1) { ll_out(run, (int)n); n = 0; }
   }
   if(n) ll_out(run, (int)n);
}

int ll_pipe_len(const char *s)
{
   int n = 0;
   while(*s)
   {
      if(s[0] == '|' && isdigit((unsigned char)s[1]) && isdigit((unsigned char)s[2])) { s += 3; continue; }
      ++n; ++s;
   }
   return n;
}

static unsigned char uni_to_cp437(unsigned long cp)
{
   int i;
   if(cp < 128) return (unsigned char)cp;
   for(i = 128; i < 256; ++i)
      if(cp437_uni[i] == cp) return (unsigned char)i;
   switch(cp)
   {
      case 0x2014: case 0x2013: return '-';    /* dashes */
      case 0x2018: case 0x2019: return '\'';
      case 0x201C: case 0x201D: return '"';
      case 0x2026: return '.';
      case 0x00E4: return 0x84;
   }
   return '?';
}

void ll_utf8_to_cp437(const char *in, char *out, size_t outlen)
{
   const unsigned char *p = (const unsigned char *)in;
   size_t o = 0;
   while(*p && o + 1 < outlen)
   {
      unsigned long cp;
      if(*p < 0x80) cp = *p++;
      else if((*p & 0xE0) == 0xC0 && p[1]) { cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); p += 2; }
      else if((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); p += 3; }
      else if((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { cp = ((unsigned long)(p[0] & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F); p += 4; }
      else { cp = '?'; ++p; }
      out[o++] = (char)uni_to_cp437(cp);
   }
   out[o] = '\0';
}

void ll_upipe(const char *utf8)
{
   char buf[4096];
   ll_utf8_to_cp437(utf8, buf, sizeof(buf));
   ll_pipe(buf);
}

/* Next input event, after sending what is drawn. Telnet clients end a line
 * with CR LF or CR NUL: the LF/NUL is dropped so it can't count as a key. */
static int next_event_t(tODInputEvent *ev, int ms)
{
   static int last_cr = 0;
   ll_flush();
   for(;;)
   {
      if(!od_get_input(ev, ms < 0 ? OD_NO_TIMEOUT : (tODMilliSec)ms, GETIN_NORMAL))
         return 0;
      if(ev->EventType != EVENT_EXTENDED_KEY && last_cr
         && (ev->chKeyPress == '\n' || ev->chKeyPress == '\0'))
      {
         last_cr = 0;
         continue;
      }
      last_cr = ev->EventType != EVENT_EXTENDED_KEY && ev->chKeyPress == '\r';
      return 1;
   }
}
static void next_event(tODInputEvent *ev) { next_event_t(ev, -1); }

/* Key within ms milliseconds (upper-cased, LLK_*), or 0 if none came. */
int ll_key_wait(int ms)
{
   tODInputEvent ev;
   if(!next_event_t(&ev, ms)) return 0;
   if(ev.EventType == EVENT_EXTENDED_KEY)
   {
      switch(ev.chKeyPress)
      {
         case OD_KEY_UP: return LLK_UP;
         case OD_KEY_DOWN: return LLK_DOWN;
         case OD_KEY_LEFT: return LLK_LEFT;
         case OD_KEY_RIGHT: return LLK_RIGHT;
         case OD_KEY_PGUP: return LLK_PGUP;
         case OD_KEY_PGDN: return LLK_PGDN;
      }
      return 0;
   }
   if(ev.chKeyPress == '\n') return LLK_ENTER;
   return toupper((unsigned char)ev.chKeyPress);
}

int ll_key(void)
{
   tODInputEvent ev;
   for(;;)
   {
      next_event(&ev);
      if(ev.EventType == EVENT_EXTENDED_KEY)
      {
         switch(ev.chKeyPress)
         {
            case OD_KEY_UP: return LLK_UP;
            case OD_KEY_DOWN: return LLK_DOWN;
            case OD_KEY_LEFT: return LLK_LEFT;
            case OD_KEY_RIGHT: return LLK_RIGHT;
            case OD_KEY_PGUP: return LLK_PGUP;
            case OD_KEY_PGDN: return LLK_PGDN;
         }
         continue;
      }
      if(ev.chKeyPress == '\n') return LLK_ENTER;
      return toupper((unsigned char)ev.chKeyPress);
   }
}

/* like ll_key() but keeps the letter case */
int ll_key_raw(void)
{
   tODInputEvent ev;
   for(;;)
   {
      next_event(&ev);
      if(ev.EventType == EVENT_EXTENDED_KEY)
      {
         switch(ev.chKeyPress)
         {
            case OD_KEY_UP: return LLK_UP;
            case OD_KEY_DOWN: return LLK_DOWN;
            case OD_KEY_LEFT: return LLK_LEFT;
            case OD_KEY_RIGHT: return LLK_RIGHT;
         }
         continue;
      }
      if(ev.chKeyPress == '\n') return LLK_ENTER;
      return (unsigned char)ev.chKeyPress;
   }
}

void ll_pause_ms(int ms)
{
   ll_flush();
   od_sleep(ms);
}

void ll_cp437_to_utf8(const char *in, char *out, size_t outlen)
{
   const unsigned char *p = (const unsigned char *)in;
   size_t o = 0;
   while(*p)
   {
      unsigned int cp = *p < 0x80 ? *p : cp437_uni[*p];
      ++p;
      if(cp < 0x80) { if(o + 1 >= outlen) break; out[o++] = (char)cp; }
      else if(cp < 0x800) { if(o + 2 >= outlen) break; out[o++] = (char)(0xC0 | (cp >> 6)); out[o++] = (char)(0x80 | (cp & 0x3F)); }
      else { if(o + 3 >= outlen) break; out[o++] = (char)(0xE0 | (cp >> 12)); out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[o++] = (char)(0x80 | (cp & 0x3F)); }
   }
   out[o] = '\0';
}

/* Simple line input at the cursor: printable CP437, backspace, Enter, ESC clears. */
int ll_input(char *buf, int maxlen, int width)
{
   int n = 0;
   tODInputEvent ev;
   (void)width;
   buf[0] = '\0';
   for(;;)
   {
      unsigned char c;
      next_event(&ev);
      if(ev.EventType == EVENT_EXTENDED_KEY) continue;
      c = (unsigned char)ev.chKeyPress;
      if(c == '\r' || c == '\n') break;
      if((c == 8 || c == 127) && n > 0) { --n; ll_str("\b \b"); continue; }
      if(c == 27) { while(n > 0) { --n; ll_str("\b \b"); } continue; }
      if(c >= 32 && c != 127 && n < maxlen - 1) { buf[n++] = (char)c; ll_out((char *)&c, 1); }
   }
   buf[n] = '\0';
   return n;
}

/* ------------------------------------------------------------ screen size */
int g_cols = 80, g_rows = 25;

/* Ask the terminal: park the cursor at 999,999 and request its position
 * (ESC[6n). Reply ESC[row;colR. Returns 1 if it answered. */
static int ask_terminal(int *cols, int *rows)
{
   char buf[32];
   int n = 0, waited = 0, r = 0, c = 0;
   ll_str("\x1b[s\x1b[999;999H\x1b[6n\x1b[u");
   ll_flush();
   while(waited < 1500)
   {
      char ch = od_get_key(FALSE);
      if(!ch) { od_sleep(20); waited += 20; continue; }
      if(n == 0 && ch != 27) continue;
      if(n < (int)sizeof(buf) - 1) buf[n++] = ch;
      if(ch == 'R') break;
   }
   buf[n] = '\0';
   if(n && sscanf(buf, "\x1b[%d;%dR", &r, &c) == 2 && r > 0 && c > 0)
   {
      *rows = r; *cols = c;
      return 1;
   }
   return 0;
}

/* Order: -COLS/-ROWS on the command line, then DOORDROP.INI TERM_COLS/ROWS,
 * then the terminal's own answer, then 80x25. */
void ll_screen_size(int forced_cols, int forced_rows)
{
   int c = 0, r = 0, ac = 0, ar = 0;
   if(od_control.od_info_type == DOORDROPINI)
   {
      c = od_control.user_screenwidth;
      r = od_control.user_screen_length;
   }
   if(forced_cols) c = forced_cols;
   if(forced_rows) r = forced_rows;
   if((!c || !r) && od_control.baud != 0 && ask_terminal(&ac, &ar))
   {
      /* A terminal that doesn't clamp the cursor answers ~999: ignore that. */
      if(ac >= 300) ac = 0;
      if(ar >= 100) ar = 0;
      if(!c) c = ac;
      if(!r) r = ar;
   }
   if(!c) c = 80;
   /* 40 columns: 45 rows at most (sysop 2026-12-15), so the frame stays
    * above a phone's on-screen keyboard (BBSTerm), unless the size was
    * given on the command line. */
   if(c < 80 && !forced_rows && (!r || r > 45)) r = 45;
   if(!r) r = 25;
   if(c < 40) c = 40;
   if(c > 200) c = 200;
   if(c > 80 && c < 132) c = 80;     /* in-between sizes use the 80 layout */
   if(r < 24) r = 24;
   if(r > 100) r = 100;
   g_cols = c;
   g_rows = r;
}
