/**
 * @file TvSettings.h
 * @brief The TV-specific settings (webos.ini in the data folder).
 *
 * The port keeps its own settings in settings.ini and edits them in the
 * pause menu. These are the ones that only exist on the TV:
 *   internal_resolution   lines the game renders at before it is scaled to
 *                         the screen (webos_render_scale.c); "native" = the
 *                         screen's own resolution
 *   etc2_textures         re-encode texture pack files the GPU cannot read
 *                         (BC/DXT) to ETC2 instead of keeping them as plain
 *                         RGBA (webos_bc_decode.c)
 *
 * The upload page reads and changes them (TransferServer.cpp); the game reads
 * them through webos_transfer_settings() and picks up changes while it runs.
 * Writes go to a temporary file renamed over webos.ini, so a power cut never
 * leaves a half-written file.
 */
#ifndef ACWEBOS_TV_SETTINGS_H
#define ACWEBOS_TV_SETTINGS_H

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace acwebos
{

/** One snapshot of the settings. */
struct TvSettingsValues {
    int internalHeight = 0;      ///< 0 = native, otherwise one of TvSettings::kInternalHeights.
    bool etc2Textures  = false;  ///< Re-encode decoded BC textures to ETC2.

    bool operator==(const TvSettingsValues &other) const
    {
        return internalHeight == other.internalHeight && etc2Textures == other.etc2Textures;
    }
};

class TvSettings
{
public:
    /** The file, relative to the data folder. */
    static constexpr const char *kFileName = "webos.ini";

    /**
     * Internal resolutions offered, in lines (16:9 widths follow from the
     * screen's shape). Below 1080 trades sharpness for speed; 1440 renders
     * more than the screen shows and scales it down (smoother edges, slower).
     */
    static constexpr std::array<int, 5> kInternalHeights = { 540, 720, 900, 1080, 1440 };

    /** @param path Absolute path of webos.ini. Nothing is read until Load(). */
    explicit TvSettings(std::string path);

    TvSettings(const TvSettings &)            = delete;
    TvSettings &operator=(const TvSettings &) = delete;

    /** Reads the file; missing keys and unknown values keep their defaults. Writes the file if it does not exist. */
    void Load();

    /** Thread-safe copy of the current values. */
    TvSettingsValues Get() const;

    /**
     * Validates @p values, saves them and bumps Generation().
     * @param[out] error Why the values were refused or could not be saved.
     * @return Whether they were saved.
     */
    bool Set(const TvSettingsValues &values, std::string *error);

    /** Changes each time new values are saved, so readers can poll cheaply. */
    std::uint32_t Generation() const { return generation_.load(); }

    /** Whether @p height is 0 (native) or one of kInternalHeights. */
    static bool IsValidHeight(int height);

private:
    /** Writes @p values to path_ through a temporary file. @return Empty on success, else the reason. */
    std::string Write(const TvSettingsValues &values) const;

    const std::string path_;
    mutable std::mutex mutex_;
    TvSettingsValues values_;
    std::atomic<std::uint32_t> generation_{ 1 };
};

} // namespace acwebos

#endif // ACWEBOS_TV_SETTINGS_H
