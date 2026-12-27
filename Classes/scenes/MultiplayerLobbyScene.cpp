#include "scenes/MultiplayerLobbyScene.h"
#include "core/generic/Random.h"
#include "scenes/SceneNavigator.h"
#include "ui/AudioManager.h"
#include "ui/SpriteAnimator.h"
#include "ui/TouchInputField.h"
#include "ui/UiTheme.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <sstream>
#include <thread>

USING_NS_CC;

namespace spire {

namespace {

bool fileExistsLobby(const std::string& path) {
    return FileUtils::getInstance()->isFileExist(path);
}

std::string heroRelicPath(CharacterClass cls) {
    std::string preferred;
    switch (cls) {
        case CharacterClass::Ironclad:    preferred = "images/relics/relic_burning_blood.png"; break;
        case CharacterClass::Silent:      preferred = "images/relics/relic_ring_of_the_snake.png"; break;
        case CharacterClass::Necrobinder: preferred = "images/relics/relic_bound_phylactery.png"; break;
        case CharacterClass::Regent:      preferred = "images/relics/relic_crown_of_stars.png"; break;
        case CharacterClass::Defect:      preferred = "images/relics/relic_cracked_core.png"; break;
        case CharacterClass::Fool:        preferred = "images/relics/relic_song_bow.png"; break;
        case CharacterClass::Lumine:      preferred = "images/relics/relic_statue_resonance.png"; break;
    }
    if (!preferred.empty() && fileExistsLobby(preferred)) return preferred;
    if (cls == CharacterClass::Defect) return "images/relics/relic_crown_of_stars.png";
    if (cls == CharacterClass::Fool) return "images/relics/relic_ring_of_the_snake.png";
    if (cls == CharacterClass::Lumine) return "images/relics/relic_crown_of_stars.png";
    return "images/relics/relic_burning_blood.png";
}

Color3B heroColor(CharacterClass cls) {
    switch (cls) {
        case CharacterClass::Ironclad:    return theme::kGoldText;
        case CharacterClass::Silent:      return theme::kGreenText;
        case CharacterClass::Necrobinder: return Color3B(206, 152, 255);
        case CharacterClass::Regent:      return Color3B(130, 214, 255);
        case CharacterClass::Defect:      return Color3B(108, 232, 255);
        case CharacterClass::Fool:        return Color3B(255, 206, 108);
        case CharacterClass::Lumine:      return Color3B(236, 228, 255);
    }
    return theme::kCreamText;
}

const char* heroShortDesc(CharacterClass cls) {
    switch (cls) {
        case CharacterClass::Ironclad:    return "80 HP · 燃烧之血：战后回 6 血。擅长力量爆发与高额格挡。";
        case CharacterClass::Silent:      return "70 HP · 蛇之戒指：首回合多抽 2 牌。擅长剧毒与小刀连击。";
        case CharacterClass::Necrobinder: return "66 HP · 束魂护符匣：每回合召唤奥斯蒂。擅长厄运与召唤护主。";
        case CharacterClass::Regent:      return "75 HP · 神圣王权：开局获 3 星辰。擅长星辰资源与锻造兵器。";
        case CharacterClass::Defect:      return "75 HP · 破损核心：开局引导闪电球。擅长充能球与集中连携。";
        case CharacterClass::Fool:        return "77 HP · 歌谣长弓：擅长箭矢射击、瞄准穿刺与拔矢回收爆发。";
        case CharacterClass::Lumine:      return "74 HP · 七天神像的共鸣：操控七元素附着与全部元素反应连携。";
    }
    return "";
}

std::string runMetaSummary() {
    const auto& r = SceneNavigator::instance().run();
    const std::string branch = r.useFixedAct1Branch()
                                   ? (r.act1BranchPref() == ActId::Underdocks ? "第一幕: 暗港" : "第一幕: 密林")
                                   : "第一幕: 随机(密林/暗港)";
    return branch + "  ·  进阶 A" + std::to_string(r.ascensionLevel());
}

} // namespace

Scene* MultiplayerLobbyScene::createScene() {
    return MultiplayerLobbyScene::create();
}

bool MultiplayerLobbyScene::init() {
    if (!Scene::init()) return false;

    const auto tag = static_cast<unsigned int>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count() % 9000 + 1000);
    nickname_ = "Player" + std::to_string(tag);
    portInput_ = std::to_string(kDefaultMultiplayerPort);
    ipInput_ = "127.0.0.1:" + portInput_;
    const std::string& savedCloud = SceneNavigator::instance().settings().cloudServer;
    cloudServerInput_ = savedCloud.empty() ? std::string(kDefaultCloudServerAddress) : savedCloud;
    cloudFetch_ = std::make_shared<CloudFetchState>();
    lanScan_ = std::make_shared<LanScanState>();
    cloudTab_ = true;

