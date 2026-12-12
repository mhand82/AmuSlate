#pragma once
#include "amuslate/h2_durable_files.h"
#include "amuslate/h2_types.h"
#ifdef ARDUINO_ARCH_ESP32
#include <LittleFS.h>
#include <sys/stat.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
namespace amuslate {
class H2LittleFsFiles final: public H2DurableFiles {
 static constexpr const char* mountPath = "/littlefs";
 // These internal files have one writer, and every mutation passes through
 // this backend. Unknown entries are resolved with stat on the next lookup.
 enum class Presence : uint8_t { Unknown, Missing, Present };
 std::array<Presence, kMaxOutboxEntries + 3> presence_{};

 static size_t cachedIndex(const std::string& path) {
  if (path == "/h2txn") return kMaxOutboxEntries;
  if (path == "/h2ack") return kMaxOutboxEntries + 1;
  if (path == "/h2cleanup") return kMaxOutboxEntries + 2;
  constexpr size_t uncached = kMaxOutboxEntries + 3;
  if (path.size() < 6 || path.size() > 7 || path.compare(0, 5, "/h2o_")) return uncached;
  if (path[5] < '0' || path[5] > '9') return uncached;
  size_t index = path[5] - '0';
  if (path.size() == 7) {
   if (!index || path[6] < '0' || path[6] > '9') return uncached;
   index = index * 10 + path[6] - '0';
  }
  return index < kMaxOutboxEntries ? index : uncached;
 }

 void invalidatePresence(const std::string& path) {
  const auto index = cachedIndex(path);
  if (index < presence_.size()) presence_[index] = Presence::Unknown;
 }
public:
 bool mounted=false;
 bool mount() override {
  presence_.fill(Presence::Unknown);
  return mounted = LittleFS.begin(false, mountPath, 10, "spiffs");
 }
 bool capacity(uint64_t& total,uint64_t& used) override {if(!mounted)return false;total=LittleFS.totalBytes();used=LittleFS.usedBytes();return total>0&&used<=total;}
 bool checkpointSlots(size_t& count) override {
  return checkpointSlots(count, {});
 }
 bool checkpointSlots(size_t& count, const CheckpointExclusion& exclude) override {
  count=0;if(!mounted)return false;auto root=LittleFS.open("/");if(!root||!root.isDirectory())return false;
  bool directory = false;
  for (String name = root.getNextFileName(&directory); !name.isEmpty();
       name = root.getNextFileName(&directory)) {
   if (directory) continue;
   std::string path = name.c_str();
   if (!path.empty() && path.front() != '/') path.insert(path.begin(), '/');
   if (path.compare(0, 5, "/h2c_") != 0) continue;
   if (path.size() > 4 && path.compare(path.size() - 4, 4, ".bak") == 0) {
    // A backup occupies a slot if its primary is missing.
    if (!exists(path.substr(0, path.size() - 4))) ++count;
   } else if ((path.size() < 6 || path.compare(path.size() - 6, 6, ".stage") != 0) &&
              (!exclude || !exclude(path))) {
    ++count;
   }
  }
  root.close();
  return true;
 }
 bool firstWithPrefix(const std::string& prefix,std::string& path) override {
  path.clear();if(!mounted)return false;auto root=LittleFS.open("/");if(!root||!root.isDirectory())return false;
  for(auto f=root.openNextFile();f;f=root.openNextFile()){std::string p=f.name();if(!p.empty()&&p[0]!='/')p="/"+p;if(!f.isDirectory()&&p.compare(0,prefix.size(),prefix)==0){path=p;f.close();break;}f.close();}root.close();return true;
 }
 bool exists(const std::string& path) override {
  if (!mounted || path.empty() || path.front() != '/') return false;
  const auto index = cachedIndex(path);
  if (index < presence_.size() && presence_[index] != Presence::Unknown)
   return presence_[index] == Presence::Present;
  struct stat info {};
  const bool found = stat((mountPath + path).c_str(), &info) == 0;
  if (index < presence_.size() && (found || errno == ENOENT))
   presence_[index] = found ? Presence::Present : Presence::Missing;
  return found;
 }
 bool read(const std::string& path, std::string& data, size_t limit) override {
  if (!mounted || path.empty() || path.front() != '/') return false;
  // Open once and obtain the length from the handle. Arduino File::open
  // stats the path before opening it, which repeats the LittleFS lookup.
  auto* file = std::fopen((mountPath + path).c_str(), "rb");
  if (!file) return false;
  struct stat info {};
  if (fstat(fileno(file), &info) != 0 || !S_ISREG(info.st_mode) ||
      info.st_size < 0 || static_cast<uint64_t>(info.st_size) > limit) {
   std::fclose(file);
   return false;
  }
  data.resize(static_cast<size_t>(info.st_size));
  const auto count = std::fread(data.data(), 1, data.size(), file);
  std::fclose(file);
  return count == data.size();
 }
 bool verify(const std::string& p,const std::string& expected,size_t limit) override {
  if(!mounted||expected.size()>limit)return false;
  auto f=LittleFS.open(p.c_str(),"r");
  if(!f||f.isDirectory()||f.size()!=expected.size())return false;
  std::array<uint8_t,512> chunk{};
  for(size_t offset=0;offset<expected.size();){
   const size_t n=std::min(chunk.size(),expected.size()-offset);
   if(f.read(chunk.data(),n)!=n||std::memcmp(chunk.data(),expected.data()+offset,n)!=0){f.close();return false;}
   offset+=n;
  }
  f.close();return true;
 }
 bool write(const std::string& p,const std::string& d) override {
  invalidatePresence(p);
  auto f=LittleFS.open(p.c_str(),"w"); if(!f)return false;
  auto n=f.write(reinterpret_cast<const uint8_t*>(d.data()),d.size()); f.flush(); f.close(); return n==d.size();
 }
 bool replace(const std::string& a, const std::string& b) override {
  invalidatePresence(a);
  invalidatePresence(b);
  return LittleFS.rename(a.c_str(), b.c_str());
 }
 bool remove(const std::string& p) override {
  if (!exists(p)) return true;
  invalidatePresence(p);
  return LittleFS.remove(p.c_str());
 }
};
}
#endif
