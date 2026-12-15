#pragma once

#include <string>

namespace spire {

struct UserSettings {
    bool fullscreen = false;
    bool fastMode = false;
    bool screenShake = true;
    bool showHoverTooltip = true;

    std::string serializeToJson() const;
    bool deserializeFromJson(const std::string& jsonText);

    bool saveToFile(const std::string& filePath = "settings.json") const;
    bool loadFromFile(const std::string& filePath = "settings.json");
};

} // namespace spire
