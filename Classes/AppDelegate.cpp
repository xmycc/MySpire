#include "AppDelegate.h"
#include "audio/include/AudioEngine.h"
#include "core/model/ContentDatabase.h"
#include "scenes/SceneNavigator.h"
#include "ui/AudioManager.h"

USING_NS_CC;

static cocos2d::Size designResolutionSize = cocos2d::Size(1280, 720);

AppDelegate::AppDelegate() = default;
AppDelegate::~AppDelegate() {
    cocos2d::AudioEngine::end();
}

void AppDelegate::initGLContextAttrs() {
    GLContextAttrs glContextAttrs = {8, 8, 8, 8, 24, 8, 0};
    GLView::setGLContextAttrs(glContextAttrs);
}

bool AppDelegate::applicationDidFinishLaunching() {
    auto director = Director::getInstance();
    auto glview = director->getOpenGLView();
    if (!glview) {
#if (CC_TARGET_PLATFORM == CC_PLATFORM_WIN32) || (CC_TARGET_PLATFORM == CC_PLATFORM_MAC) || (CC_TARGET_PLATFORM == CC_PLATFORM_LINUX)
        glview = GLViewImpl::createWithRect("Slay the Spire - 杀戮尖塔 C++",
                                            cocos2d::Rect(0, 0, designResolutionSize.width, designResolutionSize.height),
                                            1.0f,
                                            true);
#else
        glview = GLViewImpl::create("Slay the Spire - 杀戮尖塔 C++");
#endif
        director->setOpenGLView(glview);
    }

    director->setDisplayStats(false);
    director->setAnimationInterval(1.0f / 60.0f);
    glview->setDesignResolutionSize(designResolutionSize.width, designResolutionSize.height, ResolutionPolicy::SHOW_ALL);

    auto fu = FileUtils::getInstance();
    fu->addSearchPath("Resources");

    std::string modsDir;
#if (CC_TARGET_PLATFORM == CC_PLATFORM_ANDROID) || (CC_TARGET_PLATFORM == CC_PLATFORM_IOS)
    modsDir = fu->getWritablePath() + "mods";
#else
    const std::string dataPath = fu->fullPathForFilename("data/cards.json");
    if (!dataPath.empty()) {
        const auto pos = dataPath.find_last_of("/\\");
        if (pos != std::string::npos) {
            const std::string dataDir = dataPath.substr(0, pos);
            const auto parentPos = dataDir.find_last_of("/\\");
            if (parentPos != std::string::npos) {
                modsDir = dataDir.substr(0, parentPos) + "/mods";
            }
        }
    }
#endif

    auto assetReader = [fu](const std::string& rel, std::string& outText) -> bool {
        outText = fu->getStringFromFile("data/" + rel);
        return !outText.empty();
    };
    std::string err;
    if (!spire::ContentDatabase::instance().loadFromReader(assetReader, modsDir, &err)) {
        CCLOG("ContentDatabase load failed: %s", err.c_str());
    }

    spire::SceneNavigator::instance().loadSettings();
    spire::AudioManager::instance().applySettings(spire::SceneNavigator::instance().settings());
    spire::SceneNavigator::instance().gotoTitle();
    return true;
}

void AppDelegate::applicationDidEnterBackground() {
    Director::getInstance()->stopAnimation();
    spire::AudioManager::instance().pauseAll();
}

void AppDelegate::applicationWillEnterForeground() {
    Director::getInstance()->startAnimation();
    spire::AudioManager::instance().resumeAll();
    spire::SceneNavigator::instance().requestCoopResync();
}
