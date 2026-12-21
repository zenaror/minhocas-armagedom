// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "resources.hpp"
#include <string>

namespace artillery {
ResourcePack load_pc_resources(const std::string& root, const std::string& manifest_path);
}