    auto* bg = UiTheme::makeSpriteOrFallback("images/bg/bg_title.png", Size(1280, 720), Color4B(14, 16, 28, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    bg->setColor(Color3B(165, 175, 200));
    addChild(bg, 0);

    AudioManager::instance().playBgm("bgm_lobby", true);

    auto* headerShadow = UiTheme::makeLabel("多人联机大厅 (2-4人)", 38.0f, Color3B(12, 10, 14));
    headerShadow->setPosition(Vec2(642.0f, 666.0f));
    addChild(headerShadow, 1);

    auto* header = UiTheme::makeLabel("多人联机大厅 (2-4人)", 38.0f, theme::kGoldText);
    header->setPosition(Vec2(640.0f, 668.0f));
    addChild(header, 2);

    auto* divider = UiTheme::makeSpriteOrFallback("images/ui/title_divider.png", Size(520, 30), Color4B(240, 200, 90, 180));
    divider->setScale(0.86f);
    divider->setPosition(Vec2(640.0f, 630.0f));
    addChild(divider, 2);

    contentLayer_ = Node::create();
    addChild(contentLayer_, 5);

    statusLabel_ = UiTheme::makeLabel("支持远程云服务器联机 (房间号/公开列表)，也可切换局域网/IP 直连。", 16.0f, theme::kCreamText);
    statusLabel_->setDimensions(1120.0f, 28.0f);
    statusLabel_->setHorizontalAlignment(TextHAlignment::CENTER);
    statusLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    statusLabel_->setOverflow(Label::Overflow::SHRINK);
    statusLabel_->setPosition(Vec2(640.0f, 44.0f));
    addChild(statusLabel_, 10);

    net_ = SceneNavigator::instance().netTransport();
    if (!net_ || !net_->isConnected()) {
        net_.reset();
        scanner_.start(kDefaultLanDiscoveryPort);
        requestCloudRoomsRefresh();
    }

    rebuildCurrentView();
    scheduleUpdate();
    return true;
}

void MultiplayerLobbyScene::setStatus(const std::string& msg, bool isError) {
    statusText_ = msg;
    statusIsError_ = isError;
    if (statusLabel_) {
        statusLabel_->setString(msg);
        statusLabel_->setColor(isError ? theme::kRedText : theme::kGoldText);
    }
}

void MultiplayerLobbyScene::leaveLobbyToEntry(const std::string& reason) {
    if (net_) {
        net_->shutdown();
        net_.reset();
    }
    SceneNavigator::instance().setNetTransport(nullptr);
    scanner_.start(kDefaultLanDiscoveryPort);
    lastLobbySig_.clear();
    renderedPhase_ = LobbyPhase::Disconnected;
    if (!reason.empty()) {
        setStatus(reason, true);
    } else {
        setStatus("已退出房间。", false);
    }
    rebuildCurrentView();
    if (cloudTab_) {
        requestCloudRoomsRefresh();
    }
}

std::string MultiplayerLobbyScene::buildLobbySignature(const LobbyState& st) const {
    std::ostringstream oss;
    oss << st.lobbyVersion << '|' << static_cast<int>(st.phase) << '|' << st.roomCode << '|' << st.roomName << '|' << st.port << '|' << st.seed << '|';
    for (const auto& m : st.members) {
        oss << m.playerId.value() << ',' << m.displayName << ',' << static_cast<int>(m.heroClass)
            << ',' << (m.connected ? 1 : 0) << ',' << (m.ready ? 1 : 0) << ';';
    }
    return oss.str();
}

std::string MultiplayerLobbyScene::buildLanSignature(const std::vector<DiscoveredLanRoom>& rooms) const {
    std::ostringstream oss;
    for (const auto& r : rooms) {
        oss << r.hostIp << ':' << r.port << '|' << r.roomName << '|' << r.playerCount << '|' << (r.joinable ? 1 : 0) << ';';
    }
    return oss.str();
}

void MultiplayerLobbyScene::update(float dt) {
    if (net_) {
        if (!net_->isConnected()) {
            const std::string reason = net_->disconnectReason().empty() ? "连接已断开" : net_->disconnectReason();
            leaveLobbyToEntry(reason);
            return;
        }
        StartRunPayload sp;
        if (net_->consumeStartRun(sp) && sp.valid) {
            scanner_.stop();
            SceneNavigator::instance().setNetTransport(net_);
            SceneNavigator::instance().startCoopRunFromNetwork(sp.seed, sp.members);
            return;
        }
        const LobbyState st = net_->lobbyState();
        const std::string sig = buildLobbySignature(st);
        if (sig != lastLobbySig_ || st.phase != renderedPhase_) {
            lastLobbySig_ = sig;
            rebuildCurrentView();
        }
    } else {
        if (cloudTab_) {
            bool updated = false;
            {
                std::lock_guard<std::mutex> lk(cloudFetch_->mutex);
                if (cloudFetch_->hasResult) {
                    cloudFetch_->hasResult = false;
                    if (cloudFetch_->ok) {
                        cachedCloudRooms_ = cloudFetch_->rooms;
                        cloudRoomsHint_ = cachedCloudRooms_.empty()
                                              ? "当前云服务器暂无公开等待中的房间\n\n点击左侧「创建云端房间」生成 6 位房间号，\n分享给好友即可远程联机！"
                                              : "";
                    } else {
                        cachedCloudRooms_.clear();
                        cloudRoomsHint_ = "无法获取云端房间列表：\n" + cloudFetch_->error;
                    }
                    updated = true;
                }
            }
            if (updated) {
                refreshCloudListUI();
            }
        } else {
            bool scanUpdated = false;
            {
                std::lock_guard<std::mutex> lk(lanScan_->mutex);
                if (lanScan_->hasResult) {
                    lanScan_->hasResult = false;
                    lanScanning_ = false;
                    scanner_.mergeScannedRooms(lanScan_->rooms, 20000);
                    scanUpdated = true;
                }
            }
            if (scanUpdated) {
                lastLanSig_.clear();
                refreshLanList();
            }
            lanRefreshTimer_ += dt;
            if (lanRefreshTimer_ >= 0.35f) {
                lanRefreshTimer_ = 0.0f;
                const auto rooms = scanner_.rooms();
                const std::string lsig = buildLanSignature(rooms);
                if (lsig != lastLanSig_) {
                    lastLanSig_ = lsig;
                    refreshLanList();
                }
            }
        }
    }
}

void MultiplayerLobbyScene::rebuildCurrentView() {
    contentLayer_->removeAllChildren();
    nickField_ = nullptr;
    cloudServerField_ = nullptr;
    roomCodeField_ = nullptr;
    portField_ = nullptr;
    seedField_ = nullptr;
    ipField_ = nullptr;
    lanListNode_ = nullptr;
    cloudListNode_ = nullptr;
    heroShowcase_ = nullptr;
    heroNameLabel_ = nullptr;
    heroMetaLabel_ = nullptr;
    starterRelicIcon_ = nullptr;
    starterRelicLabel_ = nullptr;
    charDescLabel_ = nullptr;
    crestRing_ = nullptr;

    if (!net_ || !net_->isConnected()) {
        renderedPhase_ = LobbyPhase::Disconnected;
        buildEntryBrowser();
        return;
    }

    const LobbyState st = net_->lobbyState();
    renderedPhase_ = st.phase;
    lastLobbySig_ = buildLobbySignature(st);
    if (st.phase == LobbyPhase::CharacterSelect) {
        buildCharacterSelect(st);
    } else {
        buildWaitingRoom(st);
    }
}

void MultiplayerLobbyScene::buildEntryBrowser() {
    auto unfocusAll = [this]() {
        if (nickField_) nickField_->setFocused(false);
        if (cloudServerField_) cloudServerField_->setFocused(false);
        if (roomCodeField_) roomCodeField_->setFocused(false);
        if (portField_) portField_->setFocused(false);
        if (seedField_) seedField_->setFocused(false);
        if (ipField_) ipField_->setFocused(false);
    };

    // 2-Tab Mode Selector above the panels
    auto* cloudTabBtn = UiTheme::makeButton("远程云服务器联机 (推荐)", Size(290.0f, 38.0f), [this]() {
        if (!cloudTab_) {
            cloudTab_ = true;
            rebuildCurrentView();
            requestCloudRoomsRefresh();
        }
    }, cloudTab_, 15.5f);
    cloudTabBtn->setPosition(Vec2(486.0f, 598.0f));
    contentLayer_->addChild(cloudTabBtn, 4);

    auto* lanTabBtn = UiTheme::makeButton("局域网 / IP 直连", Size(290.0f, 38.0f), [this]() {
        if (cloudTab_) {
            cloudTab_ = false;
            lastLanSig_.clear();
            rebuildCurrentView();
            requestLanActiveScan();
        }
    }, !cloudTab_, 15.5f);
    lanTabBtn->setPosition(Vec2(794.0f, 598.0f));
    contentLayer_->addChild(lanTabBtn, 4);

    if (cloudTab_) {
        buildCloudEntryContent(unfocusAll);
    } else {
        buildLanEntryContent(unfocusAll);
    }
}

void MultiplayerLobbyScene::buildCloudEntryContent(std::function<void()> unfocusAll) {
    // Left Panel: Identity + Cloud Create + Room Code Join (x = 58..524, y = 78..572)
    auto* leftPanel = UiTheme::makePanel(Size(466.0f, 494.0f));
    leftPanel->setPosition(Vec2(291.0f, 325.0f));
    leftPanel->setOpacity(232);
    contentLayer_->addChild(leftPanel, 1);

    auto* leftTitle = UiTheme::makeLabel("远程联机 (云服务器中继)", 21.0f, theme::kGoldText);
    leftTitle->setPosition(Vec2(291.0f, 544.0f));
    contentLayer_->addChild(leftTitle, 3);

    auto* nickLbl = UiTheme::makeLabel("玩家昵称", 14.5f, theme::kCreamText);
    nickLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    nickLbl->setPosition(Vec2(88.0f, 506.0f));
    contentLayer_->addChild(nickLbl, 3);

    nickField_ = TouchInputField::create(Size(290.0f, 34.0f), "输入玩家昵称...", 16,
                                         TouchInputField::FilterMode::AnySingleLine, 15.0f);
    nickField_->setPosition(Vec2(88.0f, 460.0f));
    nickField_->setText(nickname_);
    nickField_->setOnChanged([this](const std::string& v) { nickname_ = v; });
    contentLayer_->addChild(nickField_, 3);

    auto* randNickBtn = UiTheme::makeButton("随机昵称", Size(106.0f, 34.0f), [this]() {
        const auto tag = static_cast<unsigned int>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count() % 9000 + 1000);
        nickname_ = "Player" + std::to_string(tag);
        if (nickField_) nickField_->setText(nickname_);
    }, false, 14.0f);
    randNickBtn->setPosition(Vec2(438.0f, 477.0f));
    contentLayer_->addChild(randNickBtn, 3);

    auto* srvLbl = UiTheme::makeLabel("云服务器地址 (自动保存)", 14.5f, theme::kCreamText);
    srvLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    srvLbl->setPosition(Vec2(88.0f, 434.0f));
    contentLayer_->addChild(srvLbl, 3);

    cloudServerField_ = TouchInputField::create(Size(290.0f, 34.0f), kDefaultCloudServerAddress, 48,
                                                TouchInputField::FilterMode::HostPort, 14.5f);
    cloudServerField_->setPosition(Vec2(88.0f, 388.0f));
    cloudServerField_->setText(cloudServerInput_);
    cloudServerField_->setOnChanged([this](const std::string& v) {
        cloudServerInput_ = v;
        if (!v.empty()) {
            SceneNavigator::instance().settings().cloudServer = v;
            SceneNavigator::instance().saveSettings();
        }
    });
    contentLayer_->addChild(cloudServerField_, 3);

    auto* resetSrvBtn = UiTheme::makeButton("默认地址", Size(106.0f, 34.0f), [this]() {
        cloudServerInput_ = kDefaultCloudServerAddress;
        if (cloudServerField_) cloudServerField_->setText(cloudServerInput_);
        SceneNavigator::instance().settings().cloudServer = cloudServerInput_;
        SceneNavigator::instance().saveSettings();
        requestCloudRoomsRefresh();
    }, false, 13.5f);
    resetSrvBtn->setPosition(Vec2(438.0f, 405.0f));
    contentLayer_->addChild(resetSrvBtn, 3);

    auto* seedLbl = UiTheme::makeLabel("冒险种子 (可选)", 14.5f, theme::kCreamText);
    seedLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    seedLbl->setPosition(Vec2(88.0f, 362.0f));
    contentLayer_->addChild(seedLbl, 3);

    seedField_ = TouchInputField::create(Size(404.0f, 34.0f), "留空则自动生成", 18,
                                         TouchInputField::FilterMode::SeedChars, 15.0f);
    seedField_->setPosition(Vec2(88.0f, 316.0f));
    seedField_->setText(seedInput_);
    seedField_->setOnChanged([this](const std::string& v) { seedInput_ = v; });
    contentLayer_->addChild(seedField_, 3);

    auto* createCloudBtn = UiTheme::makeButton("创建云端房间 (2-4人)", Size(404.0f, 44.0f), [this, unfocusAll]() {
        unfocusAll();
        std::string host;
        std::uint16_t port = kDefaultMultiplayerPort;
        if (!NetUtils::parseHostPort(cloudServerInput_, host, port, kDefaultMultiplayerPort)) {
            setStatus("云服务器地址无效，示例：47.111.227.221:27555", true);
            return;
        }
        SceneNavigator::instance().settings().cloudServer = cloudServerInput_;
        SceneNavigator::instance().saveSettings();

        std::uint64_t seed = static_cast<std::uint64_t>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count() & 0xFFFFFFFFULL);
        SeedCodec::parseSeedString(seedInput_, seed);

        auto net = std::make_shared<NetMultiplayerTransport>();
        std::string err;
        const std::string name = nickname_.empty() ? "Host" : nickname_;
        setStatus("正在云服务器创建房间...", false);
        if (!net->createCloudRoom(host, port, name, name + " 的尖塔房间", seed, true, &err)) {
            setStatus("创建云端房间失败：" + err, true);
            return;
        }
        scanner_.stop();
        net_ = net;
        SceneNavigator::instance().setNetTransport(net_);
        setStatus("已创建云端房间 " + net_->roomCode() + "，分享房间号给队友即可加入！", false);
        rebuildCurrentView();
    }, true, 18.0f);
    createCloudBtn->setPosition(Vec2(291.0f, 276.0f));
    contentLayer_->addChild(createCloudBtn, 3);

