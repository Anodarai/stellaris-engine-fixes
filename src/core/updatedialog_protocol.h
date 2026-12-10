// Line-based UTF-8 IPC protocol between sef-updater.exe and winmm.dll for native in-game update prompts.
// Request line (updater -> game):  YESNO\t<escapedTitle>\t<escapedBody>\n
//                                  OK\t<escapedTitle>\t<escapedBody>\n
// Response line (game -> updater): YES\n | NO\n | OK\n | FALLBACK\n
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace updatedialog {

constexpr size_t kMaxWireLine = 4096;

enum class PromptKind {
    None,
    Ok,
    YesNo,
};

enum class PromptResult {
    Pending,
    Yes,
    No,
    Ok,
    Fallback,
};

struct PromptRequest {
    PromptKind kind = PromptKind::None;
    std::string title;
    std::string body;
};

inline bool UnescapeField(std::string_view encoded, std::string& out) {
    out.clear();
    out.reserve(encoded.size());
    for (size_t i = 0; i < encoded.size(); ++i) {
        const char c = encoded[i];
        if (c == '\\') {
            if (i + 1 >= encoded.size())
                return false;
            const char next = encoded[++i];
            if (next == 'n')
                out.push_back('\n');
            else if (next == 't')
                out.push_back('\t');
            else if (next == '\\')
                out.push_back('\\');
            else
                return false;
        } else if (c == '\0' || c == '\r' || c == '\n' || c == '\t') {
            return false;
        } else {
            out.push_back(c);
        }
    }
    return true;
}

inline std::string EscapeField(std::string_view plain) {
    std::string out;
    out.reserve(plain.size());
    for (char c : plain) {
        if (c == '\r')
            continue;
        if (c == '\n')
            out.append("\\n");
        else if (c == '\t')
            out.append("\\t");
        else if (c == '\\')
            out.append("\\\\");
        else if (c != '\0')
            out.push_back(c);
    }
    return out;
}

inline bool ParseRequest(std::string_view line, PromptRequest& out) {
    out = {};
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
        line.remove_suffix(1);
    if (line.empty() || line.size() > kMaxWireLine)
        return false;
    const size_t tab1 = line.find('\t');
    if (tab1 == std::string_view::npos)
        return false;
    const size_t tab2 = line.find('\t', tab1 + 1);
    if (tab2 == std::string_view::npos || line.find('\t', tab2 + 1) != std::string_view::npos)
        return false;

    const std::string_view verb = line.substr(0, tab1);
    if (verb == "YESNO")
        out.kind = PromptKind::YesNo;
    else if (verb == "OK")
        out.kind = PromptKind::Ok;
    else
        return false;

    if (!UnescapeField(line.substr(tab1 + 1, tab2 - tab1 - 1), out.title) ||
        !UnescapeField(line.substr(tab2 + 1), out.body)) {
        out = {};
        return false;
    }
    return !out.body.empty();
}

inline const char* FormatResponse(PromptResult result) {
    switch (result) {
    case PromptResult::Yes:
        return "YES\n";
    case PromptResult::No:
        return "NO\n";
    case PromptResult::Ok:
        return "OK\n";
    case PromptResult::Pending:
    case PromptResult::Fallback:
    default:
        return "FALLBACK\n";
    }
}

} // namespace updatedialog
