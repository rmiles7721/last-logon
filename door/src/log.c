/* log.c - lastlogon.log in the door folder: one line per event with time,
 * node and caller id. Never logs the API key or what callers type. */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include "ll.h"
#ifdef ODPLAT_WIN32
#include <windows.h>
unsigned long ll_ms(void) { return (unsigned long)GetTickCount(); }
#else
#include <sys/time.h>
unsigned long ll_ms(void) { struct timeval tv; gettimeofday(&tv, NULL); return (unsigned long)(tv.tv_sec * 1000UL + tv.tv_usec / 1000); }
#endif

void ll_log(const char *fmt, ...)
{
   FILE *f = fopen("lastlogon.log", "a");
   char when[32];
   time_t now = time(NULL);
   va_list ap;
   if(!f) return;
   strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", localtime(&now));
   fprintf(f, "%s node %d [%s] ", when, od_control.od_node, g_pl.id[0] ? g_pl.id : "-");
   va_start(ap, fmt);
   vfprintf(f, fmt, ap);
   va_end(ap);
   fputc('\n', f);
   fclose(f);
}