    auto* sep = DrawNode::create();
    sep->drawLine(Vec2(84.0f, 240.0f), Vec2(498.0f, 240.0f), Color4F(0.65f, 0.54f, 0.34f, 0.45f));
    contentLayer_->addChild(sep, 2);

    auto* codeLbl = UiTheme::makeLabel("输入 6 位房间号加入", 14.5f, theme::kCreamText);
    codeLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    codeLbl->setPosition(Vec2(88.0f, 218.0f));
    contentLayer_->addChild(codeLbl, 3);

    roomCodeField_ = TouchInputField::create(Size(290.0f, 36.0f), "如 A7K9M2", 8,
                                             TouchInputField::FilterMode::SeedChars, 16.0f);
    roomCodeField_->setPosition(Vec2(88.0f, 170.0f));
    roomCodeField_->setText(roomCodeInput_);
    roomCodeField_->setOnChanged([this](const std::string& v) { roomCodeInput_ = v; });
    contentLayer_->addChild(roomCodeField_, 3);

#if (CC_TARGET_PLATFORM == CC_PLATFORM_ANDROID) || (CC_TARGET_PLATFORM == CC_PLATFORM_IOS)
    auto* codeAuxBtn = UiTheme::makeButton("清空", Size(106.0f, 36.0f), [this]() {
        roomCodeInput_.clear();
        if (roomCodeField_) roomCodeField_->setText("");
    }, false, 14.0f);
#else
    auto* codeAuxBtn = UiTheme::makeButton("粘贴房间号", Size(106.0f, 36.0f), [this]() {
        const std::string clip = TouchInputField::readClipboardText();
        if (!clip.empty()) {
            roomCodeInput_ = TouchInputField::sanitize(clip, TouchInputField::FilterMode::SeedChars, 8);
            if (roomCodeField_) roomCodeField_->setText(roomCodeInput_);
        }
    }, false, 13.5f);
#endif
    codeAuxBtn->setPosition(Vec2(438.0f, 188.0f));
    contentLayer_->addChild(codeAuxBtn, 3);

    auto* joinCodeBtn = UiTheme::makeButton("通过房间号加入", Size(404.0f, 42.0f), [this, unfocusAll]() {
        unfocusAll();
        std::string host;
        std::uint16_t port = kDefaultMultiplayerPort;
        if (!NetUtils::parseHostPort(cloudServerInput_, host, port, kDefaultMultiplayerPort)) {
            setStatus("云服务器地址无效，示例：47.111.227.221:27555", true);
            return;
        }
        SceneNavigator::instance().settings().cloudServer = cloudServerInput_;
        SceneNavigator::instance().saveSettings();

        auto net = std::make_shared<NetMultiplayerTransport>();
        std::string err;
        const std::string name = nickname_.empty() ? "Player" : nickname_;
        if (!net->joinCloudRoom(host, port, roomCodeInput_, name, &err)) {
            setStatus("加入云端房间失败：" + err, true);
            return;
        }
        scanner_.stop();
        net_ = net;
        SceneNavigator::instance().setNetTransport(net_);
        setStatus("已加入云端房间 " + net_->roomCode() + "！等待房主进入选角。", false);
        rebuildCurrentView();
    }, false, 17.0f);
    joinCodeBtn->setPosition(Vec2(291.0f, 138.0f));
    contentLayer_->addChild(joinCodeBtn, 3);

    auto* backBtn = UiTheme::makeButton("返回主菜单", Size(210.0f, 34.0f), [this]() {
        scanner_.stop();
        SceneNavigator::instance().gotoTitle();
    }, false, 15.0f);
    backBtn->setPosition(Vec2(291.0f, 96.0f));
    contentLayer_->addChild(backBtn, 3);

    // Right Panel: Cloud Public Room Browser (x = 550..1224, y = 78..572)
    auto* rightPanel = UiTheme::makePanel(Size(674.0f, 494.0f));
    rightPanel->setPosition(Vec2(887.0f, 325.0f));
    rightPanel->setOpacity(232);
    contentLayer_->addChild(rightPanel, 1);

    auto* rightTitle = UiTheme::makeLabel("云端公开房间列表", 21.5f, theme::kGoldText);
    rightTitle->setPosition(Vec2(790.0f, 544.0f));
    contentLayer_->addChild(rightTitle, 3);

    auto* refreshBtn = UiTheme::makeButton("刷新列表", Size(124.0f, 34.0f), [this]() {
        requestCloudRoomsRefresh();
    }, false, 14.5f);
    refreshBtn->setPosition(Vec2(1134.0f, 544.0f));
    contentLayer_->addChild(refreshBtn, 3);

    cloudListNode_ = Node::create();
    contentLayer_->addChild(cloudListNode_, 3);
    refreshCloudListUI();
}

