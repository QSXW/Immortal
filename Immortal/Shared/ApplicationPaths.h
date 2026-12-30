#pragma once

#include "Core.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace Immortal::ApplicationPaths
{

// Returns the executable's filename without its extension, encoded as UTF-8.
IMMORTAL_API std::string GetExecutableName();

// Application names are UTF-8 and are restricted to one directory component.
// An empty result disables disk caching; never fall back to the working directory.
IMMORTAL_API std::filesystem::path GetCacheDirectory(std::string_view applicationName);

}
