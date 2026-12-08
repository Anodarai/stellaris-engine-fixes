// [numeric_fixes] script_math_remainder=1: `@[ x % 0 ]` in inline script math answers 0 instead of
// crashing the game while it loads (scriptmath.h has the code and the stub).
//
// It only changes what happens where the game would otherwise crash, but the value it gives can reach
// the game's databases, so like the other [numeric_fixes] keys it is opt-in and, when on, part of the
// multiplayer checksum. Each remainder by zero is counted; the count is logged (as a warning, in a
// release build too) within 30 seconds of the first one, so a modder can find the script.

volatile int64_t g_scriptMathZero = 0;
int64_t g_scriptMathZeroLogged = 0;
bool g_scriptMathInstalled = false;
uint8_t* g_scriptMathAt = nullptr; // the patched remainder, once installed

void InstallScriptMath(HMODULE self, const locate::Image& img) {
    if (!NumericFix(self, "script_math_remainder", "script_math"))
        return;
    std::string error;
    uint8_t* at = scriptmath::LocateRemainder(img, error);
    if (!at) {
        Log(LogLevel::Error, "script_math", "%s; the game's remainder stays", error.c_str());
        return;
    }
    if (memcmp(at, scriptmath::kOriginal, scriptmath::kStolen) != 0) {
        Log(LogLevel::Error, "script_math", "the remainder at +%llX was already changed; off", Rva(at));
        return;
    }
    std::vector<uint8_t> code = scriptmath::BuildStub(at + scriptmath::kStolen, &g_scriptMathZero);
    uint8_t* stub = AllocNear(at, code.size());
    if (!stub) {
        Log(LogLevel::Error, "script_math", "no memory for the stub; off");
        return;
    }
    memcpy(stub, code.data(), code.size());
    unsigned char jump[scriptmath::kStolen] = {0xFF, 0x25, 0, 0, 0, 0};
    const uint64_t to = reinterpret_cast<uint64_t>(stub);
    memcpy(jump + 6, &to, sizeof(to));
    if (!WriteCode(at, jump, sizeof(jump))) {
        Log(LogLevel::Error, "script_math", "could not patch the remainder at +%llX; off", Rva(at));
        return;
    }
    g_scriptMathInstalled = true;
    g_scriptMathAt = at;
    Log(LogLevel::Info, "script_math", "on: x %% 0 in script math answers 0 (remainder at +%llX)", Rva(at));
}

// From the summary thread, in every build: a warning when scripts divided by zero since the last one.
void LogScriptMathStats() {
    const int64_t n = g_scriptMathZero;
    if (n == g_scriptMathZeroLogged)
        return;
    Log(LogLevel::Warn, "script_math",
        "%lld remainder(s) by zero in script math so far (`@[ x %% 0 ]`), answered 0 instead of crashing; "
        "error.log does not name the file", static_cast<long long>(n));
    g_scriptMathZeroLogged = n;
}
