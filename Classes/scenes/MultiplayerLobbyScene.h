#pragma once

#include "cocos2d.h"
#include "core/multiplayer/NetTransport.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace spire {

class TouchInputField;

class MultiplayerLobbyScene : public cocos2d::Scene {
public:
    static cocos2d::Scene* createScene();
    bool init() override;
    void update(float dt) override;
    CREATE_FUNC(MultiplayerLobbyScene);

private:
    void rebuildCurrentView();
    void buildEntryBrowser();
    void buildWaitingRoom(const LobbyState& st);
    void buildCharacterSelect(const LobbyState& st);
    void refreshLanList();
    void updateHeroShowcase(CharacterClass cls);
    void setStatus(const std::string& msg, bool isError = false);
    void leaveLobbyToEntry(const std::string& reason = "");
    std::string buildLobbySignature(const LobbyState& st) const;
    std::string buildLanSignature(const std::vector<DiscoveredLanRoom>& rooms) const;

    cocos2d::Node* contentLayer_ = nullptr;
    cocos2d::Label* statusLabel_ = nullptr;
    cocos2d::Node* lanListNode_ = nullptr;

    std::shared_ptr<NetMultiplayerTransport> net_;
    LanDiscoveryScanner scanner_;

    LobbyPhase renderedPhase_ = LobbyPhase::Disconnected;
    std::string lastLobbySig_;
    std::string lastLanSig_;
    float lanRefreshTimer_ = 0.0f;

    std::string nickname_;
    std::string ipInput_ = "127.0.0.1:27555";
    std::string portInput_ = "27555";
    std::string seedInput_;
    std::string statusText_;
    bool statusIsError_ = false;

    // Cross-platform touch-friendly input fields (EditBox on mobile, DrawNode+Label on desktop)
    TouchInputField* nickField_ = nullptr;
    TouchInputField* portField_ = nullptr;
    TouchInputField* seedField_ = nullptr;
    TouchInputField* ipField_ = nullptr;

    // Character select showcase refs
    cocos2d::Sprite* heroShowcase_ = nullptr;
    cocos2d::Label* heroNameLabel_ = nullptr;
    cocos2d::Label* heroMetaLabel_ = nullptr;
    cocos2d::Sprite* starterRelicIcon_ = nullptr;
    cocos2d::Label* starterRelicLabel_ = nullptr;
    cocos2d::Label* charDescLabel_ = nullptr;
    cocos2d::Sprite* crestRing_ = nullptr;
    CharacterClass localPreviewHero_ = CharacterClass::Ironclad;
};

} // namespace spire
