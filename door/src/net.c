/* net.c - turn off Nagle on the caller's socket so small writes (key echo)
 * go out at once. Kept apart because winsock2.h must come before windows.h. */
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#endif
#include "ll.h"

void ll_tcp_nodelay(void)
{
   int one = 1;
   if(od_control.baud == 0) return;
   /* DOOR32.SYS / DOORDROP.INI socket: od_open_handle is the socket.
    * On a serial handle this simply fails and changes nothing. */
   if(od_control.od_open_handle == 0) return;
   setsockopt((
#ifdef _WIN32
      SOCKET
#else
      int
#endif
      )od_control.od_open_handle, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
}
