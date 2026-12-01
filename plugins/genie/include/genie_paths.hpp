#pragma once

// Where Genie looks for models and keeps presets (portable; no DPF).
//   models:  <bundle>/Contents/Resources/models   (shipped in the VST3 bundle)
//            $HOME/.vst3/genie-data/models          (user additions; same convention as drumgen)
//            GENIE_SOURCE_MODEL_DIR                 (compile-time, for the standalone/screenshot
//                                                    build that has no bundle; may not exist)
//   presets: $HOME/.config/downspout/genie/presets  ($USERPROFILE on Windows), created on demand.
// A ModelLibrary takes the first file with a given stem, so the bundle's models win.

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace genie {

inline std::string homeDirectory()
{
    const char* home = std::getenv("HOME");
    if (!home || !*home)
        home = std::getenv("USERPROFILE");
    return home ? home : "";
}

inline std::vector<std::string> modelDirectories(const char* bundlePath)
{
    std::vector<std::string> dirs;
    if (bundlePath && *bundlePath)
        dirs.push_back(std::string(bundlePath) + "/Contents/Resources/models");
    const std::string home = homeDirectory();
    if (!home.empty())
        dirs.push_back(home + "/.vst3/genie-data/models");
#ifdef GENIE_SOURCE_MODEL_DIR
    dirs.push_back(GENIE_SOURCE_MODEL_DIR);
#endif
    return dirs;
}

inline std::string presetDirectory()
{
    const std::string home = homeDirectory();
    if (home.empty())
        return {};
    const std::string dir = home + "/.config/downspout/genie/presets";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

} // namespace genie
