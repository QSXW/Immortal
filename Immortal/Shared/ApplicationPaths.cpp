#include "ApplicationPaths.h"

#include <cerrno>
#include <cstdlib>
#include <vector>

#ifdef _WIN32
#include <ShlObj.h>
#else
#include <pwd.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace Immortal::ApplicationPaths
{
namespace
{

std::filesystem::path GetExecutablePath()
{
#ifdef _WIN32
    std::vector<wchar_t> buffer(256);
    while (buffer.size() <= 32768)
    {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), DWORD(buffer.size()));
        if (!length)
        {
            return {};
        }
        if (length < buffer.size())
        {
            return std::filesystem::path{ std::wstring{ buffer.data(), length } };
        }
        buffer.resize(buffer.size() * 2);
    }
#elif defined(__APPLE__)
    uint32_t size = 1024;
    std::vector<char> buffer(size);
    if (_NSGetExecutablePath(buffer.data(), &size) != 0)
    {
        buffer.resize(size);
        if (_NSGetExecutablePath(buffer.data(), &size) != 0)
        {
            return {};
        }
    }
    return std::filesystem::path{ buffer.data() };
#else
    std::vector<char> buffer(256);
    while (buffer.size() <= 1024 * 1024)
    {
        const ssize_t length = readlink("/proc/self/exe", buffer.data(), buffer.size());
        if (length < 0)
        {
            return {};
        }
        if (size_t(length) < buffer.size())
        {
            return std::filesystem::path{ std::string{ buffer.data(), size_t(length) } };
        }
        buffer.resize(buffer.size() * 2);
    }
#endif
    return {};
}

#ifndef _WIN32
std::filesystem::path GetAbsoluteEnvironmentPath(const char *name)
{
    const char *value = std::getenv(name);
    if (value && *value)
    {
        std::filesystem::path path{ value };
        if (path.is_absolute())
        {
            return path;
        }
    }
    return {};
}

std::filesystem::path GetUserHomeDirectory()
{
    auto directory = GetAbsoluteEnvironmentPath("HOME");
    if (!directory.empty())
    {
        return directory;
    }

    std::vector<char> buffer(16384);
    while (buffer.size() <= 1024 * 1024)
    {
        passwd entry{};
        passwd *result = nullptr;
        const int status = getpwuid_r(getuid(), &entry, buffer.data(), buffer.size(), &result);
        if (status == ERANGE)
        {
            buffer.resize(buffer.size() * 2);
            continue;
        }
        if (status == 0 && result && entry.pw_dir)
        {
            directory = std::filesystem::path{ entry.pw_dir };
            if (directory.is_absolute())
            {
                return directory;
            }
        }
        break;
    }
    return {};
}
#endif

std::filesystem::path GetUserCacheDirectory()
{
#ifdef _WIN32
    if (const wchar_t *overridePath = _wgetenv(L"IMMORTAL_CACHE_HOME"); overridePath && *overridePath)
    {
        const std::filesystem::path root{overridePath};
        if (root.is_absolute()) return root;
    }
    PWSTR value = nullptr;
    const HRESULT status = SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &value);
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owned{ value, &CoTaskMemFree };
    if (SUCCEEDED(status) && value)
    {
        std::filesystem::path directory{ value };
        if (directory.is_absolute())
        {
            return directory;
        }
    }
    return {};
#else
#ifndef __APPLE__
    auto directory = GetAbsoluteEnvironmentPath("XDG_CACHE_HOME");
    if (!directory.empty())
    {
        return directory;
    }
#endif
    const auto userHome = GetUserHomeDirectory();
    if (userHome.empty())
    {
        return {};
    }
#ifdef __APPLE__
    return userHome / "Library" / "Caches";
#else
    return userHome / ".cache";
#endif
#endif
}

std::string MakeApplicationDirectoryName(std::string_view applicationName)
{
    std::string name{ applicationName };
    for (char &c : name)
    {
        if (static_cast<unsigned char>(c) < 32 || std::string_view{ "<>:\"/\\|?*" }.find(c) != std::string_view::npos)
        {
            c = '_';
        }
    }
    while (!name.empty() && (name.back() == '.' || name.back() == ' '))
    {
        name.pop_back();
    }
    if (name.empty())
    {
        return "ImmortalGraphics";
    }
#ifdef _WIN32
    std::string stem = name.substr(0, name.find('.'));
    for (char &c : stem)
    {
        if (c >= 'a' && c <= 'z')
        {
            c -= 'a' - 'A';
        }
    }
    if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" ||
        (stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) && stem[3] >= '1' && stem[3] <= '9'))
    {
        name.insert(name.begin(), '_');
    }
#endif
    return name;
}

}

std::string GetExecutableName()
{
    const auto name = GetExecutablePath().stem().u8string();
    return name.empty() ? "ImmortalGraphics" :
        std::string{ reinterpret_cast<const char *>(name.data()), name.size() };
}

std::filesystem::path GetCacheDirectory(std::string_view applicationName)
{
    try
    {
        const auto directory = GetUserCacheDirectory();
        if (directory.empty())
        {
            return {};
        }
        const std::string name = MakeApplicationDirectoryName(applicationName.empty() ? GetExecutableName() : applicationName);
        const std::u8string_view utf8Name{ reinterpret_cast<const char8_t *>(name.data()), name.size() };
        return directory / std::filesystem::path{ utf8Name };
    }
    catch (const std::filesystem::filesystem_error &)
    {
        return {};
    }
}

}
