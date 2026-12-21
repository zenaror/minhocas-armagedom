// SPDX-License-Identifier: MPL-2.0
#include "resources_pc.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace artillery {

ResourcePack load_pc_resources(const std::string& root, const std::string& manifest_path) {
    namespace fs = std::filesystem;
    const auto directory = fs::canonical(root);
    if (!fs::is_directory(directory)) throw std::runtime_error("resource root is not a directory");
    std::ifstream manifest_file(manifest_path);
    if (!manifest_file) throw std::runtime_error("cannot open resource manifest");
    const auto manifest = read_resource_manifest(manifest_file);
    return load_resources(manifest, [&directory](const std::string& relative) {
        const auto candidate = fs::canonical(directory / fs::path(relative));
        if (std::mismatch(directory.begin(), directory.end(), candidate.begin(), candidate.end()).first != directory.end() ||
            !fs::is_regular_file(candidate))
            throw std::runtime_error("resource resolves outside the root or is not a regular file");
        return std::make_unique<std::ifstream>(candidate, std::ios::binary);
    });
}

}