void MultiplayerLobbyScene::buildLanEntryContent(std::function<void()> unfocusAll) {
    // Left Panel: Create Room + Direct IP Join (x = 58..524, y = 78..572)
    auto* leftPanel = UiTheme::makePanel(Size(466.0f, 494.0f));
    leftPanel->setPosition(Vec2(291.0f, 325.0f));
    leftPanel->setOpacity(232);
    contentLayer_->addChild(leftPanel, 1);

    auto* leftTitle = UiTheme::makeLabel("局域网 / IP 直连", 21.0f, theme::kGoldText);
    leftTitle->setPosition(Vec2(291.0f, 544.0f));
    contentLayer_->addChild(leftTitle, 3);

    auto* nickLbl = UiTheme::makeLabel("玩家昵称", 14.5f, theme::kCreamText);
    nickLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    nickLbl->setPosition(Vec2(88.0f, 506.0f));
    contentLayer_->addChild(nickLbl, 3);

    nickField_ = TouchInputField::create(Size(290.0f, 34.0f), "输入玩家昵称...", 16,
                                         TouchInputField::FilterMode::AnySingleLine, 15.0f);
    nickField_->setPosition(Vec2(88.0f, 460.0f));
    nickField_->setText(nickname_);
    nickField_->setOnChanged([this](const std::string& v) { nickname_ = v; });
    contentLayer_->addChild(nickField_, 3);

    auto* randNickBtn = UiTheme::makeButton("随机昵称", Size(106.0f, 34.0f), [this]() {
        const auto tag = static_cast<unsigned int>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count() % 9000 + 1000);
        nickname_ = "Player" + std::to_string(tag);
        if (nickField_) nickField_->setText(nickname_);
    }, false, 14.0f);
    randNickBtn->setPosition(Vec2(438.0f, 477.0f));
    contentLayer_->addChild(randNickBtn, 3);

    // Host Room Section
    auto* hostSec = DrawNode::create();
    hostSec->drawLine(Vec2(84.0f, 444.0f), Vec2(498.0f, 444.0f), Color4F(0.65f, 0.54f, 0.34f, 0.45f));
    contentLayer_->addChild(hostSec, 2);

    auto* portLbl = UiTheme::makeLabel("监听端口", 14.5f, theme::kCreamText);
    portLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    portLbl->setPosition(Vec2(88.0f, 420.0f));
    contentLayer_->addChild(portLbl, 3);

    portField_ = TouchInputField::create(Size(124.0f, 34.0f), "27555", 5,
                                         TouchInputField::FilterMode::DigitsOnly, 15.0f);
    portField_->setPosition(Vec2(88.0f, 374.0f));
    portField_->setText(portInput_);
    portField_->setOnChanged([this](const std::string& v) { portInput_ = v; });
    contentLayer_->addChild(portField_, 3);

    auto* seedLbl = UiTheme::makeLabel("冒险种子 (可选)", 14.5f, theme::kCreamText);
    seedLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    seedLbl->setPosition(Vec2(230.0f, 420.0f));
    contentLayer_->addChild(seedLbl, 3);

    seedField_ = TouchInputField::create(Size(262.0f, 34.0f), "留空则自动生成", 18,
                                         TouchInputField::FilterMode::SeedChars, 15.0f);
    seedField_->setPosition(Vec2(230.0f, 374.0f));
    seedField_->setText(seedInput_);
    seedField_->setOnChanged([this](const std::string& v) { seedInput_ = v; });
    contentLayer_->addChild(seedField_, 3);

    const auto ips = NetUtils::getLocalLanIpv4Addresses();
    std::string ipLine = "本机局域网 IP: ";
    for (std::size_t i = 0; i < ips.size() && i < 2; ++i) {
        if (i > 0) ipLine += " / ";
        ipLine += ips[i];
    }
    auto* myIpLbl = UiTheme::makeLabel(ipLine, 13.5f, theme::kBlueText);
    myIpLbl->setDimensions(404.0f, 22.0f);
    myIpLbl->setHorizontalAlignment(TextHAlignment::LEFT);
    myIpLbl->setOverflow(Label::Overflow::SHRINK);
    myIpLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    myIpLbl->setPosition(Vec2(88.0f, 346.0f));
    contentLayer_->addChild(myIpLbl, 3);

    auto* hostBtn = UiTheme::makeButton("创建局域网房间 (2-4人)", Size(404.0f, 44.0f), [this, unfocusAll]() {
        unfocusAll();
        std::uint16_t port = kDefaultMultiplayerPort;
        if (!portInput_.empty()) {
            const long pval = std::strtol(portInput_.c_str(), nullptr, 10);
            if (pval > 0 && pval <= 65535) port = static_cast<std::uint16_t>(pval);
        }
        std::uint64_t seed = static_cast<std::uint64_t>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count() & 0xFFFFFFFFULL);
        SeedCodec::parseSeedString(seedInput_, seed);

        auto net = std::make_shared<NetMultiplayerTransport>();
        std::string err;
        const std::string name = nickname_.empty() ? "Host" : nickname_;
        if (!net->startHost(name, name + " 的尖塔房间", port, seed, kDefaultLanDiscoveryPort, &err)) {
            setStatus("创建房间失败：" + err, true);
            return;
        }
        scanner_.stop();
        net_ = net;
        SceneNavigator::instance().setNetTransport(net_);
        setStatus("已创建局域网房间，等待至少 1 名队友连接后再进入选角。", false);
        rebuildCurrentView();
    }, true, 17.5f);
    hostBtn->setPosition(Vec2(291.0f, 298.0f));
    contentLayer_->addChild(hostBtn, 3);

    // Direct IP Join Section
    auto* ipSec = DrawNode::create();
    ipSec->drawLine(Vec2(84.0f, 254.0f), Vec2(498.0f, 254.0f), Color4F(0.65f, 0.54f, 0.34f, 0.45f));
    contentLayer_->addChild(ipSec, 2);

    auto* ipLbl = UiTheme::makeLabel("通过 IP 直连 (格式: IP 或 IP:端口)", 14.5f, theme::kCreamText);
    ipLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    ipLbl->setPosition(Vec2(88.0f, 232.0f));
    contentLayer_->addChild(ipLbl, 3);

    ipField_ = TouchInputField::create(Size(290.0f, 36.0f), "如 192.168.1.10:27555", 40,
                                       TouchInputField::FilterMode::HostPort, 15.0f);
    ipField_->setPosition(Vec2(88.0f, 184.0f));
    ipField_->setText(ipInput_);
    ipField_->setOnChanged([this](const std::string& v) { ipInput_ = v; });
    contentLayer_->addChild(ipField_, 3);

#if (CC_TARGET_PLATFORM == CC_PLATFORM_ANDROID) || (CC_TARGET_PLATFORM == CC_PLATFORM_IOS)
    auto* pasteBtn = UiTheme::makeButton("清空地址", Size(106.0f, 36.0f), [this]() {
        ipInput_.clear();
        if (ipField_) ipField_->setText("");
    }, false, 14.0f);
#else
    auto* pasteBtn = UiTheme::makeButton("粘贴地址", Size(106.0f, 36.0f), [this]() {
        const std::string clip = TouchInputField::readClipboardText();
        if (!clip.empty()) {
            ipInput_ = TouchInputField::sanitize(clip, TouchInputField::FilterMode::HostPort, 40);
            if (ipField_) ipField_->setText(ipInput_);
        }
    }, false, 14.0f);
#endif
    pasteBtn->setPosition(Vec2(438.0f, 202.0f));
    contentLayer_->addChild(pasteBtn, 3);

    auto* joinIpBtn = UiTheme::makeButton("通过 IP 连接房间", Size(404.0f, 42.0f), [this, unfocusAll]() {
        unfocusAll();
        std::string host;
        std::uint16_t port = kDefaultMultiplayerPort;
        if (!NetUtils::parseHostPort(ipInput_, host, port, kDefaultMultiplayerPort)) {
            setStatus("IP 地址格式无效，请输入如 192.168.1.10 或 127.0.0.1:27555", true);
            return;
        }
        auto net = std::make_shared<NetMultiplayerTransport>();
        std::string err;
        setStatus("正在连接 " + host + ":" + std::to_string(port) + " ...", false);
        if (!net->connectToHost(host, port, nickname_.empty() ? "Player" : nickname_, &err)) {
            setStatus("连接失败：" + err, true);
            return;
        }
        scanner_.stop();
        net_ = net;
        SceneNavigator::instance().setNetTransport(net_);
        setStatus("连接成功！等待房主进入角色选择。", false);
        rebuildCurrentView();
    }, false, 17.0f);
    joinIpBtn->setPosition(Vec2(291.0f, 144.0f));
    contentLayer_->addChild(joinIpBtn, 3);

    auto* backBtn = UiTheme::makeButton("返回主菜单", Size(210.0f, 34.0f), [this]() {
        scanner_.stop();
        SceneNavigator::instance().gotoTitle();
    }, false, 15.0f);
    backBtn->setPosition(Vec2(291.0f, 96.0f));
    contentLayer_->addChild(backBtn, 3);

    // Right Panel: LAN Auto-Discovery Room Browser (x = 550..1224, y = 78..572)
    auto* rightPanel = UiTheme::makePanel(Size(674.0f, 494.0f));
    rightPanel->setPosition(Vec2(887.0f, 325.0f));
    rightPanel->setOpacity(232);
    contentLayer_->addChild(rightPanel, 1);

    auto* rightTitle = UiTheme::makeLabel("局域网房间列表 (被动监听 + 主动扫描)", 20.0f, theme::kGoldText);
    rightTitle->setPosition(Vec2(820.0f, 544.0f));
    contentLayer_->addChild(rightTitle, 3);

    auto* refreshBtn = UiTheme::makeButton("扫描局域网", Size(128.0f, 34.0f), [this]() {
        requestLanActiveScan();
    }, false, 14.5f);
    refreshBtn->setPosition(Vec2(1134.0f, 544.0f));
    contentLayer_->addChild(refreshBtn, 3);

    lanListNode_ = Node::create();
    contentLayer_->addChild(lanListNode_, 3);

    refreshLanList();
}

