/**
 * @file TvSettings.cpp
 * @brief Implementation of the TV-specific settings (see TvSettings.h).
 */
#include "TvSettings.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <utility>

namespace acwebos
{

namespace
{

/** @p text without leading and trailing spaces, tabs and line ends. */
std::string Trim(const std::string &text)
{
    const char *const kSpace = " \t\r\n";
    const std::size_t first  = text.find_first_not_of(kSpace);
    if (first == std::string::npos)
        return std::string();
    const std::size_t last = text.find_last_not_of(kSpace);
    return text.substr(first, last - first + 1);
}

/** Parses a whole decimal number. @return Whether all of @p text was one. */
bool ParseInt(const std::string &text, int *value)
{
    if (text.empty() || text.size() > 6)
        return false;
    int result = 0;
    for (const char c : text) {
        if (c < '0' || c > '9')
            return false;
        result = result * 10 + (c - '0');
    }
    *value = result;
    return true;
}

} // namespace

TvSettings::TvSettings(std::string path) : path_(std::move(path)) {}

bool TvSettings::IsValidHeight(int height)
{
    return height == 0 || std::find(kInternalHeights.begin(), kInternalHeights.end(), height) != kInternalHeights.end();
}

void TvSettings::Load()
{
    std::ifstream in(path_);
    if (!in) {
        const std::string error = Write(TvSettingsValues{});
        if (!error.empty())
            std::fprintf(stderr, "[AC/webOS] %s: %s\n", kFileName, error.c_str());
        return;
    }

    TvSettingsValues loaded;
    std::string line;
    while (std::getline(in, line)) {
        const std::string trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';' || trimmed[0] == '[')
            continue;
        const std::size_t equals = trimmed.find('=');
        if (equals == std::string::npos)
            continue;
        const std::string key   = Trim(trimmed.substr(0, equals));
        const std::string value = Trim(trimmed.substr(equals + 1));
        int number              = 0;

        if (key == "internal_resolution") {
            if (value == "native")
                loaded.internalHeight = 0;
            else if (ParseInt(value, &number) && IsValidHeight(number))
                loaded.internalHeight = number;
            else
                std::fprintf(stderr, "[AC/webOS] %s: ignoring internal_resolution = %s\n", kFileName, value.c_str());
        }
        else if (key == "etc2_textures") {
            if (ParseInt(value, &number) && (number == 0 || number == 1))
                loaded.etc2Textures = number == 1;
            else
                std::fprintf(stderr, "[AC/webOS] %s: ignoring etc2_textures = %s\n", kFileName, value.c_str());
        }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    values_ = loaded;
    std::printf("[AC/webOS] %s: internal_resolution=%d etc2_textures=%d\n", kFileName, loaded.internalHeight,
                loaded.etc2Textures ? 1 : 0);
}

TvSettingsValues TvSettings::Get() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return values_;
}

bool TvSettings::Set(const TvSettingsValues &values, std::string *error)
{
    if (!IsValidHeight(values.internalHeight)) {
        if (error)
            *error = "That internal resolution is not offered.";
        return false;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const std::string writeError = Write(values);
    if (!writeError.empty()) {
        if (error)
            *error = writeError;
        return false;
    }
    values_ = values;
    generation_.fetch_add(1);
    return true;
}

std::string TvSettings::Write(const TvSettingsValues &values) const
{
    std::ostringstream text;
    text << "# Animal Crossing for webOS: settings that only exist on the TV.\n"
         << "# The upload page changes them too; the game picks changes up while it runs.\n"
         << "\n"
         << "[Video]\n"
         << "# Lines the game renders at before it is scaled to the screen:\n"
         << "# native (the screen's own), 540, 720, 900, 1080 or 1440\n"
         << "internal_resolution = ";
    if (values.internalHeight == 0)
        text << "native";
    else
        text << values.internalHeight;
    text << "\n"
         << "\n"
         << "[Textures]\n"
         << "# Texture pack files the GPU cannot read (BC/DXT) are decoded on the TV.\n"
         << "# 1 = re-encode them to ETC2 (4 to 8 times less video memory, kept in etc2_cache/),\n"
         << "# 0 = keep them as plain RGBA (best quality, most memory)\n"
         << "etc2_textures = " << (values.etc2Textures ? 1 : 0) << "\n";

    const std::string temporary = path_ + ".part";
    {
        std::ofstream out(temporary, std::ios::trunc);
        if (!out || !(out << text.str()) || !out.flush())
            return std::string("could not write ") + kFileName + " (" + std::strerror(errno) + ")";
    }
    if (std::rename(temporary.c_str(), path_.c_str()) != 0) {
        std::remove(temporary.c_str());
        return std::string("could not replace ") + kFileName + " (" + std::strerror(errno) + ")";
    }
    return std::string();
}

} // namespace acwebos
