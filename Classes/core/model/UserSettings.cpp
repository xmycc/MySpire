#include "core/model/UserSettings.h"
#include "json/document.h"
#include "json/prettywriter.h"
#include "json/stringbuffer.h"
#include <fstream>
#include <sstream>

namespace spire {

std::string UserSettings::serializeToJson() const {
    rapidjson::StringBuffer sb;
    rapidjson::PrettyWriter<rapidjson::StringBuffer> w(sb);
    w.StartObject();
    w.Key("fullscreen"); w.Bool(fullscreen);
    w.Key("fastMode"); w.Bool(fastMode);
    w.Key("screenShake"); w.Bool(screenShake);
    w.Key("showHoverTooltip"); w.Bool(showHoverTooltip);
    w.Key("bgmVolume"); w.Double(static_cast<double>(bgmVolume));
    w.Key("sfxVolume"); w.Double(static_cast<double>(sfxVolume));
    w.Key("audioMuted"); w.Bool(audioMuted);
    w.Key("cloudServer"); w.String(cloudServer.c_str());
    w.EndObject();
    return sb.GetString();
}

bool UserSettings::deserializeFromJson(const std::string& jsonText) {
    rapidjson::Document doc;
    doc.Parse(jsonText.c_str());
    if (doc.HasParseError() || !doc.IsObject()) {
        return false;
    }
    if (doc.HasMember("fullscreen") && doc["fullscreen"].IsBool()) {
        fullscreen = doc["fullscreen"].GetBool();
    }
    if (doc.HasMember("fastMode") && doc["fastMode"].IsBool()) {
        fastMode = doc["fastMode"].GetBool();
    }
    if (doc.HasMember("screenShake") && doc["screenShake"].IsBool()) {
        screenShake = doc["screenShake"].GetBool();
    }
    if (doc.HasMember("showHoverTooltip") && doc["showHoverTooltip"].IsBool()) {
        showHoverTooltip = doc["showHoverTooltip"].GetBool();
    }
    if (doc.HasMember("bgmVolume") && doc["bgmVolume"].IsNumber()) {
        bgmVolume = static_cast<float>(doc["bgmVolume"].GetDouble());
        if (bgmVolume < 0.0f) bgmVolume = 0.0f;
        if (bgmVolume > 1.0f) bgmVolume = 1.0f;
    }
    if (doc.HasMember("sfxVolume") && doc["sfxVolume"].IsNumber()) {
        sfxVolume = static_cast<float>(doc["sfxVolume"].GetDouble());
        if (sfxVolume < 0.0f) sfxVolume = 0.0f;
        if (sfxVolume > 1.0f) sfxVolume = 1.0f;
    }
    if (doc.HasMember("audioMuted") && doc["audioMuted"].IsBool()) {
        audioMuted = doc["audioMuted"].GetBool();
    }
    if (doc.HasMember("cloudServer") && doc["cloudServer"].IsString()) {
        cloudServer = doc["cloudServer"].GetString();
    }
    return true;
}

bool UserSettings::saveToFile(const std::string& filePath) const {
    std::ofstream ofs(filePath, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs << serializeToJson();
    return ofs.good();
}

bool UserSettings::loadFromFile(const std::string& filePath) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return deserializeFromJson(ss.str());
}

} // namespace spire
