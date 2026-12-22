// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/* tmt-term-askpass: SSH_ASKPASS helper bundled inside TMT Term.
 *
 * ssh runs it with the prompt text as argv[1]. It relays the prompt to the app over the
 * Unix socket named by TMT_ASKPASS_SOCK, authenticated with TMT_ASKPASS_TOKEN, and prints
 * the answer on stdout. It never logs and prints nothing but the answer.
 *
 * Wire framing is shared with the app in askpass_wire.h.
 */
#include "askpass_wire.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

static int write_all(int fd, const void *buf, size_t len) {
  const unsigned char *p = buf;
  while (len > 0) {
    ssize_t n = write(fd, p, len);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return -1;
    p += n;
    len -= (size_t)n;
  }
  return 0;
}

static int read_all(int fd, void *buf, size_t len) {
  unsigned char *p = buf;
  while (len > 0) {
    ssize_t n = read(fd, p, len);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return -1;
    p += n;
    len -= (size_t)n;
  }
  return 0;
}

int main(int argc, char **argv) {
  const char *sock_path = getenv("TMT_ASKPASS_SOCK");
  const char *token = getenv("TMT_ASKPASS_TOKEN");
  if (argc < 2 || sock_path == NULL || token == NULL) return 1;

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof addr);
  addr.sun_family = AF_UNIX;
  if (strlen(sock_path) >= sizeof addr.sun_path) return 1;
  memcpy(addr.sun_path, sock_path, strlen(sock_path) + 1);

  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) return 1;
  struct timeval tv = {120, 0};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  if (connect(fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
    close(fd);
    return 1;
  }

  size_t prompt_len = strlen(argv[1]);
  if (prompt_len > ASKPASS_WIRE_MAX) prompt_len = ASKPASS_WIRE_MAX;
  unsigned char hdr[5];
  askpass_wire_put_u32le(hdr, (uint32_t)prompt_len);
  if (write_all(fd, token, strlen(token)) != 0 || write_all(fd, "\n", 1) != 0 ||
      write_all(fd, hdr, 4) != 0 || write_all(fd, argv[1], prompt_len) != 0) {
    close(fd);
    return 1;
  }

  static char answer[ASKPASS_WIRE_MAX + 1];
  int rc = 1;
  if (read_all(fd, hdr, 5) == 0) {
    uint32_t len = askpass_wire_get_u32le(hdr + 1);
    if (hdr[0] == 1 && askpass_wire_len_ok(len) && read_all(fd, answer, len) == 0) {
      answer[len] = '\n';
      if (write_all(STDOUT_FILENO, answer, (size_t)len + 1) == 0) rc = 0;
    }
  }
  close(fd);
  memset(answer, 0, sizeof answer);
  return rc;
}
