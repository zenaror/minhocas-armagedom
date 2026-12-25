// SPDX-License-Identifier: MPL-2.0
#include "resources_pc.hpp"

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <map>
#include <system_error>
#include <fstream>
#include <stdexcept>

namespace artillery {

namespace {
// The schemes the game installs are named "{{02}} Intermediate.wsc"; the number is their order on its list. Player
// schemes have no number and follow. Unreadable files are left out.
std::vector<NamedScheme> load_schemes(const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    std::map<std::pair<std::string, std::string>, Scheme> found;
    std::error_code ignored;
    for (fs::directory_iterator it(root / "User" / "Schemes", ignored), end; !ignored && it != end; it.increment(ignored)) {
        std::string extension = it->path().extension().string();
        for (char& c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (extension != ".wsc" || !it->is_regular_file(ignored) || it->file_size(ignored) > 4096) continue;
        std::ifstream file(it->path(), std::ios::binary);
        const std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        const auto scheme = parse_scheme(data);
        if (!scheme) continue;
        std::string name = it->path().stem().string(), order = "~";
        const auto close = name.rfind("} ");
        if (!name.empty() && name.front() == '{' && close != std::string::npos) {
            order.clear();
            for (const char c : name.substr(0, close))
                if (c >= '0' && c <= '9') order += c;
            name = name.substr(close + 2);
        }
        found.emplace(std::make_pair(order, name), *scheme);
    }
    std::vector<NamedScheme> schemes;
    for (const auto& [key, scheme] : found)
        if (schemes.empty() || schemes.back().name != key.second) schemes.push_back({key.second, scheme});
    return schemes;
}
}

ResourcePack load_pc_resources(const std::string& root, const std::string& manifest_path) {
    namespace fs = std::filesystem;
    const auto directory = fs::canonical(root);
    if (!fs::is_directory(directory)) throw std::runtime_error("resource root is not a directory");
    std::ifstream manifest_file(manifest_path);
    if (!manifest_file) throw std::runtime_error("cannot open resource manifest");
    const auto manifest = read_resource_manifest(manifest_file);
    ResourcePack pack = load_resources(manifest, [&directory](const std::string& relative) {
        const auto candidate = fs::canonical(directory / fs::path(relative));
        if (std::mismatch(directory.begin(), directory.end(), candidate.begin(), candidate.end()).first != directory.end() ||
            !fs::is_regular_file(candidate))
            throw std::runtime_error("resource resolves outside the root or is not a regular file");
        return std::make_unique<std::ifstream>(candidate, std::ios::binary);
    });
    pack.schemes = load_schemes(directory);
    std::ifstream team_file(directory / "User" / "Teams" / "WG.WGT", std::ios::binary);
    if (team_file) {
        std::vector<std::uint8_t> data(65536);
        team_file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
        data.resize(static_cast<std::size_t>(team_file.gcount()));
        pack.teams = parse_teams(data);
    }
    return pack;
}

}