void MultiplayerLobbyScene::requestCloudRoomsRefresh() {
    std::string host;
    std::uint16_t port = kDefaultMultiplayerPort;
    if (!NetUtils::parseHostPort(cloudServerInput_, host, port, kDefaultMultiplayerPort)) {
        cachedCloudRooms_.clear();
        cloudRoomsHint_ = "云服务器地址格式无效\n示例：47.111.227.221:27555";
        refreshCloudListUI();
        return;
    }
    auto state = cloudFetch_;
    {
        std::lock_guard<std::mutex> lk(state->mutex);
        if (state->inFlight) return;
        state->inFlight = true;
        state->hasResult = false;
    }
    cloudRoomsHint_ = "正在查询云服务器房间列表...";
    refreshCloudListUI();

    std::thread([state, host, port]() {
        std::vector<CloudRoomSummary> rooms;
        std::string err;
        const bool ok = NetUtils::fetchCloudRooms(host, port, rooms, &err, 3000);
        {
            std::lock_guard<std::mutex> lk(state->mutex);
            state->ok = ok;
            state->rooms = std::move(rooms);
            state->error = std::move(err);
            state->hasResult = true;
            state->inFlight = false;
        }
    }).detach();
}

void MultiplayerLobbyScene::refreshCloudListUI() {
    if (!cloudListNode_) return;
    cloudListNode_->removeAllChildren();
    if (cachedCloudRooms_.empty()) {
        auto* emptyLbl = UiTheme::makeLabel(cloudRoomsHint_, 17.0f, theme::kMutedText, TextHAlignment::CENTER, 560.0f);
        emptyLbl->setPosition(Vec2(887.0f, 340.0f));
        cloudListNode_->addChild(emptyLbl);
        return;
    }

    float y = 482.0f;
    for (std::size_t i = 0; i < cachedCloudRooms_.size() && i < 6; ++i) {
        const auto& r = cachedCloudRooms_[i];
        auto* card = DrawNode::create();
        card->drawSolidRect(Vec2(582.0f, y - 30.0f), Vec2(1192.0f, y + 30.0f), Color4F(0.08f, 0.10f, 0.16f, 0.90f));
        card->drawRect(Vec2(582.0f, y - 30.0f), Vec2(1192.0f, y + 30.0f),
                       r.joinable ? Color4F(0.75f, 0.62f, 0.30f, 0.85f) : Color4F(0.45f, 0.45f, 0.48f, 0.65f));
        cloudListNode_->addChild(card, 0);

        auto* rName = UiTheme::makeLabel(r.roomName, 17.5f, theme::kGoldText);
        rName->setAnchorPoint(Vec2(0.0f, 0.5f));
        rName->setDimensions(330.0f, 26.0f);
        rName->setVerticalAlignment(TextVAlignment::CENTER);
        rName->setOverflow(Label::Overflow::SHRINK);
        rName->setPosition(Vec2(602.0f, y + 10.0f));
        cloudListNode_->addChild(rName, 1);

        const std::string meta = "房间号: " + r.roomCode +
                                 "  ·  房主: " + r.hostName +
                                 "  ·  人数: " + std::to_string(r.playerCount) + "/" + std::to_string(r.maxPlayers);
        auto* rMeta = UiTheme::makeLabel(meta, 13.5f, theme::kCreamText);
        rMeta->setAnchorPoint(Vec2(0.0f, 0.5f));
        rMeta->setPosition(Vec2(602.0f, y - 13.0f));
        cloudListNode_->addChild(rMeta, 1);

        auto* joinBtn = UiTheme::makeButton(r.joinable ? "加入" : "不可加入", Size(106.0f, 38.0f),
            [this, code = r.roomCode]() {
                std::string host;
                std::uint16_t port = kDefaultMultiplayerPort;
                if (!NetUtils::parseHostPort(cloudServerInput_, host, port, kDefaultMultiplayerPort)) {
                    setStatus("云服务器地址无效", true);
                    return;
                }
                auto net = std::make_shared<NetMultiplayerTransport>();
                std::string err;
                const std::string name = nickname_.empty() ? "Player" : nickname_;
                if (!net->joinCloudRoom(host, port, code, name, &err)) {
                    setStatus("加入失败：" + err, true);
                    return;
                }
                scanner_.stop();
                net_ = net;
                SceneNavigator::instance().setNetTransport(net_);
                setStatus("已加入云端房间 " + net_->roomCode() + "！等待房主进入选角。", false);
                rebuildCurrentView();
            }, r.joinable, 15.5f);
        joinBtn->setPosition(Vec2(1122.0f, y));
        joinBtn->setEnabled(r.joinable);
        if (!r.joinable) joinBtn->setOpacity(120);
        cloudListNode_->addChild(joinBtn, 2);

        y -= 68.0f;
    }
}

void MultiplayerLobbyScene::requestLanActiveScan() {
    auto state = lanScan_;
    if (!state) return;
    {
        std::lock_guard<std::mutex> lk(state->mutex);
        if (state->inFlight) return;
        state->inFlight = true;
        state->hasResult = false;
    }
    lanScanning_ = true;
    std::uint16_t scanPort = kDefaultMultiplayerPort;
    if (!portInput_.empty()) {
        const long pval = std::strtol(portInput_.c_str(), nullptr, 10);
        if (pval > 0 && pval <= 65535) scanPort = static_cast<std::uint16_t>(pval);
    }
    refreshLanList();
    std::thread([state, scanPort]() {
        auto rooms = NetUtils::scanLanRoomsActive(scanPort, kDefaultLanDiscoveryPort, 180);
        {
            std::lock_guard<std::mutex> lk(state->mutex);
            state->rooms = std::move(rooms);
            state->hasResult = true;
            state->inFlight = false;
        }
    }).detach();
}

void MultiplayerLobbyScene::refreshLanList() {
    if (!lanListNode_) return;
    lanListNode_->removeAllChildren();
    const auto rooms = scanner_.rooms();
    if (rooms.empty()) {
        const std::string emptyText = lanScanning_
                                          ? "正在扫描局域网房间...\n\n同时检测本机与同网段 TCP 端口及 UDP 广播，请稍候。"
                                          : "暂未发现局域网房间\n\n提示：点击右上角「扫描局域网」可主动探测同网段主机；\n若跨网段或防火墙拦截，请在左侧直接输入 IP 连接。";
        auto* emptyLbl = UiTheme::makeLabel(emptyText, 17.0f, lanScanning_ ? theme::kGoldText : theme::kMutedText,
                                            TextHAlignment::CENTER, 560.0f);
        emptyLbl->setPosition(Vec2(887.0f, 355.0f));
        lanListNode_->addChild(emptyLbl);
        return;
    }

    float y = 482.0f;
    for (std::size_t i = 0; i < rooms.size() && i < 6; ++i) {
        const auto& r = rooms[i];
        auto* card = DrawNode::create();
        card->drawSolidRect(Vec2(582.0f, y - 30.0f), Vec2(1192.0f, y + 30.0f), Color4F(0.08f, 0.10f, 0.16f, 0.90f));
        card->drawRect(Vec2(582.0f, y - 30.0f), Vec2(1192.0f, y + 30.0f),
                       r.joinable ? Color4F(0.75f, 0.62f, 0.30f, 0.85f) : Color4F(0.45f, 0.45f, 0.48f, 0.65f));
        lanListNode_->addChild(card, 0);

        auto* rName = UiTheme::makeLabel(r.roomName, 17.5f, theme::kGoldText);
        rName->setAnchorPoint(Vec2(0.0f, 0.5f));
        rName->setDimensions(330.0f, 26.0f);
        rName->setVerticalAlignment(TextVAlignment::CENTER);
        rName->setOverflow(Label::Overflow::SHRINK);
        rName->setPosition(Vec2(602.0f, y + 10.0f));
        lanListNode_->addChild(rName, 1);

        const std::string meta = r.hostIp + ":" + std::to_string(r.port) +
                                 "  ·  房主: " + r.hostName +
                                 "  ·  人数: " + std::to_string(r.playerCount) + "/" + std::to_string(r.maxPlayers);
        auto* rMeta = UiTheme::makeLabel(meta, 13.5f, theme::kCreamText);
        rMeta->setAnchorPoint(Vec2(0.0f, 0.5f));
        rMeta->setPosition(Vec2(602.0f, y - 13.0f));
        lanListNode_->addChild(rMeta, 1);

        auto* joinBtn = UiTheme::makeButton(r.joinable ? "加入" : "不可加入", Size(106.0f, 38.0f),
            [this, hostIp = r.hostIp, port = r.port]() {
                auto net = std::make_shared<NetMultiplayerTransport>();
                std::string err;
                if (!net->connectToHost(hostIp, port, nickname_.empty() ? "Player" : nickname_, &err)) {
                    setStatus("加入失败：" + err, true);
                    return;
                }
                scanner_.stop();
                net_ = net;
                SceneNavigator::instance().setNetTransport(net_);
                setStatus("已加入局域网房间！等待房主进入选角。", false);
                rebuildCurrentView();
            }, r.joinable, 15.5f);
        joinBtn->setPosition(Vec2(1122.0f, y));
        joinBtn->setEnabled(r.joinable);
        if (!r.joinable) joinBtn->setOpacity(120);
        lanListNode_->addChild(joinBtn, 2);

        y -= 72.0f;
    }
}

