#pragma once

#include "core/generic/EventBus.h"
#include "core/model/RunState.h"
#include "core/multiplayer/NetTransport.h"
#include <cstdint>
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

namespace spire {

struct CliOptions {
    std::string savePath = "save_run.json";
    bool quiet = false;
    bool showPrompt = true;
    bool autoPoll = false;
    bool godMode = false;
};

/**
 * @brief Ultra-dense, Linux-style pure CLI/TUI frontend sharing 100% of headless spire_core.
 *        Zero Cocos2d-x dependencies, zero animations, zero decorative formatting.
 */
class CliApp {
public:
    explicit CliApp(CliOptions opt = {});
    ~CliApp();

    CliApp(const CliApp&) = delete;
    CliApp& operator=(const CliApp&) = delete;

    RunState& run() noexcept { return run_; }
    const RunState& run() const noexcept { return run_; }
    std::shared_ptr<NetMultiplayerTransport> net() const { return net_; }
    bool isGodMode() const noexcept { return godMode_; }
    bool quitRequested() const noexcept { return quitRequested_; }

    // Executes one input line (supports ';' chaining and '#' comments outside #<uid> refs).
    bool executeLine(const std::string& line, std::ostream& out);

    // Executes a single command string without trailing state dump.
    bool executeCommand(const std::string& cmdLine, std::ostream& out, bool* outMutated = nullptr);

    void dumpState(std::ostream& out) const;
    void dumpHelp(std::ostream& out) const;
    void dumpList(const std::string& what, std::ostream& out) const;
    bool dumpLookup(const std::string& defId, std::ostream& out) const;

    // Polls multiplayer lobby/snapshots/commands; returns true if any state changed.
    bool pollMultiplayer(std::ostream* out = nullptr);

    int runInteractive(std::istream& in, std::ostream& out);

private:
    struct PendingDeckPick {
        bool active = false;
        bool isNeow = false;
        bool isRest = false;
        bool isShop = false;
        bool isGodEvent = false;
        std::string choiceId;
        std::string op; // upg | rm | tr
    };

    void attachEventLogger();
    void flushSoloCombat();
    bool dispatchGameCommand(GameCommand cmd, std::ostream& out);
    void emitEventLog(std::ostream& out);
    void logVisualEvents(const std::vector<NetVisualEvent>& events);
    void dumpLobbyState(std::ostream& out) const;
    void dumpPendingDeckPick(std::ostream& out) const;

    bool handleNew(const std::vector<std::string>& args, std::ostream& out);
    bool handleLoad(const std::vector<std::string>& args, std::ostream& out);
    bool handleSave(const std::vector<std::string>& args, std::ostream& out);
    bool handlePlay(const std::vector<std::string>& args, std::ostream& out);
    bool handlePotion(const std::vector<std::string>& args, std::ostream& out);
    bool handlePick(const std::vector<std::string>& args, std::ostream& out);
    bool handleEndTurn(const std::vector<std::string>& args, std::ostream& out);
    bool handleGo(const std::vector<std::string>& args, std::ostream& out);
    bool handleChoice(const std::vector<std::string>& args, std::ostream& out);
    bool handleForward(const std::vector<std::string>& args, std::ostream& out);
    bool handleMp(const std::vector<std::string>& args, std::ostream& out);
    bool handleGod(const std::vector<std::string>& args, std::ostream& out);

    int monsterIndexByUid(MonsterInstanceId uid) const;
    MonsterInstanceId resolveMonsterTarget(const std::string& tok, bool* outOk = nullptr) const;
    CardInstanceId resolveHandCard(const std::string& tok, bool* outOk = nullptr) const;
    CardInstanceId resolveDeckCard(const std::string& tok, bool* outOk = nullptr) const;

    RunState run_;
    CliOptions opt_;
    std::shared_ptr<NetMultiplayerTransport> net_;
    PendingDeckPick pendingDeckPick_;
    std::vector<TypedEventBus::ScopedSubscription> eventSubs_;
    std::vector<std::string> evLog_;
    bool capturingEvents_ = false;
    bool godMode_ = false;
    bool quitRequested_ = false;
    std::uint64_t nextClientReqId_ = 0;
};

} // namespace spire
