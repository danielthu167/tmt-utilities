// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "ssh_prompt.h"
#include <ctype.h>
#include <string.h>

static int ci_contains(const char *p, size_t n, const char *needle)
{
  size_t m = strlen(needle);
  for (size_t i = 0; i + m <= n; i++) {
    size_t j = 0;
    while (j < m && tolower((unsigned char)p[i + j]) == needle[j])
      j++;
    if (j == m)
      return 1;
  }
  return 0;
}

static int starts_with(const char *p, size_t n, const char *s)
{
  size_t m = strlen(s);
  return n >= m && memcmp(p, s, m) == 0;
}

size_t ssh_prompt_kbd_prefix_len(const char *p, size_t n)
{
  if (n < 5 || p[0] != '(')
    return 0;
  int at = 0;
  for (size_t i = 1; i + 1 < n; i++) {
    if (p[i] == '\n' || p[i] == '\r')
      return 0;
    if (p[i] == '@')
      at = 1;
    if (p[i] == ')' && p[i + 1] == ' ')
      return at ? i + 2 : 0;
  }
  return 0;
}

SshPromptKind ssh_prompt_classify(const char *p, size_t n)
{
  int secret = ci_contains(p, n, "password") || ci_contains(p, n, "passphrase");
  if (ssh_prompt_kbd_prefix_len(p, n) > 0)
    return secret ? SSH_PROMPT_SECRET : SSH_PROMPT_OTHER;   /* server text: never host key */
  size_t end = n;
  while (end > 0 && isspace((unsigned char)p[end - 1]))
    end--;
  static const char tail[] = "(yes/no/[fingerprint])?";
  size_t t = sizeof tail - 1;
  if (starts_with(p, n, "The authenticity of host '") && end >= t && memcmp(p + end - t, tail, t) == 0)
    return SSH_PROMPT_HOST_KEY;
  return secret ? SSH_PROMPT_SECRET : SSH_PROMPT_OTHER;
}
