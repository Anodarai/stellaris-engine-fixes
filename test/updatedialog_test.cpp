// Unit tests for the autoupdate native dialog IPC wire protocol (core/updatedialog_protocol.h).
#include <cstdio>
#include <cstring>
#include <string>

#include "../src/core/updatedialog_protocol.h"

int main() {
    using namespace updatedialog;

    // Round-trip escaping / unescaping.
    {
        const std::string plain = "Line 1\nLine 2\tTab\\Backslash";
        const std::string escaped = EscapeField(plain);
        if (escaped != "Line 1\\nLine 2\\tTab\\\\Backslash") {
            printf("FAIL escape: got '%s'\n", escaped.c_str());
            return 1;
        }
        std::string decoded;
        if (!UnescapeField(escaped, decoded) || decoded != plain) {
            printf("FAIL unescape: got '%s'\n", decoded.c_str());
            return 1;
        }
    }

    // Valid YESNO and OK requests (including trailing CRLF/LF).
    {
        PromptRequest req;
        if (!ParseRequest("YESNO\tStellaris Engine Fixes\tVersion v0.4.0\\n\\nInstall?\r\n", req) ||
            req.kind != PromptKind::YesNo || req.title != "Stellaris Engine Fixes" ||
            req.body != "Version v0.4.0\n\nInstall?") {
            printf("FAIL parse YESNO\n");
            return 1;
        }
        if (!ParseRequest("OK\tTitle\tReady\\tnow\\\\done\n", req) || req.kind != PromptKind::Ok ||
            req.title != "Title" || req.body != "Ready\tnow\\done") {
            printf("FAIL parse OK\n");
            return 1;
        }
    }

    // Malformed requests must be rejected.
    {
        PromptRequest req;
        const char* bad[] = {
            "",
            "UNKNOWN\tTitle\tBody",
            "YESNO\tOnlyTwoFields",
            "YESNO\tTitle\tBody\tExtra",
            "OK\tTitle\t",
            "OK\tTitle\tBad\\escape",
            "OK\tTitle\tTrailing\\",
        };
        for (const char* line : bad) {
            if (ParseRequest(line, req)) {
                printf("FAIL accepted malformed line: '%s'\n", line);
                return 1;
            }
        }
    }

    // Response formatting.
    if (std::strcmp(FormatResponse(PromptResult::Yes), "YES\n") != 0 ||
        std::strcmp(FormatResponse(PromptResult::No), "NO\n") != 0 ||
        std::strcmp(FormatResponse(PromptResult::Ok), "OK\n") != 0 ||
        std::strcmp(FormatResponse(PromptResult::Fallback), "FALLBACK\n") != 0 ||
        std::strcmp(FormatResponse(PromptResult::Pending), "FALLBACK\n") != 0) {
        printf("FAIL FormatResponse\n");
        return 1;
    }

    printf("PASS\n");
    return 0;
}