void MultiplayerLobbyScene::buildWaitingRoom(const LobbyState& st) {
    const bool isHost = (net_->mode() == SessionMode::CoopHost);
    const int connCount = net_->connectedCount();

    auto* panel = UiTheme::makePanel(Size(960.0f, 520.0f));
    panel->setPosition(Vec2(640.0f, 340.0f));
    panel->setOpacity(235);
    contentLayer_->addChild(panel, 1);

    auto* roomTitle = UiTheme::makeLabel("房间：" + st.roomName + (isHost ? "  [你是房主]" : "  [成员]"),
                                         25.0f, theme::kGoldText);
    roomTitle->setPosition(Vec2(640.0f, 558.0f));
    contentLayer_->addChild(roomTitle, 3);

    std::string addrInfo;
    if (net_->isCloudRelay()) {
        addrInfo = "云端房间号: " + st.roomCode + "   (分享给好友即可远程加入)";
    } else {
        const auto ips = NetUtils::getLocalLanIpv4Addresses();
        addrInfo = isHost
                       ? ("邀请IP: " + ips[0] + ":" + std::to_string(st.port) + "   (同机测试可用 127.0.0.1:" + std::to_string(st.port) + ")")
                       : ("已连接端口: " + std::to_string(st.port));
    }
    addrInfo += "   ·   当前人数: " + std::to_string(connCount) + " / " + std::to_string(kMaxCoopPlayers) +
                "   ·   " + runMetaSummary();
    auto* infoLbl = UiTheme::makeLabel(addrInfo, net_->isCloudRelay() ? 16.5f : 14.5f,
                                       net_->isCloudRelay() ? theme::kGoldText : theme::kBlueText);
    infoLbl->setDimensions(900.0f, 26.0f);
    infoLbl->setHorizontalAlignment(TextHAlignment::CENTER);
    infoLbl->setVerticalAlignment(TextVAlignment::CENTER);
    infoLbl->setOverflow(Label::Overflow::SHRINK);
    infoLbl->setPosition(Vec2(640.0f, 520.0f));
    contentLayer_->addChild(infoLbl, 3);

    // 4 Player Slot Cards
    for (int i = 0; i < kMaxCoopPlayers; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        const float cx = (col == 0) ? 420.0f : 860.0f;
        const float cy = (row == 0) ? 416.0f : 292.0f;
        const bool filled = i < static_cast<int>(st.members.size());

        auto* box = DrawNode::create();
        box->drawSolidRect(Vec2(cx - 196.0f, cy - 48.0f), Vec2(cx + 196.0f, cy + 48.0f),
                           filled ? Color4F(0.10f, 0.13f, 0.21f, 0.94f) : Color4F(0.06f, 0.08f, 0.12f, 0.72f));
        box->drawRect(Vec2(cx - 196.0f, cy - 48.0f), Vec2(cx + 196.0f, cy + 48.0f),
                      filled ? Color4F(0.86f, 0.70f, 0.30f, 0.92f) : Color4F(0.32f, 0.36f, 0.44f, 0.65f));
        contentLayer_->addChild(box, 2);

        if (filled) {
            const auto& m = st.members[static_cast<std::size_t>(i)];
            const bool slotIsHost = (m.playerId == PlayerId(1));
            const bool slotIsMe = (m.playerId == net_->localPlayerId());
            std::string tag = slotIsHost ? " [房主]" : "";
            if (slotIsMe) tag += " (你)";

            auto* nameLbl = UiTheme::makeLabel(m.displayName + tag, 20.0f, slotIsHost ? theme::kGoldText : theme::kCreamText);
            nameLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
            nameLbl->setPosition(Vec2(cx - 172.0f, cy + 16.0f));
            contentLayer_->addChild(nameLbl, 3);

            auto* connLbl = UiTheme::makeLabel(m.connected ? "● 已连接 · 等待进入角色选择" : "○ 连接中断",
                                               14.5f, m.connected ? theme::kGreenText : theme::kRedText);
            connLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
            connLbl->setPosition(Vec2(cx - 172.0f, cy - 16.0f));
            contentLayer_->addChild(connLbl, 3);
        } else {
            auto* emptyLbl = UiTheme::makeLabel("空位 #" + std::to_string(i + 1) + " · 等待队友加入...", 17.0f, theme::kMutedText);
            emptyLbl->setPosition(Vec2(cx, cy));
            contentLayer_->addChild(emptyLbl, 3);
        }
    }

    if (isHost) {
        const bool canEnter = net_->canHostEnterCharacterSelect();
        auto* gateHint = UiTheme::makeLabel(
            canEnter ? "人数已满足要求 (>1)，点击下方按钮进入角色选择！"
                     : "当前仅 1 人连接，至少需要 2 名玩家连接后房主才能进入游戏。",
            16.0f, canEnter ? theme::kGreenText : theme::kRedText);
        gateHint->setPosition(Vec2(640.0f, 204.0f));
        contentLayer_->addChild(gateHint, 3);

        auto* enterBtn = UiTheme::makeButton("进入游戏 (选择角色)", Size(290.0f, 52.0f), [this]() {
            if (net_ && net_->hostEnterCharacterSelect()) {
                rebuildCurrentView();
            } else {
                setStatus("当前连接人数不足 2 人，无法进入游戏！", true);
            }
        }, canEnter, 19.5f);
        enterBtn->setPosition(Vec2(500.0f, 138.0f));
        enterBtn->setEnabled(canEnter);
        if (!canEnter) enterBtn->setOpacity(118);
        contentLayer_->addChild(enterBtn, 4);

        auto* closeBtn = UiTheme::makeButton("解散房间", Size(190.0f, 50.0f), [this]() {
            leaveLobbyToEntry("已解散房间。");
        }, false, 18.0f);
        closeBtn->setPosition(Vec2(790.0f, 138.0f));
        contentLayer_->addChild(closeBtn, 4);
    } else {
        auto* waitLbl = UiTheme::makeLabel("已连接至房间，请等待房主点击「进入游戏」...", 17.0f, theme::kGoldText);
        waitLbl->setPosition(Vec2(640.0f, 204.0f));
        contentLayer_->addChild(waitLbl, 3);

        auto* leaveBtn = UiTheme::makeButton("离开房间", Size(220.0f, 48.0f), [this]() {
            leaveLobbyToEntry("已离开房间。");
        }, false, 18.0f);
        leaveBtn->setPosition(Vec2(640.0f, 138.0f));
        contentLayer_->addChild(leaveBtn, 4);
    }
}

