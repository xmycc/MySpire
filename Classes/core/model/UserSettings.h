#pragma once

#include <string>

namespace spire {

struct UserSettings {
    bool fullscreen = false;
    bool fastMode = false;
    bool screenShake = true;
    bool showHoverTooltip = true;
    float bgmVolume = 0.72f;
    float sfxVolume = 0.85f;
    bool audioMuted = false;
    std::string cloudServer = "47.111.227.221:27555";

    std::string serializeToJson() const;
    bool deserializeFromJson(const std::string& jsonText);

    bool saveToFile(const std::string& filePath = "settings.json") const;
    bool loadFromFile(const std::string& filePath = "settings.json");
};

} // namespace spire
