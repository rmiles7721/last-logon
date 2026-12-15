/* fx.c - screen effects, after upstream narrative.ts:
 * connectionEffect / disconnectEffect, typewriter, glitch, flash,
 * creepy reveal and distortion. Any key makes the rest of an effect run
 * at full speed (the key is used up, as a "skip").
 * Every effect stays inside the frame and works at 40, 80 and 132 columns. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ll.h"

static int skip = 0;
static int seeded = 0;

static int rnd(int n)
{
   if(!seeded) { srand((unsigned)time(NULL) ^ (unsigned)ll_ms()); seeded = 1; }
   return n > 0 ? rand() % n : 0;
}

/* wait ms unless the caller pressed a key (then stop waiting for the rest) */
static void fx_wait(int ms)
{
   if(skip || ms <= 0) { ll_flush(); return; }
   if(ll_key_wait(ms)) skip = 1;
}

void fx_begin(void) { skip = 0; }
void fx_pause(int ms) { fx_wait(ms); }
int  fx_skipped(void) { return skip; }

/* typewriter: print one pipe-coded CP437 line at the current position */
void fx_type(const char *pipetext, int ms)
{
   const char *s = pipetext;
   char one[4];
   while(*s)
   {
      if(s[0] == '|' && s[1] >= '0' && s[1] <= '9' && s[2] >= '0' && s[2] <= '9')
      {
         memcpy(one, s, 3); one[3] = '\0';
         ll_pipe(one);
         s += 3;
         continue;
      }
      ll_out(s, 1);
      if(*s != ' ') fx_wait(ms);
      ++s;
   }
}

/* glitchEffect: three random rows of dark red corruption */
void fx_glitch(void)
{
   static const unsigned char gc[] = { 0xB0, 0xB1, 0xB2, 0xDB, 0xDC, 0xDF, 0xB3, 0xC4, 0xC5, 0xD8, 0xD7 };
   int i, j, h = FR_BOTTOM - FR_TOP + 1;
   for(i = 0; i < 3; ++i)
   {
      ll_goto(FR_TOP + rnd(h), FR_LEFT);
      ll_color(4, 0);
      for(j = 0; j < FR_WIDTH; ++j) { char c = (char)gc[rnd(sizeof(gc))]; ll_out(&c, 1); }
      fx_wait(50);
   }
   ll_color(7, 0);
   fx_wait(200);
}

/* flashEffect: reverse video for a moment (DECSCNM). Terminals without it
 * just see nothing happen. */
void fx_flash(void)
{
   ll_str("\x1b[?5h");
   ll_flush();
   od_sleep(100);
   ll_str("\x1b[?5l");
   ll_flush();
}

/* distortionEffect: noise over the top six content rows, three frames */
void fx_distort(void)
{
   static const unsigned char nc[] = { 0xB0, 0xB1, 0xB2, 0xDB, 0xDF, 0xDC, 0xDD, 0xDE, 0xB3, 0xC4, 0xB4, 0xC3, 0xC5, 0xC2, 0xC1, 0xBF, 0xDA, 0xD9, 0xC0 };
   int f, r, i;
   for(f = 0; f < 3; ++f)
   {
      for(r = FR_TOP; r <= FR_TOP + 5 && r <= FR_BOTTOM; ++r)
      {
         ll_goto(r, FR_LEFT);
         ll_color(8, 0);
         for(i = 0; i < FR_WIDTH; ++i) { char c = (char)nc[rnd(sizeof(nc))]; ll_out(&c, 1); }
      }
      fx_wait(80);
   }
   ll_color(7, 0);
}

/* creepyReveal: characters one at a time, 50-200 ms apart, in colour fg */
void fx_creepy(const char *text, int fg)
{
   const char *s;
   ll_color(fg, 0);
   for(s = text; *s; ++s) { ll_out(s, 1); fx_wait(50 + rnd(150)); }
   ll_color(7, 0);
}

/* A line of modem noise that changes while the modems talk. */
static void carrier(int row, int frames)
{
   static const unsigned char nc[] = { 0xB0, 0xB1, 0xB2, 0xF7, 0x7E, 0xFA, 0xF9, 0xAF, 0xAE };
   static const int col[] = { 1, 9, 3, 11, 8 };
   int w = FR_WIDTH - 2, f, i;
   if(w > 60) w = 60;
   for(f = 0; f < frames; ++f)
   {
      ll_goto(row, FR_LEFT + (FR_WIDTH - w) / 2);
      for(i = 0; i < w; ++i)
      {
         char c = (char)nc[rnd(sizeof(nc))];
         ll_color(col[rnd(5)], 0);
         ll_out(&c, 1);
      }
      fx_wait(70);
   }
   ll_goto(row, FR_LEFT);
   ll_color(7, 0);
   for(i = 0; i < FR_WIDTH; ++i) ll_out(" ", 1);
}

/* connectionEffect, with an animated dial-up handshake in front of it:
 * ATDT typed out, rings, carrier noise, CONNECT, then upstream's lines
 * (CONNECTING / Terminal handshake... OK / Verifying credentials... /
 * CONNECTION ESTABLISHED). */
void fx_connect(void)
{
   char line[200];
   int r;
   fx_begin();
   fr_refresh(game_bbs_name(), g_pl.de ? "Verbindung" : "Connecting", NULL, 0);
   ll_cursor(0);
   fr_skip();
   r = fr_row();
   ll_goto(r, FR_LEFT + 1);
   ll_pipe("|08> |07");
   fx_type("ATDT 1-555-0199", 60);
   fx_wait(300);
   fr_set_row(r + 2);
   r = fr_row();
   ll_goto(r, FR_LEFT + 1);
   fx_creepy(g_pl.de ? "TUUT... TUUT..." : "RING... RING...", 8);
   fx_wait(300);
   fr_set_row(r + 2);
   carrier(fr_row(), 18);
   fr_skip();
   fr_line("|10 CONNECT 14400/ARQ/V42BIS");
   fx_wait(400);
   fr_skip();
   snprintf(line, sizeof(line), "|08 \xB0\xB0\xB0 %s \xB0\xB0\xB0", g_pl.de ? "VERBINDUNG WIRD HERGESTELLT" : "CONNECTING");
   fr_line(line);
   fx_wait(500);
   r = fr_row(); ll_goto(r, FR_LEFT); ll_pipe("|08 > "); fx_type(g_pl.de ? "|08Terminal-Handshake... " : "|08Terminal handshake... ", 15);
   fx_wait(250); ll_pipe("|10OK"); fr_set_row(r + 1);
   fx_wait(300);
   r = fr_row(); ll_goto(r, FR_LEFT); ll_pipe("|08 > "); fx_type(g_pl.de ? "|08Zugangsdaten werden gepr\x81" "ft..." : "|08Verifying credentials...", 15);
   fr_set_row(r + 1);
   fx_wait(400);
   snprintf(line, sizeof(line), "|10 > %s", g_pl.de ? "VERBINDUNG HERGESTELLT" : "CONNECTION ESTABLISHED");
   fr_line(line);
   fr_skip();
   ll_cursor(1);
   fx_wait(900);
}

/* disconnectEffect: glitch, then DISCONNECTING */
void fx_disconnect(void)
{
   char line[120];
   fx_begin();
   fx_glitch();
   snprintf(line, sizeof(line), "|04 \xB0\xB0\xB0 %s \xB0\xB0\xB0", g_pl.de ? "VERBINDUNG WIRD GETRENNT" : "DISCONNECTING");
   fr_center(line);
   fx_wait(800);
}
