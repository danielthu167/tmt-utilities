// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Public IP lookup over WinHTTP (synchronous, on the caller's thread).
 * Cookies, authentication and client certificates are off, redirects must
 * stay on HTTPS, and nothing but the request line and standard headers is
 * sent. WinHTTP keeps no cache.
 */
#include "pulse_publicip.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

#include <string.h>

#define WIDE2(x) L##x
#define WIDE(x) WIDE2(x)

static void close_handle(HINTERNET h)
{
    if (h)
        WinHttpCloseHandle(h);
}

MonitorResult pulse_publicip_fetch(int beta, const char *user_agent, PulseWhoami *out)
{
    static const wchar_t *accept_types[] = { L"application/json", NULL };
    wchar_t agent[128];
    char body[PULSE_WHOAMI_MAX_BODY];
    DWORD used = 0, status = 0, size = sizeof(status), option;
    HINTERNET session = NULL, connection = NULL, request = NULL;
    MonitorResult result = MONITOR_UNAVAILABLE;
    int complete = 0;

    if (!out)
        return MONITOR_UNAVAILABLE;
    memset(out, 0, sizeof(*out));
    if (!user_agent ||
        MultiByteToWideChar(CP_UTF8, 0, user_agent, -1, agent, (int)(sizeof(agent) / sizeof(agent[0]))) <= 0)
        return MONITOR_UNAVAILABLE;

    session = WinHttpOpen(agent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
        goto done;
    WinHttpSetTimeouts(session, PULSE_WHOAMI_TIMEOUT_MS, PULSE_WHOAMI_TIMEOUT_MS, PULSE_WHOAMI_TIMEOUT_MS,
                       PULSE_WHOAMI_TIMEOUT_MS);

    connection = WinHttpConnect(session, beta ? WIDE(PULSE_WHOAMI_HOST_BETA) : WIDE(PULSE_WHOAMI_HOST),
                                INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection)
        goto done;
    request = WinHttpOpenRequest(connection, L"GET", WIDE(PULSE_WHOAMI_PATH), NULL, WINHTTP_NO_REFERER,
                                 accept_types, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH);
    if (!request)
        goto done;

    option = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &option, sizeof(option)))
        goto done;
    option = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &option, sizeof(option));
    /* Never offer a client certificate. */
    WinHttpSetOption(request, WINHTTP_OPTION_CLIENT_CERT_CONTEXT, WINHTTP_NO_CLIENT_CERT_CONTEXT, 0);

    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, NULL))
        goto done;
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) ||
        status != HTTP_STATUS_OK)
        goto done;

    for (;;) {
        DWORD got = 0;
        if (used == sizeof(body)) {
            /* Full buffer: only acceptable if the body ends exactly here. */
            char extra;
            if (WinHttpReadData(request, &extra, 1, &got) && got == 0)
                complete = 1;
            break;
        }
        if (!WinHttpReadData(request, body + used, (DWORD)sizeof(body) - used, &got))
            break;
        if (got == 0) {
            complete = 1;
            break;
        }
        used += got;
    }
    if (complete && pulse_whoami_parse(body, used, out) == 0)
        result = MONITOR_OK;

done:
    close_handle(request);
    close_handle(connection);
    close_handle(session);
    if (result != MONITOR_OK)
        memset(out, 0, sizeof(*out));
    return result;
}
