#pragma once

#include <cstdlib>
#include <string>
#include <sys/stat.h>

// Where the recordings live.
namespace sounds {

inline bool exists(const std::string &path) {
    struct stat info;
    return ::stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

// The concert piano, which bin/get-piano puts in the user's data folder.
inline std::string grand() {
    if (const char *path = std::getenv("OMAPIANO_PIANO"))
        return path;
    const char *data = std::getenv("XDG_DATA_HOME"), *home = std::getenv("HOME");
    const std::string own = (data && *data ? std::string(data) : std::string(home ? home : "") + "/.local/share") + "/omapiano/piano.sf2";
    return exists(own) ? own : "/usr/share/omapiano/piano.sf2";
}

// Everything else, from Arch's soundfont-fluid package.
inline std::string others() {
    if (const char *path = std::getenv("OMAPIANO_SOUNDFONT"))
        return path;
    return "/usr/share/soundfonts/FluidR3_GM.sf2";
}

} // namespace sounds
