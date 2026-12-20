#pragma once
#include <filesystem>
#include <map>
#include <vector>
#include <string>
#include <optional>
#include <cstdint>
namespace crabe::vao {
struct Entry { std::string archive, member, mod, hash; int priority; std::vector<unsigned char> bytes; };
std::string normalize(std::string path);
std::string sha256(const std::vector<unsigned char>& bytes);
class Registry {
 std::map<std::pair<std::string,std::string>,std::vector<Entry>> entries_;
public:
 // Startup-only registration; publish immutable registry before native readers start.
 void load(const std::filesystem::path& root, const std::string& mod, int priority);
 const Entry* resolve(const std::string& archive,const std::string& member) const;
 size_t size() const { return entries_.size(); }
 size_t conflicts() const;
};
}