void MultiplayerLobbyScene::buildCharacterSelect(const LobbyState& st) {
    const bool isHost = (net_->mode() == SessionMode::CoopHost);
    const PlayerId myId = net_->localPlayerId();
    bool myReady = false;
    for (const auto& m : st.members) {
        if (m.playerId == myId) {
            localPreviewHero_ = m.heroClass;
            myReady = m.ready;
            break;
        }
    }

    int readyCount = 0;
    int totalConn = 0;
    for (const auto& m : st.members) {
        if (!m.connected) continue;
        ++totalConn;
        if (m.ready) ++readyCount;
    }

    // Left Panel: Local Hero Picker (x = 58..738, y = 78..602)
    auto* leftPanel = UiTheme::makePanel(Size(680.0f, 524.0f));
    leftPanel->setPosition(Vec2(398.0f, 340.0f));
    leftPanel->setOpacity(235);
    contentLayer_->addChild(leftPanel, 1);

    auto* leftTitle = UiTheme::makeLabel("选择你的角色  ·  " + runMetaSummary(), 21.0f, theme::kGoldText);
    leftTitle->setDimensions(640.0f, 30.0f);
    leftTitle->setHorizontalAlignment(TextHAlignment::CENTER);
    leftTitle->setVerticalAlignment(TextVAlignment::CENTER);
    leftTitle->setOverflow(Label::Overflow::SHRINK);
    leftTitle->setPosition(Vec2(398.0f, 566.0f));
    contentLayer_->addChild(leftTitle, 3);

    heroShowcase_ = UiTheme::makeSpriteOrFallback("images/sprites/hero_ironclad.png", Size(280, 280), Color4B::GRAY);
    heroShowcase_->setAnchorPoint(Vec2(0.5f, 0.0f));
    heroShowcase_->setPosition(Vec2(210.0f, 304.0f));
    contentLayer_->addChild(heroShowcase_, 4);

    heroNameLabel_ = UiTheme::makeLabel("", 30.0f, theme::kGoldText);
    heroNameLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
    heroNameLabel_->setPosition(Vec2(342.0f, 472.0f));
    contentLayer_->addChild(heroNameLabel_, 4);

    heroMetaLabel_ = UiTheme::makeLabel("", 15.0f, theme::kCreamText, TextHAlignment::LEFT, 360.0f);
    heroMetaLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
    heroMetaLabel_->setPosition(Vec2(342.0f, 434.0f));
    contentLayer_->addChild(heroMetaLabel_, 4);

    starterRelicIcon_ = UiTheme::makeSpriteOrFallback("images/relics/relic_burning_blood.png", Size(64, 64), Color4B::RED);
    starterRelicIcon_->setScale(0.62f);
    starterRelicIcon_->setPosition(Vec2(364.0f, 386.0f));
    contentLayer_->addChild(starterRelicIcon_, 4);

    starterRelicLabel_ = UiTheme::makeLabel("", 14.5f, theme::kCreamText, TextHAlignment::LEFT, 300.0f);
    starterRelicLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
    starterRelicLabel_->setDimensions(300.0f, 44.0f);
    starterRelicLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    starterRelicLabel_->setOverflow(Label::Overflow::SHRINK);
    starterRelicLabel_->setPosition(Vec2(396.0f, 386.0f));
    contentLayer_->addChild(starterRelicLabel_, 4);

    charDescLabel_ = UiTheme::makeLabel("", 14.5f, theme::kMutedText, TextHAlignment::LEFT, 360.0f);
    charDescLabel_->setAnchorPoint(Vec2(0.0f, 0.5f));
    charDescLabel_->setDimensions(360.0f, 52.0f);
    charDescLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    charDescLabel_->setOverflow(Label::Overflow::SHRINK);
    charDescLabel_->setPosition(Vec2(342.0f, 330.0f));
    contentLayer_->addChild(charDescLabel_, 4);

    // 7 Hero Selection Crests cleanly aligned inside leftPanel (x = 96..700)
    static constexpr CharacterClass kClasses[7] = {
        CharacterClass::Ironclad,
        CharacterClass::Silent,
        CharacterClass::Necrobinder,
        CharacterClass::Regent,
        CharacterClass::Defect,
        CharacterClass::Fool,
        CharacterClass::Lumine
    };
    const char* kTex[7] = {
        "images/ui/char_btn_ironclad.png",
        "images/ui/char_btn_silent.png",
        "images/ui/char_btn_necrobinder.png",
        "images/ui/char_btn_regent.png",
        "images/ui/char_btn_defect.png",
        "images/ui/char_btn_fool.png",
        "images/ui/char_btn_lumine.png"
    };
    const char* kLabels[7] = {"铁甲战士", "静默猎手", "亡灵契约", "储君", "故障机", "弄臣", "荧"};
    const char* kFallbackGlyphs[7] = {"铁", "猎", "亡", "君", "机", "弄", "荧"};
    const Color4F kFallbackFill[7] = {
        Color4F(0.46f, 0.14f, 0.12f, 0.96f),
        Color4F(0.10f, 0.34f, 0.22f, 0.96f),
        Color4F(0.28f, 0.14f, 0.42f, 0.96f),
        Color4F(0.12f, 0.24f, 0.48f, 0.96f),
        Color4F(0.10f, 0.32f, 0.46f, 0.96f),
        Color4F(0.40f, 0.24f, 0.10f, 0.96f),
        Color4F(0.24f, 0.32f, 0.48f, 0.96f)
    };
    const Color4F kFallbackBorder[7] = {
        Color4F(0.95f, 0.56f, 0.34f, 0.95f),
        Color4F(0.44f, 0.92f, 0.62f, 0.95f),
        Color4F(0.78f, 0.52f, 1.0f, 0.95f),
        Color4F(0.56f, 0.82f, 1.0f, 0.95f),
        Color4F(0.38f, 0.90f, 1.0f, 0.95f),
        Color4F(1.0f, 0.78f, 0.34f, 0.95f),
        Color4F(0.95f, 0.90f, 0.65f, 0.95f)
    };

    crestRing_ = UiTheme::makeSpriteOrFallback("images/map/map_ring.png", Size(88, 88), Color4B::YELLOW);
    crestRing_->setScale(0.68f);
    crestRing_->runAction(RepeatForever::create(RotateBy::create(12.0f, 360.0f)));
    contentLayer_->addChild(crestRing_, 3);

    for (int i = 0; i < 7; ++i) {
        const Vec2 pos(138.0f + i * 86.0f, 224.0f);
        const CharacterClass cls = kClasses[i];
        auto onPickHero = [this, cls](Ref*) {
            AudioManager::instance().playSfx("ui_click");
            if (net_ && net_->setLocalHero(cls)) {
                localPreviewHero_ = cls;
                updateHeroShowcase(cls);
                lastLobbySig_.clear();
            }
        };

        if (fileExistsLobby(kTex[i])) {
            auto* btn = ui::Button::create(kTex[i], kTex[i]);
            btn->setPosition(pos);
            const float bw = std::max(32.0f, btn->getContentSize().width);
            btn->setScale(56.0f / bw);
            btn->setEnabled(!myReady);
            if (myReady) btn->setOpacity(150);
            btn->addClickEventListener(onPickHero);
            contentLayer_->addChild(btn, 4);
        } else {
            auto* crestDraw = DrawNode::create();
            crestDraw->drawSolidCircle(pos, 26.0f, 0.0f, 24, kFallbackFill[i]);
            crestDraw->drawCircle(pos, 26.0f, 0.0f, 24, false, kFallbackBorder[i]);
            if (myReady) crestDraw->setOpacity(150);
            contentLayer_->addChild(crestDraw, 3);

            auto* btn = ui::Button::create();
            btn->setContentSize(Size(56.0f, 56.0f));
            btn->ignoreContentAdaptWithSize(false);
            btn->setPosition(pos);
            btn->setEnabled(!myReady);
            auto* gLbl = UiTheme::makeLabel(kFallbackGlyphs[i], 22.0f, Color3B::WHITE);
            gLbl->setPosition(Vec2(28.0f, 28.0f));
            if (myReady) gLbl->setOpacity(150);
            btn->addChild(gLbl, 1);
            btn->addClickEventListener(onPickHero);
            contentLayer_->addChild(btn, 4);
        }

        auto* lbl = UiTheme::makeLabel(kLabels[i], 13.0f, heroColor(cls));
        lbl->setDimensions(92.0f, 20.0f);
        lbl->setHorizontalAlignment(TextHAlignment::CENTER);
        lbl->setVerticalAlignment(TextVAlignment::CENTER);
        lbl->setOverflow(Label::Overflow::SHRINK);
        lbl->setPosition(Vec2(pos.x, 174.0f));
        contentLayer_->addChild(lbl, 4);

        if (cls == localPreviewHero_) {
            crestRing_->setPosition(pos);
        }
    }

    auto* confirmBtn = UiTheme::makeButton(myReady ? "取消确认 (重新选角)" : "确认角色", Size(260.0f, 48.0f), [this, myReady]() {
        AudioManager::instance().playSfx("ui_click");
        if (net_) {
            net_->setLocalReady(!myReady);
            lastLobbySig_.clear();
        }
    }, !myReady, 19.0f);
    confirmBtn->setPosition(Vec2(398.0f, 118.0f));
    contentLayer_->addChild(confirmBtn, 4);

    updateHeroShowcase(localPreviewHero_);

    // Right Panel: Party Ready Roster & Host Start Game Gate (x = 764..1224, y = 78..602)
    auto* rightPanel = UiTheme::makePanel(Size(460.0f, 524.0f));
    rightPanel->setPosition(Vec2(994.0f, 340.0f));
    rightPanel->setOpacity(235);
    contentLayer_->addChild(rightPanel, 1);

    auto* rosterTitle = UiTheme::makeLabel("队伍确认状态 (" + std::to_string(readyCount) + "/" + std::to_string(totalConn) + ")",
                                           22.0f, theme::kGoldText);
    rosterTitle->setPosition(Vec2(994.0f, 566.0f));
    contentLayer_->addChild(rosterTitle, 3);

    float ry = 492.0f;
    for (const auto& m : st.members) {
        auto* card = DrawNode::create();
        card->drawSolidRect(Vec2(790.0f, ry - 32.0f), Vec2(1198.0f, ry + 32.0f),
                            m.ready ? Color4F(0.08f, 0.20f, 0.13f, 0.92f) : Color4F(0.09f, 0.11f, 0.18f, 0.90f));
        card->drawRect(Vec2(790.0f, ry - 32.0f), Vec2(1198.0f, ry + 32.0f),
                       m.ready ? Color4F(0.32f, 0.85f, 0.45f, 0.92f) : Color4F(0.65f, 0.56f, 0.34f, 0.72f));
        contentLayer_->addChild(card, 2);

        const std::string tag = (m.playerId == PlayerId(1) ? " [房主]" : "") + std::string(m.playerId == myId ? " (你)" : "");
        auto* nm = UiTheme::makeLabel(m.displayName + tag, 16.5f, theme::kCreamText);
        nm->setAnchorPoint(Vec2(0.0f, 0.5f));
        nm->setPosition(Vec2(808.0f, ry + 11.0f));
        contentLayer_->addChild(nm, 3);

        auto* hr = UiTheme::makeLabel(characterNameCn(m.heroClass), 14.5f, heroColor(m.heroClass));
        hr->setAnchorPoint(Vec2(0.0f, 0.5f));
        hr->setPosition(Vec2(808.0f, ry - 14.0f));
        contentLayer_->addChild(hr, 3);

        auto* rd = UiTheme::makeLabel(!m.connected ? "已断开" : (m.ready ? "[已确认]" : "选择中..."),
                                      15.5f, !m.connected ? theme::kRedText : (m.ready ? theme::kGreenText : theme::kGoldText));
        rd->setAnchorPoint(Vec2(1.0f, 0.5f));
        rd->setPosition(Vec2(1182.0f, ry));
        contentLayer_->addChild(rd, 3);

        ry -= 76.0f;
    }

    if (isHost) {
        const bool canStart = net_->canHostStartGame();
        auto* startBtn = UiTheme::makeButton(
            canStart ? "开始游戏！" : ("等待确认 (" + std::to_string(readyCount) + "/" + std::to_string(totalConn) + ")"),
            Size(340.0f, 52.0f),
            [this]() {
                if (net_ && !net_->hostStartGame()) {
                    setStatus("需所有已连接玩家确认角色后才能开始游戏！", true);
                }
            },
            canStart, 20.0f);
        startBtn->setPosition(Vec2(994.0f, 166.0f));
        startBtn->setEnabled(canStart);
        if (!canStart) startBtn->setOpacity(118);
        contentLayer_->addChild(startBtn, 4);

        auto* backWaitBtn = UiTheme::makeButton("返回等待房间", Size(220.0f, 40.0f), [this]() {
            if (net_) {
                net_->hostReturnToWaitingRoom();
                rebuildCurrentView();
            }
        }, false, 16.0f);
        backWaitBtn->setPosition(Vec2(994.0f, 108.0f));
        contentLayer_->addChild(backWaitBtn, 4);
    } else {
        auto* waitLbl = UiTheme::makeLabel(
            myReady ? "已确认角色！等待房主开始游戏..." : "请选择角色并点击左侧「确认角色」",
            15.5f, myReady ? theme::kGreenText : theme::kGoldText, TextHAlignment::CENTER, 390.0f);
        waitLbl->setPosition(Vec2(994.0f, 166.0f));
        contentLayer_->addChild(waitLbl, 3);

        auto* leaveBtn = UiTheme::makeButton("离开房间", Size(220.0f, 40.0f), [this]() {
            leaveLobbyToEntry("已离开房间。");
        }, false, 16.0f);
        leaveBtn->setPosition(Vec2(994.0f, 108.0f));
        contentLayer_->addChild(leaveBtn, 4);
    }
}

