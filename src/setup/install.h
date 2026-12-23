#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace prospect {

std::filesystem::path DefaultInstallFolder();
bool RuntimePresent();  // the WebView2 Runtime
// Installs for the current user only. Returns an error message, or "" on success.
std::wstring Install(std::string_view program, const std::filesystem::path& folder, bool desktop_shortcut);
int RunUninstaller(const std::wstring& command_line);

}  // namespace prospect
