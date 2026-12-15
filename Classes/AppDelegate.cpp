#include "AppDelegate.h"
#include "core/model/ContentDatabase.h"
#include "scenes/SceneNavigator.h"

USING_NS_CC;

static cocos2d::Size designResolutionSize = cocos2d::Size(1280, 720);

AppDelegate::AppDelegate() = default;
AppDelegate::~AppDelegate() = default;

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

    const std::string dataPath = fu->fullPathForFilename("data/cards.json");
    std::string dataDir = "Resources/data";
    if (!dataPath.empty()) {
        const auto pos = dataPath.find_last_of("/\\");
        if (pos != std::string::npos) {
            dataDir = dataPath.substr(0, pos);
        }
    }
    std::string err;
    if (!spire::ContentDatabase::instance().loadFromDirectory(dataDir, &err)) {
        CCLOG("ContentDatabase load failed: %s", err.c_str());
    }

    spire::SceneNavigator::instance().loadSettings();
    spire::SceneNavigator::instance().gotoTitle();
    return true;
}

void AppDelegate::applicationDidEnterBackground() {
    Director::getInstance()->stopAnimation();
}

void AppDelegate::applicationWillEnterForeground() {
    Director::getInstance()->startAnimation();
}