void MultiplayerLobbyScene::updateHeroShowcase(CharacterClass cls) {
    if (!heroShowcase_) return;
    heroShowcase_->stopAllActions();
    const std::string heroKey = characterSpriteKey(cls);
    const std::string heroTex = "images/sprites/" + heroKey + ".png";
    Color3B tint = Color3B::WHITE;
    if (!fileExistsLobby(heroTex)) {
        if (cls == CharacterClass::Defect) tint = Color3B(168, 226, 255);
        else if (cls == CharacterClass::Fool) tint = Color3B(255, 222, 168);
    }
    heroShowcase_->setColor(tint);
    bool animated = false;
    heroShowcase_->setAnchorPoint(Vec2(0.5f, 0.0f));
    heroShowcase_->setPosition(Vec2(210.0f, 304.0f));
    if (const auto* spec = SpriteAnimLibrary::instance().findActor(heroKey)) {
        if (auto* idleFrame = SpriteAnimLibrary::instance().buildIdleFrame(*spec)) {
            heroShowcase_->setSpriteFrame(idleFrame);
            const float baseScale = 0.85f * (256.0f / std::max(120.0f, spec->frameH));
            heroShowcase_->setScale(baseScale);
            if (auto* clip = SpriteAnimLibrary::instance().buildClipAction(*spec, "idle", 0.85f)) {
                heroShowcase_->runAction(RepeatForever::create(clip));
                animated = true;
            }
        }
    }
    if (!animated && fileExistsLobby("images/sprites/" + heroKey + ".png")) {
        if (auto* tex = Director::getInstance()->getTextureCache()->addImage("images/sprites/" + heroKey + ".png")) {
            heroShowcase_->setTexture(tex);
            heroShowcase_->setTextureRect(Rect(Vec2::ZERO, tex->getContentSize()));
            const float baseScale = 0.74f * (280.0f / std::max(120.0f, tex->getContentSize().height));
            heroShowcase_->setScale(baseScale);
        }
    }
    if (heroNameLabel_) {
        heroNameLabel_->setString(characterNameCn(cls));
        heroNameLabel_->setColor(heroColor(cls));
    }
    if (heroMetaLabel_) {
        heroMetaLabel_->setString("最大生命: " + std::to_string(characterMaxHp(cls)) + "  ·  初始金币: 99");
    }
    if (starterRelicIcon_) {
        const std::string rPath = heroRelicPath(cls);
        if (fileExistsLobby(rPath)) {
            if (auto* tex = Director::getInstance()->getTextureCache()->addImage(rPath)) {
                starterRelicIcon_->setTexture(tex);
            }
        }
    }
    if (starterRelicLabel_) {
        if (cls == CharacterClass::Ironclad) starterRelicLabel_->setString("燃烧之血：战后回复 6 HP");
        else if (cls == CharacterClass::Silent) starterRelicLabel_->setString("蛇之戒指：首回合多抽 2 张牌");
        else if (cls == CharacterClass::Necrobinder) starterRelicLabel_->setString("束魂护符匣：每回合召唤 1 点奥斯蒂");
        else if (cls == CharacterClass::Regent) starterRelicLabel_->setString("神圣王权：战斗开始获 3 颗星辰");
        else if (cls == CharacterClass::Defect) starterRelicLabel_->setString("破损核心：战斗开始引导 1 个闪电球");
        else starterRelicLabel_->setString("歌谣长弓：开局获箭矢，擅长射击与拔矢");
    }
    if (charDescLabel_) {
        charDescLabel_->setString(heroShortDesc(cls));
    }
}

} // namespace spire
