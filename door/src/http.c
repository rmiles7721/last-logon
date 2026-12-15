/* http.c - one HTTPS POST of a JSON body; returns the response body.
 * Win32: WinHTTP (built into Windows). Elsewhere: the curl command (test builds).
 * The API key is passed only as a request header and is never logged.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ll.h"

#ifdef ODPLAT_WIN32
#include <windows.h>
#include <winhttp.h>

static wchar_t *widen(const char *s)
{
   int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
   wchar_t *w = (wchar_t *)malloc(n * sizeof(wchar_t));
   if(w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
   return w;
}

char *http_post_json(const char *host, const char *path, const char *headers,
   const char *body, int timeout_s, int *status)
{
   HINTERNET hs = NULL, hc = NULL, hr = NULL;
   wchar_t *whost = widen(host), *wpath = widen(path), *whdr = widen(headers);
   char *out = NULL;
   size_t len = 0;
   DWORD code = 0, sz = sizeof(code);
   *status = 0;
   if(!whost || !wpath || !whdr) goto done;
   hs = WinHttpOpen(L"LastLogon/" L"1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
   if(!hs) goto done;
   WinHttpSetTimeouts(hs, timeout_s * 1000, timeout_s * 1000, timeout_s * 1000, timeout_s * 1000);
   hc = WinHttpConnect(hs, whost, INTERNET_DEFAULT_HTTPS_PORT, 0);
   if(!hc) goto done;
   hr = WinHttpOpenRequest(hc, L"POST", wpath, NULL, WINHTTP_NO_REFERER,
      WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
   if(!hr) goto done;
   {
      /* Windows 10 32-bit: make sure TLS 1.2 is allowed */
      DWORD proto = 0x00000800 /* TLS1_2 */ | 0x00002000 /* TLS1_3 */;
      WinHttpSetOption(hs, WINHTTP_OPTION_SECURE_PROTOCOLS, &proto, sizeof(proto));
   }
   if(!WinHttpSendRequest(hr, whdr, (DWORD)-1L, (LPVOID)body, (DWORD)strlen(body),
      (DWORD)strlen(body), 0)) goto done;
   if(!WinHttpReceiveResponse(hr, NULL)) goto done;
   WinHttpQueryHeaders(hr, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
      WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
   *status = (int)code;
   for(;;)
   {
      DWORD avail = 0, got = 0;
      char *n;
      if(!WinHttpQueryDataAvailable(hr, &avail) || avail == 0) break;
      n = (char *)realloc(out, len + avail + 1);
      if(!n) break;
      out = n;
      if(!WinHttpReadData(hr, out + len, avail, &got)) break;
      len += got;
      out[len] = '\0';
   }
done:
   if(hr) WinHttpCloseHandle(hr);
   if(hc) WinHttpCloseHandle(hc);
   if(hs) WinHttpCloseHandle(hs);
   free(whost); free(wpath); free(whdr);
   return out;
}

#else  /* test builds: curl, with the key in a private config file */
#include <unistd.h>
#include <sys/stat.h>

char *http_post_json(const char *host, const char *path, const char *headers,
   const char *body, int timeout_s, int *status)
{
   char cfg[] = "/tmp/llcurlXXXXXX", bodyf[] = "/tmp/llbodyXXXXXX";
   char cmd[600], line[600];
   int fd1 = mkstemp(cfg), fd2 = mkstemp(bodyf);
   FILE *f, *p;
   char *out = NULL;
   size_t len = 0, n;
   const char *h = headers;
   *status = 0;
   if(fd1 < 0 || fd2 < 0) return NULL;
   f = fdopen(fd1, "w");
   fprintf(f, "url = \"https://%s%s\"\n", host, path);
   while(*h)
   {
      const char *e = strstr(h, "\r\n");
      size_t l = e ? (size_t)(e - h) : strlen(h);
      if(l) fprintf(f, "header = \"%.*s\"\n", (int)l, h);
      h += l + (e ? 2 : 0);
   }
   fprintf(f, "data-binary = \"@%s\"\nsilent\nmax-time = %d\nwrite-out = \"\\n%%{http_code}\"\n", bodyf, timeout_s);
   fclose(f);
   f = fdopen(fd2, "w"); fputs(body, f); fclose(f);
   snprintf(cmd, sizeof(cmd), "curl -K %s", cfg);
   if((p = popen(cmd, "r")) != NULL)
   {
      while((n = fread(line, 1, sizeof(line), p)) > 0)
      {
         char *x = (char *)realloc(out, len + n + 1);
         if(!x) break;
         out = x; memcpy(out + len, line, n); len += n; out[len] = '\0';
      }
      pclose(p);
   }
   unlink(cfg); unlink(bodyf);
   if(out)
   {
      char *nl = strrchr(out, '\n');
      if(nl) { *status = atoi(nl + 1); *nl = '\0'; }
   }
   return out;
}
#endif
