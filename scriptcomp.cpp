// cl.exe /EHsc /std:c++17 /O2 /MT /Fe:scriptcomp.exe scriptcomp.cpp

#include <windows.h>
#include <string>
#include <vector>
#include <fstream>
#include <iostream>
#include <sstream>
#include <filesystem>
#include <algorithm>
#include <random>
#include <iomanip>
#include <cstdint>

namespace fs = std::filesystem;

enum class ScriptType { VBS, HTA, CMD, JS, UNKNOWN };
struct Options {
    std::string output;
    std::string icon;
    bool stripComments = true;
    bool xorEncrypt    = true;
    bool showConsole   = false;
    bool tinyExe       = true;
    std::string prodName, prodVer, company, desc;
};
ScriptType DetectType(const std::string& f) {
    std::string ext = fs::path(f).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    if (ext == ".vbs") return ScriptType::VBS;
    if (ext == ".hta") return ScriptType::HTA;
    if (ext == ".cmd" || ext == ".bat") return ScriptType::CMD;
    if (ext == ".js") return ScriptType::JS;
    return ScriptType::UNKNOWN;
}
std::string ReadFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) { std::cerr << "[-] Can't open: " << p << "\n"; return ""; }
    return { std::istreambuf_iterator<char>(f), {} };
}
std::string StripVBS(const std::string& s) {
    std::istringstream in(s); std::ostringstream out; std::string line;
    while (std::getline(in, line)) {
        bool q = false; std::string c;
        for (size_t i = 0; i < line.size(); i++) {
            if (line[i] == '"') { q = !q; c += line[i]; }
            else if (line[i] == '\'' && !q) break;
            else c += line[i];
        }
        size_t f2 = c.find_first_not_of(" \t");
        if (f2 != std::string::npos) {
            std::string chk = c.substr(f2);
            if (chk.size() >= 3) {
                std::string p2 = chk.substr(0, 3);
                std::transform(p2.begin(), p2.end(), p2.begin(), ::toupper);
                if (p2 == "REM" && (chk.size() == 3 || chk[3] == ' ' || chk[3] == '\t')) continue;
            }
        }
        c.erase(c.find_last_not_of(" \t\r\n") + 1);
        if (!c.empty()) out << c << "\n";
    }
    return out.str();
}
std::string StripCMD(const std::string& s) {
    std::istringstream in(s); std::ostringstream out; std::string line;
    while (std::getline(in, line)) {
        size_t f2 = line.find_first_not_of(" \t");
        if (f2 == std::string::npos) continue;
        std::string chk = line.substr(f2);
        if (chk.size() >= 3) {
            std::string p2 = chk.substr(0, 3);
            std::transform(p2.begin(), p2.end(), p2.begin(), ::toupper);
            if (p2 == "REM" && (chk.size() == 3 || chk[3] == ' ' || chk[3] == '\t')) continue;
        }
        if (chk.size() >= 2 && chk[0] == ':' && chk[1] == ':') continue;
        out << line << "\n";
    }
    return out.str();
}
std::string StripJS(const std::string& s) {
    std::ostringstream out; size_t i = 0; bool q = false; char qc = 0;
    while (i < s.size()) {
        if (!q && (s[i] == '"' || s[i] == '\'')) { q = true; qc = s[i]; out << s[i]; i++; continue; }
        if (q) {
            if (s[i] == '\\' && i + 1 < s.size()) { out << s[i] << s[i + 1]; i += 2; continue; }
            if (s[i] == qc) q = false;
            out << s[i]; i++; continue;
        }
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') { while (i < s.size() && s[i] != '\n') i++; continue; }
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '*') { i += 2; while (i + 1 < s.size() && !(s[i] == '*' && s[i + 1] == '/')) i++; if (i + 1 < s.size()) i += 2; continue; }
        out << s[i]; i++;
    }
    return out.str();
}
std::string StripComments(const std::string& s, ScriptType t) {
    switch (t) {
    case ScriptType::VBS: return StripVBS(s);
    case ScriptType::CMD: return StripCMD(s);
    case ScriptType::JS:  return StripJS(s);
    default: return s;
    }
}
void XorData(std::vector<uint8_t>& data, uint32_t key) {
    uint32_t k = key;
    for (size_t i = 0; i < data.size(); i++) {
        k = k * 1103515245 + 12345;
        data[i] ^= (uint8_t)((k >> 16) & 0xFF);
    }
}
std::string MakeCArray(const std::vector<uint8_t>& data) {
    std::ostringstream o;
    o << "{\n    ";
    for (size_t i = 0; i < data.size(); i++) {
        o << "0x" << std::hex << std::setfill('0') << std::setw(2) << (int)data[i];
        if (i + 1 < data.size()) o << ",";
        if ((i + 1) % 20 == 0 && i + 1 < data.size()) o << "\n    ";
    }
    o << std::dec << "\n}";
    return o.str();
}
std::string GenerateStub(ScriptType type, const Options& opts,
    const std::vector<uint8_t>& payload, uint32_t xorKey) {
    std::ostringstream s;
    const char* ext = ".vbs";
    const char* prefix = "vbs";
    switch (type) {
    case ScriptType::VBS: ext = ".vbs"; prefix = "vbs"; break;
    case ScriptType::HTA: ext = ".hta"; prefix = "hta"; break;
    case ScriptType::CMD: ext = ".cmd"; prefix = "cmd"; break;
    case ScriptType::JS:  ext = ".js";  prefix = "jsc"; break;
    default: break;
    }
    if (opts.tinyExe) {
        s << "/* ScriptCompiler v2.3 — No CRT stub */\n";
        s << "#define WIN32_LEAN_AND_MEAN\n";
        s << "#include <windows.h>\n\n";
        s << "#ifdef _MSC_VER\n";
        s << "#pragma function(memset)\n";
        s << "#pragma function(memcpy)\n";
        s << "#endif\n\n";
        s << R"(void* __cdecl memset(void* dst, int val, size_t n) {
    unsigned char* d = (unsigned char*)dst;
    size_t i;
    for (i = 0; i < n; i++) d[i] = (unsigned char)val;
    return dst;
}

void* __cdecl memcpy(void* dst, const void* src, size_t n) {
    unsigned char* d = (unsigned char*)dst;
    const unsigned char* s2 = (const unsigned char*)src;
    size_t i;
    for (i = 0; i < n; i++) d[i] = s2[i];
    return dst;
}
#define my_strlen lstrlenA
#define my_strcpy lstrcpyA
#define my_strcat lstrcatA
static char* my_strrchr(char* s2, char c) {
    char* last = 0;
    while (*s2) { if (*s2 == c) last = s2; s2++; }
    return last;
}

)";
        s << "static unsigned char g_data[" << payload.size() << "] = "
            << MakeCArray(payload) << ";\n\n";
        s << "static const unsigned int g_size = " << payload.size() << "U;\n";
        s << "static const unsigned int g_key = " << xorKey << "U;\n\n";
        s << R"(static void Decrypt(unsigned char* data, unsigned int size, unsigned int key) {
    unsigned int k = key;
    unsigned int i;
    for (i = 0; i < size; i++) {
        k = k * 1103515245U + 12345U;
        data[i] ^= (unsigned char)((k >> 16) & 0xFF);
    }
}
)";
        s << "void __stdcall Entry(void) {\n";
        s << "    char tmpDir[MAX_PATH];\n";
        s << "    char tmpFile[MAX_PATH];\n";
        s << "    char cmdLine[MAX_PATH * 3];\n";
        s << "    char* dot;\n";
        s << "    HANDLE hFile;\n";
        s << "    DWORD written;\n";
        s << "    STARTUPINFOA si;\n";
        s << "    PROCESS_INFORMATION pi;\n";
        s << "    BOOL ok;\n\n";
        s << "    Decrypt(g_data, g_size, g_key);\n\n";
        s << "    GetTempPathA(MAX_PATH, tmpDir);\n";
        s << "    GetTempFileNameA(tmpDir, \"" << prefix << "\", 0, tmpFile);\n";
        s << "    dot = my_strrchr(tmpFile, '.');\n";
        s << "    if (dot) my_strcpy(dot, \"" << ext << "\");\n\n";
        s << "    hFile = CreateFileA(tmpFile, GENERIC_WRITE, 0, NULL,\n";
        s << "                        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);\n";
        s << "    if (hFile == INVALID_HANDLE_VALUE) { ExitProcess(1); }\n";
        s << "    WriteFile(hFile, g_data, g_size, &written, NULL);\n";
        s << "    CloseHandle(hFile);\n\n";
        s << "    cmdLine[0] = '\\0';\n";
        switch (type) {
        case ScriptType::VBS:
            s << "    my_strcat(cmdLine, \"wscript.exe //NoLogo \\\"\");\n";
            break;
        case ScriptType::HTA:
            s << "    my_strcat(cmdLine, \"mshta.exe \\\"\");\n";
            break;
        case ScriptType::CMD:
            s << "    my_strcat(cmdLine, \"cmd.exe /c \\\"\");\n";
            break;
        case ScriptType::JS:
            s << "    my_strcat(cmdLine, \"wscript.exe //NoLogo //E:JScript \\\"\");\n";
            break;
        default: break;
        }
        s << "    my_strcat(cmdLine, tmpFile);\n";
        s << "    my_strcat(cmdLine, \"\\\"\");\n\n";

        s << "    memset(&si, 0, sizeof(si));\n";
        s << "    si.cb = sizeof(si);\n";
        if (type != ScriptType::HTA && !opts.showConsole) {
            s << "    si.dwFlags = STARTF_USESHOWWINDOW;\n";
            s << "    si.wShowWindow = SW_HIDE;\n";
        }
        s << "\n    ok = CreateProcessA(NULL, cmdLine, NULL, NULL, FALSE,\n";
        if (type != ScriptType::HTA && !opts.showConsole) {
            s << "                         CREATE_NO_WINDOW,\n";
        }
        else {
            s << "                         0,\n";
        }
        s << "                         NULL, NULL, &si, &pi);\n\n";

        s << "    if (ok) {\n";
        s << "        WaitForSingleObject(pi.hProcess, INFINITE);\n";
        s << "        CloseHandle(pi.hProcess);\n";
        s << "        CloseHandle(pi.hThread);\n";
        s << "    }\n\n";

        s << "    Sleep(200);\n";
        s << "    DeleteFileA(tmpFile);\n\n";

        // Wipe payload
        s << "    {\n";
        s << "        volatile unsigned char* p = g_data;\n";
        s << "        unsigned int i;\n";
        s << "        for (i = 0; i < g_size; i++) p[i] = 0;\n";
        s << "    }\n\n";

        s << "    ExitProcess(0);\n";
        s << "}\n";

    }
    else {
        // ===== NORMAL MODE: with CRT =====
        s << "/* ScriptCompiler v2.3 */\n";
        s << "#define WIN32_LEAN_AND_MEAN\n";
        s << "#include <windows.h>\n";
        s << "#include <stdlib.h>\n";
        s << "#include <string.h>\n\n";
        s << "static unsigned char g_data[" << payload.size() << "] = "
            << MakeCArray(payload) << ";\n\n";
        s << "static const unsigned int g_size = " << payload.size() << "U;\n";
        s << "static const unsigned int g_key = " << xorKey << "U;\n\n";
        s << R"(static void Decrypt(unsigned char* data, unsigned int size, unsigned int key) {
    unsigned int k = key;
    unsigned int i;
    for (i = 0; i < size; i++) {
        k = k * 1103515245U + 12345U;
        data[i] ^= (unsigned char)((k >> 16) & 0xFF);
    }
}
)";
        if (opts.showConsole) {
            s << "int main(int argc, char* argv[]) {\n";
        }
        else {
            s << "int WINAPI WinMain(HINSTANCE hI, HINSTANCE hP, LPSTR lp, int n) {\n";
        }
        s << "    char tmpDir[MAX_PATH];\n";
        s << "    char tmpFile[MAX_PATH];\n";
        s << "    char cmdLine[MAX_PATH * 3];\n";
        s << "    char* dot;\n";
        s << "    HANDLE hFile;\n";
        s << "    DWORD written;\n";
        s << "    STARTUPINFOA si;\n";
        s << "    PROCESS_INFORMATION pi;\n";
        s << "    BOOL ok;\n\n";

        s << "    Decrypt(g_data, g_size, g_key);\n\n";

        s << "    GetTempPathA(MAX_PATH, tmpDir);\n";
        s << "    GetTempFileNameA(tmpDir, \"" << prefix << "\", 0, tmpFile);\n";
        s << "    dot = strrchr(tmpFile, '.');\n";
        s << "    if (dot) strcpy(dot, \"" << ext << "\");\n\n";

        s << "    hFile = CreateFileA(tmpFile, GENERIC_WRITE, 0, NULL,\n";
        s << "                        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);\n";
        s << "    if (hFile == INVALID_HANDLE_VALUE) return 1;\n";
        s << "    WriteFile(hFile, g_data, g_size, &written, NULL);\n";
        s << "    CloseHandle(hFile);\n\n";

        s << "    cmdLine[0] = '\\0';\n";
        switch (type) {
        case ScriptType::VBS:
            s << "    strcat(cmdLine, \"wscript.exe //NoLogo \\\"\");\n";
            break;
        case ScriptType::HTA:
            s << "    strcat(cmdLine, \"mshta.exe \\\"\");\n";
            break;
        case ScriptType::CMD:
            s << "    strcat(cmdLine, \"cmd.exe /c \\\"\");\n";
            break;
        case ScriptType::JS:
            s << "    strcat(cmdLine, \"wscript.exe //NoLogo //E:JScript \\\"\");\n";
            break;
        default: break;
        }
        s << "    strcat(cmdLine, tmpFile);\n";
        s << "    strcat(cmdLine, \"\\\"\");\n\n";

        s << "    memset(&si, 0, sizeof(si));\n";
        s << "    si.cb = sizeof(si);\n";
        if (type != ScriptType::HTA && !opts.showConsole) {
            s << "    si.dwFlags = STARTF_USESHOWWINDOW;\n";
            s << "    si.wShowWindow = SW_HIDE;\n";
        }
        s << "\n    ok = CreateProcessA(NULL, cmdLine, NULL, NULL, FALSE,\n";
        if (type != ScriptType::HTA && !opts.showConsole)
            s << "                         CREATE_NO_WINDOW,\n";
        else
            s << "                         0,\n";
        s << "                         NULL, NULL, &si, &pi);\n\n";
        s << "    if (ok) {\n";
        s << "        WaitForSingleObject(pi.hProcess, INFINITE);\n";
        s << "        CloseHandle(pi.hProcess);\n";
        s << "        CloseHandle(pi.hThread);\n";
        s << "    }\n\n";
        s << "    Sleep(200);\n";
        s << "    DeleteFileA(tmpFile);\n";
        s << "    SecureZeroMemory(g_data, g_size);\n";
        s << "    return 0;\n";
        s << "}\n";
    }
    return s.str();
}
std::string GenRC(const Options& o) {
    std::ostringstream rc;
    if (!o.icon.empty()) {
        std::string ip = o.icon;
        std::replace(ip.begin(), ip.end(), '\\', '/');
        rc << "1 ICON \"" << ip << "\"\n\n";
    }
    rc << "1 VERSIONINFO\nFILEVERSION 1,0,0,0\nPRODUCTVERSION 1,0,0,0\nBEGIN\n"
        << "  BLOCK \"StringFileInfo\"\n  BEGIN\n    BLOCK \"040904B0\"\n    BEGIN\n";
    if (!o.prodName.empty()) rc << "      VALUE \"ProductName\", \"" << o.prodName << "\\0\"\n";
    if (!o.prodVer.empty())  rc << "      VALUE \"ProductVersion\", \"" << o.prodVer << "\\0\"\n";
    if (!o.company.empty())  rc << "      VALUE \"CompanyName\", \"" << o.company << "\\0\"\n";
    if (!o.desc.empty())     rc << "      VALUE \"FileDescription\", \"" << o.desc << "\\0\"\n";
    rc << "    END\n  END\n  BLOCK \"VarFileInfo\"\n  BEGIN\n"
        << "    VALUE \"Translation\", 0x0409, 0x04B0\n  END\nEND\n";
    return rc.str();
}
bool Build(const std::string& stub, const Options& opts) {
    char tmp[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    std::string base = std::string(tmp) + "sc2_" + std::to_string(GetTickCount());
    std::string srcFile = base + ".c";
    std::string rcFile = base + ".rc";
    std::string resFile = base + ".res";
    std::string objFile = base + ".obj";
    { std::ofstream f(srcFile); f << stub; }
    std::cout << "[*] Stub: " << stub.size() << " bytes\n";
    bool hasRes = !opts.icon.empty() || !opts.prodName.empty() || !opts.desc.empty()
        || !opts.company.empty() || !opts.prodVer.empty();
    if (hasRes) { std::ofstream f(rcFile); f << GenRC(opts); }
    bool hasMSVC = (system("where cl.exe >nul 2>&1") == 0);
    bool hasGCC = (system("where g++ >nul 2>&1") == 0);
    if (!hasMSVC && !hasGCC) {
        std::cerr << "[-] No compiler!\n[!] Stub: " << srcFile << "\n";
        return false;
    }
    bool ok = false;
    std::string cmd;
    if (hasMSVC) {
        if (hasRes) {
            cmd = "rc.exe /nologo /fo\"" + resFile + "\" \"" + rcFile + "\"";
            std::cout << "[*] " << cmd << "\n";
            system(cmd.c_str());
        }
        cmd = "cl.exe /nologo /O1 /Os /GS- /MT /TC /c /Fo\"" + objFile + "\" \"" + srcFile + "\"";
        std::cout << "[*] " << cmd << "\n";
        if (system(cmd.c_str()) != 0) {
            std::cerr << "[-] Compile failed!\n[!] " << srcFile << "\n";
            return false;
        }
        cmd = "link.exe /nologo /OUT:\"" + opts.output + "\" \"" + objFile + "\"";
        if (hasRes && fs::exists(resFile)) cmd += " \"" + resFile + "\"";
        if (opts.tinyExe) {
            cmd += " /SUBSYSTEM:WINDOWS /ENTRY:Entry";
            cmd += " /NODEFAULTLIB";
            cmd += " /MERGE:.rdata=.text";
            cmd += " /OPT:REF /OPT:ICF";
            cmd += " kernel32.lib user32.lib";
        }
        else {
            cmd += opts.showConsole ? " /SUBSYSTEM:CONSOLE" : " /SUBSYSTEM:WINDOWS /ENTRY:WinMainCRTStartup";
            cmd += " kernel32.lib user32.lib";
        }
        std::cout << "[*] " << cmd << "\n";
        ok = (system(cmd.c_str()) == 0);

    }
    else {
        if (hasRes) {
            cmd = "windres \"" + rcFile + "\" -o \"" + resFile + "\"";
            std::cout << "[*] " << cmd << "\n";
            system(cmd.c_str());
        }

        if (opts.tinyExe) {
            cmd = "gcc -O2 -s -nostdlib -o \"" + opts.output + "\" \"" + srcFile + "\"";
            cmd += " -Wl,--entry,_Entry -lkernel32 -luser32";
        }
        else {
            cmd = "gcc -O2 -s -o \"" + opts.output + "\" \"" + srcFile + "\"";
        }
        if (hasRes && fs::exists(resFile)) cmd += " \"" + resFile + "\"";
        if (!opts.showConsole) cmd += " -mwindows";
        std::cout << "[*] " << cmd << "\n";
        ok = (system(cmd.c_str()) == 0);
    }
    if (ok) {
        auto sz = fs::file_size(opts.output);
        std::cout << "[+] OK: " << opts.output << " (" << sz << " bytes)\n";
        fs::remove(srcFile);
        fs::remove(rcFile);
        fs::remove(resFile);
        fs::remove(objFile);
    }
    else {
        std::cerr << "[-] Failed!\n[!] " << srcFile << "\n";
    }
    return ok;
}
void PrintHelp() {
    std::cout << R"(
ScriptCompiler v2.3 — .vbs/.hta/.cmd/.js -> .exe

  scriptcomp <input> [options]

  -o <path>         Output (default: <name>.exe)
  -i <path>         Icon (.ico)
  --no-strip        Keep comments
  --no-encrypt      No XOR encryption
  --no-tiny         Normal size (with CRT, +100KB)
  --console         Show console (implies --no-tiny)
  --name <s>        Product name
  --version <s>     Version
  --company <s>     Company
  --description <s> Description
)" << std::endl;
}

