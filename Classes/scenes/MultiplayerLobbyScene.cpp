#include "scenes/MultiplayerLobbyScene.h"
#include "core/generic/Random.h"
#include "scenes/SceneNavigator.h"
#include "ui/SpriteAnimator.h"
#include "ui/UiTheme.h"
#include <chrono>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

USING_NS_CC;

namespace spire {

namespace {

std::string heroRelicPath(CharacterClass cls) {
    switch (cls) {
        case CharacterClass::Ironclad:    return "images/relics/relic_burning_blood.png";
        case CharacterClass::Silent:      return "images/relics/relic_ring_of_the_snake.png";
        case CharacterClass::Necrobinder: return "images/relics/relic_bound_phylactery.png";
        case CharacterClass::Regent:      return "images/relics/relic_crown_of_stars.png";
    }
    return "images/relics/relic_burning_blood.png";
}

Color3B heroColor(CharacterClass cls) {
    switch (cls) {
        case CharacterClass::Ironclad:    return theme::kGoldText;
        case CharacterClass::Silent:      return theme::kGreenText;
        case CharacterClass::Necrobinder: return Color3B(206, 152, 255);
        case CharacterClass::Regent:      return Color3B(130, 214, 255);
    }
    return theme::kCreamText;
}

const char* heroShortDesc(CharacterClass cls) {
    switch (cls) {
        case CharacterClass::Ironclad:    return "80 HP · 燃烧之血：战后回 6 血。擅长力量爆发与高额格挡。";
        case CharacterClass::Silent:      return "70 HP · 蛇之戒指：首回合多抽 2 牌。擅长剧毒与小刀连击。";
        case CharacterClass::Necrobinder: return "66 HP · 束魂护符匣：每回合召唤奥斯蒂。擅长厄运与召唤护主。";
        case CharacterClass::Regent:      return "75 HP · 星辰王冠：开局获 3 星辰。擅长星辰资源与锻造兵器。";
    }
    return "";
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

    auto* bg = UiTheme::makeSpriteOrFallback("images/bg/bg_title.png", Size(1280, 720), Color4B(14, 16, 28, 255));
    bg->setPosition(Vec2(640.0f, 360.0f));
    bg->setColor(Color3B(165, 175, 200));
    addChild(bg, 0);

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

    statusLabel_ = UiTheme::makeLabel("支持局域网自动发现房间，或直接输入房主 IP 加入 (2-4人)。", 16.0f, theme::kCreamText);
    statusLabel_->setDimensions(1120.0f, 28.0f);
    statusLabel_->setHorizontalAlignment(TextHAlignment::CENTER);
    statusLabel_->setVerticalAlignment(TextVAlignment::CENTER);
    statusLabel_->setOverflow(Label::Overflow::SHRINK);
    statusLabel_->setPosition(Vec2(640.0f, 44.0f));
    addChild(statusLabel_, 10);

    // Input focus touch listener
    auto* touch = EventListenerTouchOneByOne::create();
    touch->onTouchBegan = [this](Touch* t, Event*) {
        const Vec2 p = t->getLocation();
        InputField hit = InputField::None;
        for (const auto& box : inputBoxes_) {
            if (box.rect.containsPoint(p)) {
                hit = box.field;
                break;
            }
        }
        if (focusedField_ != hit) {
            focusedField_ = hit;
            caretTimer_ = 0.0f;
            caretVisible_ = true;
            refreshInputLabels();
        }
        return false;
    };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(touch, this);

    // Keyboard input listener for active text box
    auto ctrlHeld = std::make_shared<bool>(false);
    auto* kb = EventListenerKeyboard::create();
    kb->onKeyPressed = [this, ctrlHeld](EventKeyboard::KeyCode code, Event* e) {
        if (code == EventKeyboard::KeyCode::KEY_CTRL || code == EventKeyboard::KeyCode::KEY_RIGHT_CTRL) {
            *ctrlHeld = true;
            return;
        }
        if (focusedField_ == InputField::None) return;

        std::string* target = nullptr;
        std::size_t maxLen = 24;
        if (focusedField_ == InputField::Nickname) { target = &nickname_; maxLen = 16; }
        else if (focusedField_ == InputField::IpAddress) { target = &ipInput_; maxLen = 40; }
        else if (focusedField_ == InputField::Port) { target = &portInput_; maxLen = 5; }
        else if (focusedField_ == InputField::Seed) { target = &seedInput_; maxLen = 18; }
        if (!target) return;

        if (*ctrlHeld && code == EventKeyboard::KeyCode::KEY_V) {
            const std::string clip = readClipboardText();
            for (char ch : clip) {
                if (target->size() >= maxLen) break;
                if (ch >= 32 && ch <= 126) target->push_back(ch);
            }
            refreshInputLabels();
            e->stopPropagation();
            return;
        }
        if (code == EventKeyboard::KeyCode::KEY_ESCAPE ||
            code == EventKeyboard::KeyCode::KEY_RETURN ||
            code == EventKeyboard::KeyCode::KEY_KP_ENTER) {
            focusedField_ = InputField::None;
            refreshInputLabels();
            e->stopPropagation();
            return;
        }
        if (code == EventKeyboard::KeyCode::KEY_BACKSPACE || code == EventKeyboard::KeyCode::KEY_DELETE) {
            if (!target->empty()) {
                target->pop_back();
                refreshInputLabels();
            }
            e->stopPropagation();
            return;
        }
        char typed = '\0';
        const int ci = static_cast<int>(code);
        if (ci >= static_cast<int>(EventKeyboard::KeyCode::KEY_0) &&
            ci <= static_cast<int>(EventKeyboard::KeyCode::KEY_9)) {
            typed = static_cast<char>('0' + (ci - static_cast<int>(EventKeyboard::KeyCode::KEY_0)));
        } else if (ci >= static_cast<int>(EventKeyboard::KeyCode::KEY_A) &&
                   ci <= static_cast<int>(EventKeyboard::KeyCode::KEY_Z)) {
            typed = static_cast<char>('a' + (ci - static_cast<int>(EventKeyboard::KeyCode::KEY_A)));
        } else if (ci >= static_cast<int>(EventKeyboard::KeyCode::KEY_CAPITAL_A) &&
                   ci <= static_cast<int>(EventKeyboard::KeyCode::KEY_CAPITAL_Z)) {
            typed = static_cast<char>('A' + (ci - static_cast<int>(EventKeyboard::KeyCode::KEY_CAPITAL_A)));
        } else if (code == EventKeyboard::KeyCode::KEY_PERIOD) {
            typed = '.';
        } else if (code == EventKeyboard::KeyCode::KEY_SEMICOLON || code == EventKeyboard::KeyCode::KEY_COLON) {
            typed = ':';
        } else if (code == EventKeyboard::KeyCode::KEY_MINUS) {
            typed = '-';
        } else if (code == EventKeyboard::KeyCode::KEY_UNDERSCORE) {
            typed = '_';
        }
        if (focusedField_ == InputField::Port && (typed < '0' || typed > '9')) {
            typed = '\0';
        }
        if (typed != '\0' && target->size() < maxLen) {
            target->push_back(typed);
            refreshInputLabels();
            e->stopPropagation();
        }
    };
    kb->onKeyReleased = [ctrlHeld](EventKeyboard::KeyCode code, Event*) {
        if (code == EventKeyboard::KeyCode::KEY_CTRL || code == EventKeyboard::KeyCode::KEY_RIGHT_CTRL) {
            *ctrlHeld = false;
        }
    };
    _eventDispatcher->addEventListenerWithSceneGraphPriority(kb, this);

    net_ = SceneNavigator::instance().netTransport();
    if (!net_ || !net_->isConnected()) {
        net_.reset();
        scanner_.start(kDefaultLanDiscoveryPort);
    }

    rebuildCurrentView();
    scheduleUpdate();
    return true;
}

std::string MultiplayerLobbyScene::readClipboardText() const {
#ifdef _WIN32
    std::string out;
    if (!OpenClipboard(nullptr)) return out;
    HANDLE hData = GetClipboardData(CF_TEXT);
    if (hData) {
        const char* txt = static_cast<const char*>(GlobalLock(hData));
        if (txt) {
            out = txt;
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    return out;
#else
    return "";
#endif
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
}

std::string MultiplayerLobbyScene::buildLobbySignature(const LobbyState& st) const {
    std::ostringstream oss;
    oss << static_cast<int>(st.phase) << '|' << st.roomName << '|' << st.port << '|' << st.seed << '|';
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
    if (focusedField_ != InputField::None) {
        caretTimer_ += dt;
        const bool nextVis = (static_cast<int>(caretTimer_ * 2.0f) % 2 == 0);
        if (nextVis != caretVisible_) {
            caretVisible_ = nextVis;
            refreshInputLabels();
        }
    }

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

void MultiplayerLobbyScene::rebuildCurrentView() {
    contentLayer_->removeAllChildren();
    inputBoxes_.clear();
    lanListNode_ = nullptr;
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

void MultiplayerLobbyScene::refreshInputLabels() {
    for (const auto& box : inputBoxes_) {
        if (!box.bg || !box.label) continue;
        const bool active = (focusedField_ == box.field);
        box.bg->clear();
        box.bg->drawSolidRect(box.rect.origin,
                              Vec2(box.rect.getMaxX(), box.rect.getMaxY()),
                              Color4F(0.06f, 0.08f, 0.13f, 0.95f));
        box.bg->drawRect(box.rect.origin,
                         Vec2(box.rect.getMaxX(), box.rect.getMaxY()),
                         active ? Color4F(0.95f, 0.78f, 0.30f, 0.98f)
                                : Color4F(0.42f, 0.38f, 0.30f, 0.85f));
        std::string txt;
        std::string placeholder;
        if (box.field == InputField::Nickname) { txt = nickname_; placeholder = "输入玩家昵称..."; }
        else if (box.field == InputField::IpAddress) { txt = ipInput_; placeholder = "如 192.168.1.10:27555"; }
        else if (box.field == InputField::Port) { txt = portInput_; placeholder = "27555"; }
        else if (box.field == InputField::Seed) { txt = seedInput_; placeholder = "留空则自动生成"; }

        if (txt.empty() && !active) {
            box.label->setString(placeholder);
            box.label->setColor(theme::kMutedText);
        } else {
            box.label->setString(txt + ((active && caretVisible_) ? "|" : ""));
            box.label->setColor(theme::kCreamText);
        }
    }
}

void MultiplayerLobbyScene::buildEntryBrowser() {
    auto addInputBox = [&](InputField field, const Rect& rect) {
        auto* bg = DrawNode::create();
        contentLayer_->addChild(bg, 2);
        auto* lbl = UiTheme::makeLabel("", 15.0f, theme::kCreamText);
        lbl->setAnchorPoint(Vec2(0.0f, 0.5f));
        lbl->setDimensions(rect.size.width - 16.0f, rect.size.height - 6.0f);
        lbl->setVerticalAlignment(TextVAlignment::CENTER);
        lbl->setOverflow(Label::Overflow::SHRINK);
        lbl->setPosition(Vec2(rect.origin.x + 8.0f, rect.getMidY()));
        contentLayer_->addChild(lbl, 3);
        inputBoxes_.push_back(InputBoxVisual{rect, bg, lbl, field});
    };

    // Left Panel: Create Room + Direct IP Join (x = 58..524, y = 78..602)
    auto* leftPanel = UiTheme::makePanel(Size(466.0f, 524.0f));
    leftPanel->setPosition(Vec2(291.0f, 340.0f));
    leftPanel->setOpacity(232);
    contentLayer_->addChild(leftPanel, 1);

    auto* leftTitle = UiTheme::makeLabel("身份设置与连接", 22.0f, theme::kGoldText);
    leftTitle->setPosition(Vec2(291.0f, 566.0f));
    contentLayer_->addChild(leftTitle, 3);

    auto* nickLbl = UiTheme::makeLabel("玩家昵称", 15.0f, theme::kCreamText);
    nickLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    nickLbl->setPosition(Vec2(88.0f, 522.0f));
    contentLayer_->addChild(nickLbl, 3);
    addInputBox(InputField::Nickname, Rect(88.0f, 474.0f, 290.0f, 36.0f));

    auto* randNickBtn = UiTheme::makeButton("随机昵称", Size(106.0f, 36.0f), [this]() {
        const auto tag = static_cast<unsigned int>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count() % 9000 + 1000);
        nickname_ = "Player" + std::to_string(tag);
        refreshInputLabels();
    }, false, 14.0f);
    randNickBtn->setPosition(Vec2(438.0f, 492.0f));
    contentLayer_->addChild(randNickBtn, 3);

    // Host Room Section
    auto* hostSec = DrawNode::create();
    hostSec->drawLine(Vec2(84.0f, 452.0f), Vec2(498.0f, 452.0f), Color4F(0.65f, 0.54f, 0.34f, 0.45f));
    contentLayer_->addChild(hostSec, 2);

    auto* portLbl = UiTheme::makeLabel("监听端口", 14.5f, theme::kCreamText);
    portLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    portLbl->setPosition(Vec2(88.0f, 428.0f));
    contentLayer_->addChild(portLbl, 3);
    addInputBox(InputField::Port, Rect(88.0f, 382.0f, 124.0f, 34.0f));

    auto* seedLbl = UiTheme::makeLabel("冒险种子 (可选)", 14.5f, theme::kCreamText);
    seedLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    seedLbl->setPosition(Vec2(230.0f, 428.0f));
    contentLayer_->addChild(seedLbl, 3);
    addInputBox(InputField::Seed, Rect(230.0f, 382.0f, 262.0f, 34.0f));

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
    myIpLbl->setPosition(Vec2(88.0f, 354.0f));
    contentLayer_->addChild(myIpLbl, 3);

    auto* hostBtn = UiTheme::makeButton("创建房间 (作为房主 · 2-4人)", Size(404.0f, 46.0f), [this]() {
        focusedField_ = InputField::None;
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
        setStatus("已创建房间，等待至少 1 名队友连接后再进入选角。", false);
        rebuildCurrentView();
    }, true, 18.0f);
    hostBtn->setPosition(Vec2(291.0f, 306.0f));
    contentLayer_->addChild(hostBtn, 3);

    // Direct IP Join Section
    auto* ipSec = DrawNode::create();
    ipSec->drawLine(Vec2(84.0f, 260.0f), Vec2(498.0f, 260.0f), Color4F(0.65f, 0.54f, 0.34f, 0.45f));
    contentLayer_->addChild(ipSec, 2);

    auto* ipLbl = UiTheme::makeLabel("通过 IP 直连 (格式: IP 或 IP:端口)", 15.0f, theme::kCreamText);
    ipLbl->setAnchorPoint(Vec2(0.0f, 0.5f));
    ipLbl->setPosition(Vec2(88.0f, 238.0f));
    contentLayer_->addChild(ipLbl, 3);
    addInputBox(InputField::IpAddress, Rect(88.0f, 190.0f, 290.0f, 36.0f));

    auto* pasteBtn = UiTheme::makeButton("粘贴地址", Size(106.0f, 36.0f), [this]() {
        const std::string clip = readClipboardText();
        if (!clip.empty()) {
            ipInput_.clear();
            for (char ch : clip) {
                if (ipInput_.size() >= 40) break;
                if (ch >= 33 && ch <= 126) ipInput_.push_back(ch);
            }
            refreshInputLabels();
        }
    }, false, 14.0f);
    pasteBtn->setPosition(Vec2(438.0f, 208.0f));
    contentLayer_->addChild(pasteBtn, 3);

    auto* joinIpBtn = UiTheme::makeButton("通过 IP 连接房间", Size(404.0f, 44.0f), [this]() {
        focusedField_ = InputField::None;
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
    }, false, 17.5f);
    joinIpBtn->setPosition(Vec2(291.0f, 146.0f));
    contentLayer_->addChild(joinIpBtn, 3);

    auto* backBtn = UiTheme::makeButton("返回主菜单", Size(210.0f, 38.0f), [this]() {
        scanner_.stop();
        SceneNavigator::instance().gotoTitle();
    }, false, 15.5f);
    backBtn->setPosition(Vec2(291.0f, 98.0f));
    contentLayer_->addChild(backBtn, 3);

    // Right Panel: LAN Auto-Discovery Room Browser (x = 550..1224, y = 78..602)
    auto* rightPanel = UiTheme::makePanel(Size(674.0f, 524.0f));
    rightPanel->setPosition(Vec2(887.0f, 340.0f));
    rightPanel->setOpacity(232);
    contentLayer_->addChild(rightPanel, 1);

    auto* rightTitle = UiTheme::makeLabel("局域网房间列表 (自动扫描中)", 22.0f, theme::kGoldText);
    rightTitle->setPosition(Vec2(820.0f, 566.0f));
    contentLayer_->addChild(rightTitle, 3);

    auto* refreshBtn = UiTheme::makeButton("立即刷新", Size(116.0f, 34.0f), [this]() {
        lastLanSig_.clear();
        refreshLanList();
    }, false, 14.5f);
    refreshBtn->setPosition(Vec2(1134.0f, 566.0f));
    contentLayer_->addChild(refreshBtn, 3);

    lanListNode_ = Node::create();
    contentLayer_->addChild(lanListNode_, 3);

    refreshInputLabels();
    refreshLanList();
}

void MultiplayerLobbyScene::refreshLanList() {
    if (!lanListNode_) return;
    lanListNode_->removeAllChildren();
    const auto rooms = scanner_.rooms();
    if (rooms.empty()) {
        auto* emptyLbl = UiTheme::makeLabel("暂未发现局域网房间\n\n提示：房主点击「创建房间」后会自动广播；\n若跨网段或防火墙拦截广播，请在左侧直接输入 IP 连接。",
                                            17.0f, theme::kMutedText, TextHAlignment::CENTER, 560.0f);
        emptyLbl->setPosition(Vec2(887.0f, 355.0f));
        lanListNode_->addChild(emptyLbl);
        return;
    }

    float y = 500.0f;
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

    const auto ips = NetUtils::getLocalLanIpv4Addresses();
    std::string addrInfo = isHost
                               ? ("邀请IP: " + ips[0] + ":" + std::to_string(st.port) + "   (同机测试可用 127.0.0.1:" + std::to_string(st.port) + ")")
                               : ("已连接端口: " + std::to_string(st.port));
    addrInfo += "   ·   当前人数: " + std::to_string(connCount) + " / " + std::to_string(kMaxCoopPlayers);
    auto* infoLbl = UiTheme::makeLabel(addrInfo, 15.5f, theme::kBlueText);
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

    auto* leftTitle = UiTheme::makeLabel("选择你的角色", 24.0f, theme::kGoldText);
    leftTitle->setPosition(Vec2(398.0f, 566.0f));
    contentLayer_->addChild(leftTitle, 3);

    heroShowcase_ = UiTheme::makeSpriteOrFallback("images/sprites/hero_ironclad.png", Size(200, 220), Color4B::GRAY);
    heroShowcase_->setPosition(Vec2(210.0f, 404.0f));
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

    // 4 Hero Selection Crests
    static constexpr CharacterClass kClasses[4] = {
        CharacterClass::Ironclad,
        CharacterClass::Silent,
        CharacterClass::Necrobinder,
        CharacterClass::Regent
    };
    const char* kTex[4] = {
        "images/ui/char_btn_ironclad.png",
        "images/ui/char_btn_silent.png",
        "images/ui/char_btn_necrobinder.png",
        "images/ui/char_btn_regent.png"
    };
    const char* kLabels[4] = {"铁甲战士", "静谧猎手", "亡灵契约", "星穹摄政"};

    crestRing_ = UiTheme::makeSpriteOrFallback("images/map/map_ring.png", Size(88, 88), Color4B::YELLOW);
    crestRing_->setScale(0.84f);
    crestRing_->runAction(RepeatForever::create(RotateBy::create(12.0f, 360.0f)));
    contentLayer_->addChild(crestRing_, 3);

    for (int i = 0; i < 4; ++i) {
        const Vec2 pos(170.0f + i * 150.0f, 224.0f);
        auto* btn = ui::Button::create(kTex[i], kTex[i]);
        btn->setPosition(pos);
        btn->setScale(0.50f);
        btn->setEnabled(!myReady);
        if (myReady) btn->setOpacity(150);
        const CharacterClass cls = kClasses[i];
        btn->addClickEventListener([this, cls](Ref*) {
            if (net_ && net_->setLocalHero(cls)) {
                localPreviewHero_ = cls;
                updateHeroShowcase(cls);
                lastLobbySig_.clear();
            }
        });
        contentLayer_->addChild(btn, 4);

        auto* lbl = UiTheme::makeLabel(kLabels[i], 14.0f, heroColor(cls));
        lbl->setPosition(Vec2(pos.x, 174.0f));
        contentLayer_->addChild(lbl, 4);

        if (cls == localPreviewHero_) {
            crestRing_->setPosition(pos);
        }
    }

    auto* confirmBtn = UiTheme::makeButton(myReady ? "取消确认 (重新选角)" : "确认角色", Size(260.0f, 48.0f), [this, myReady]() {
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

        auto* rd = UiTheme::makeLabel(!m.connected ? "已断开" : (m.ready ? "✓ 已确认" : "选择中..."),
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
    bool animated = false;
    if (const auto* spec = SpriteAnimLibrary::instance().findActor(heroKey)) {
        if (auto* idleFrame = SpriteAnimLibrary::instance().buildIdleFrame(*spec)) {
            heroShowcase_->setSpriteFrame(idleFrame);
            heroShowcase_->setScale(0.76f * (224.0f / std::max(120.0f, spec->frameH)));
            if (auto* clip = SpriteAnimLibrary::instance().buildClipAction(*spec, "idle", 0.85f)) {
                heroShowcase_->runAction(RepeatForever::create(clip));
                animated = true;
            }
        }
    }
    if (!animated) {
        if (auto* tex = Director::getInstance()->getTextureCache()->addImage("images/sprites/" + heroKey + ".png")) {
            heroShowcase_->setTexture(tex);
            heroShowcase_->setTextureRect(Rect(Vec2::ZERO, tex->getContentSize()));
            heroShowcase_->setScale(0.72f);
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
        if (auto* tex = Director::getInstance()->getTextureCache()->addImage(heroRelicPath(cls))) {
            starterRelicIcon_->setTexture(tex);
        }
    }
    if (starterRelicLabel_) {
        if (cls == CharacterClass::Ironclad) starterRelicLabel_->setString("燃烧之血：战后回复 6 HP");
        else if (cls == CharacterClass::Silent) starterRelicLabel_->setString("蛇之戒指：首回合多抽 2 张牌");
        else if (cls == CharacterClass::Necrobinder) starterRelicLabel_->setString("束魂护符匣：每回合召唤 1 点奥斯蒂");
        else starterRelicLabel_->setString("星辰王冠：战斗开始获 3 颗星辰");
    }
    if (charDescLabel_) {
        charDescLabel_->setString(heroShortDesc(cls));
    }
}

} // namespace spire
