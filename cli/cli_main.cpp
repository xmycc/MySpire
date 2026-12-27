#include "cli/CliApp.h"
#include "core/model/ContentDatabase.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace {

bool stdinIsTty() {
#ifdef _WIN32
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

std::string resolveDataDir(const std::string& explicitDir, const char* argv0) {
    namespace fs = std::filesystem;
    std::vector<fs::path> candidates;
    if (!explicitDir.empty()) {
        candidates.emplace_back(explicitDir);
    }
    candidates.emplace_back("Resources/data");
    if (argv0 && argv0[0] != '\0') {
        std::error_code ec;
        const fs::path exeDir = fs::absolute(fs::path(argv0), ec).parent_path();
        if (!ec) {
            candidates.push_back(exeDir / "Resources" / "data");
            candidates.push_back(exeDir / ".." / "Resources" / "data");
            candidates.push_back(exeDir / ".." / ".." / "Resources" / "data");
        }
    }
#ifdef SPIRE_DATA_DIR
    candidates.emplace_back(SPIRE_DATA_DIR);
#endif
    for (const auto& p : candidates) {
        std::error_code ec;
        if (fs::is_regular_file(p / "cards.json", ec)) {
            return p.string();
        }
    }
    return explicitDir.empty() ? "Resources/data" : explicitDir;
}

void printUsage(std::ostream& out) {
    out << "usage: spire_cli [--data <dir>] [--save <path>] [--new <hero> [seed]] "
           "[--act <overgrowth|underdocks|auto>] [--asc <0..10>] [--god] "
           "[--load [path]] [--exec \"<cmds>\"] [-q|--quiet] [--no-prompt] [--auto-poll] [-h|--help]\n";
}

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    std::string dataDirArg;
    std::string execCmds;
    std::string newHero;
    std::string newSeed;
    std::string actArg;
    std::string ascArg;
    bool hasNew = false;
    bool hasLoad = false;
    std::string loadPath;
    spire::CliOptions opt;
    opt.showPrompt = stdinIsTty();

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "-h" || a == "--help") {
            printUsage(std::cout);
            return 0;
        } else if (a == "--data" && i + 1 < argc) {
            dataDirArg = argv[++i];
        } else if (a == "--save" && i + 1 < argc) {
            opt.savePath = argv[++i];
        } else if (a == "--new") {
            hasNew = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                newHero = argv[++i];
                if (i + 1 < argc && argv[i + 1][0] != '-') {
                    newSeed = argv[++i];
                }
            }
        } else if (a == "--act" && i + 1 < argc) {
            actArg = argv[++i];
        } else if (a == "--asc" && i + 1 < argc) {
            ascArg = argv[++i];
        } else if (a == "--god") {
            opt.godMode = true;
        } else if (a == "--load") {
            hasLoad = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                loadPath = argv[++i];
            }
        } else if (a == "--exec" && i + 1 < argc) {
            execCmds = argv[++i];
        } else if (a == "-q" || a == "--quiet") {
            opt.quiet = true;
        } else if (a == "--no-prompt") {
            opt.showPrompt = false;
        } else if (a == "--auto-poll") {
            opt.autoPoll = true;
        } else {
            std::cerr << "ERR arg " << a << '\n';
            printUsage(std::cerr);
            return 1;
        }
    }

    const std::string dataDir = resolveDataDir(dataDirArg, argc > 0 ? argv[0] : nullptr);
    std::string err;
    if (!spire::ContentDatabase::instance().loadFromDirectory(dataDir, &err)) {
        std::cerr << "ERR data " << dataDir << " " << err << '\n';
        return 1;
    }

    const std::filesystem::path modsDir = std::filesystem::path(dataDir).parent_path() / "mods";
    std::error_code ec;
    if (std::filesystem::is_directory(modsDir, ec)) {
        spire::ContentDatabase::instance().loadModsFromDirectory(modsDir.string(), nullptr, nullptr);
    }

    spire::CliApp app(opt);

    if (hasNew) {
        std::string cmd = "n";
        if (!newHero.empty()) cmd += " " + newHero;
        if (!newSeed.empty()) cmd += " " + newSeed;
        if (!actArg.empty()) cmd += " --act " + actArg;
        if (!ascArg.empty()) cmd += " --asc " + ascArg;
        if (!app.executeLine(cmd, std::cout)) return 1;
    } else if (hasLoad) {
        std::string cmd = "l";
        if (!loadPath.empty()) cmd += " " + loadPath;
        if (!app.executeLine(cmd, std::cout)) return 1;
    }

    if (!execCmds.empty()) {
        return app.executeLine(execCmds, std::cout) ? 0 : 1;
    }

    return app.runInteractive(std::cin, std::cout);
}