int main(int argc, char* argv[]) {
    if (argc < 2) { PrintHelp(); return 1; }
    Options opts;
    std::string input;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "-h" || a == "--help")        { PrintHelp(); return 0; }
        else if (a == "-o")                    { if (i + 1 < argc) opts.output = argv[++i]; }
        else if (a == "-i")                    { if (i + 1 < argc) opts.icon = argv[++i]; }
        else if (a == "--no-strip")            opts.stripComments = false;
        else if (a == "--no-encrypt")          opts.xorEncrypt = false;
        else if (a == "--no-tiny")             opts.tinyExe = false;
        else if (a == "--console")             { opts.showConsole = true; opts.tinyExe = false; }
        else if (a == "--name")                { if (i + 1 < argc) opts.prodName = argv[++i]; }
        else if (a == "--version")             { if (i + 1 < argc) opts.prodVer = argv[++i]; }
        else if (a == "--company")             { if (i + 1 < argc) opts.company = argv[++i]; }
        else if (a == "--description")         { if (i + 1 < argc) opts.desc = argv[++i]; }
        else if (a[0] != '-')                  input = a;
        else { std::cerr << "[-] Unknown: " << a << "\n"; return 1; }
    }
    if (input.empty()) { std::cerr << "[-] No input!\n"; return 1; }
    if (opts.output.empty()) opts.output = fs::path(input).stem().string() + ".exe";
    ScriptType type = DetectType(input);
    if (type == ScriptType::UNKNOWN) { std::cerr << "[-] Unknown type\n"; return 1; }
    const char* tn[] = { "VBScript","HTA","CMD","JScript","?" };
    std::cout << "[*] ScriptCompiler v2.3" << (opts.tinyExe ? " (tiny)" : "") << "\n";
    std::cout << "[*] Input: " << input << " (" << tn[(int)type] << ")\n";
    std::string src = ReadFile(input);
    if (src.empty()) return 1;
    std::cout << "[*] Original: " << src.size() << " bytes\n";
    if (opts.stripComments) {
        src = StripComments(src, type);
        std::cout << "[*] Stripped: " << src.size() << " bytes\n";
    }
    std::vector<uint8_t> payload(src.begin(), src.end());
    uint32_t xorKey = 0;
    if (opts.xorEncrypt) {
        std::random_device rd;
        xorKey = std::mt19937(rd())();
        if (xorKey == 0) xorKey = 0xDEADBEEF;
        XorData(payload, xorKey);
        std::vector<uint8_t> v = payload;
        XorData(v, xorKey);
        if (std::string(v.begin(), v.end()) != src) {
            std::cerr << "[-] XOR verify fail, using plain\n";
            payload = std::vector<uint8_t>(src.begin(), src.end());
            xorKey = 0;
        }
        else {
            std::cout << "[*] XOR 0x" << std::hex << xorKey << std::dec << " OK\n";
        }
    }

    std::string stub = GenerateStub(type, opts, payload, xorKey);
    return Build(stub, opts) ? 0 : 1;
}