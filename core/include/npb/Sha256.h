#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace npb
{
std::string sha256Hex(const std::vector<unsigned char>& data);
std::string sha256Hex(const std::string& data);
std::string sha256File(const std::string& path); // throws on I/O error
} // namespace npb
