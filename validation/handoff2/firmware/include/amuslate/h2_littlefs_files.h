#pragma once
#include "amuslate/h2_durable_files.h"
#ifdef ARDUINO_ARCH_ESP32
#include <LittleFS.h>
#include <algorithm>
#include <array>
#include <cstring>
namespace amuslate {
class H2LittleFsFiles final: public H2DurableFiles {
public:
 bool mounted=false;
 bool mount() override {return mounted=LittleFS.begin(false, "/littlefs", 10, "littlefs");}
 bool capacity(uint64_t& total,uint64_t& used) override {if(!mounted)return false;total=LittleFS.totalBytes();used=LittleFS.usedBytes();return total>0&&used<=total;}
 bool checkpointSlots(size_t& count) override {
  return checkpointSlots(count, {});
 }
 bool checkpointSlots(size_t& count, const CheckpointExclusion& exclude) override {
  count=0;if(!mounted)return false;auto root=LittleFS.open("/");if(!root||!root.isDirectory())return false;
  for(auto f=root.openNextFile();f;f=root.openNextFile()){
   std::string p=f.name();if(!p.empty()&&p[0]!='/')p="/"+p;
   if(!f.isDirectory()&&p.compare(0,5,"/h2c_")==0){
    // Conservative: count backup-only records; ignore staging files.
    if(p.size()>4&&p.substr(p.size()-4)==".bak"){if(!exists(p.substr(0,p.size()-4)))++count;}
    else if ((p.size()<6||p.substr(p.size()-6)!=".stage") && (!exclude || !exclude(p))) ++count;
   }
   f.close();
  }root.close();return true;
 }
 bool firstWithPrefix(const std::string& prefix,std::string& path) override {
  path.clear();if(!mounted)return false;auto root=LittleFS.open("/");if(!root||!root.isDirectory())return false;
  for(auto f=root.openNextFile();f;f=root.openNextFile()){std::string p=f.name();if(!p.empty()&&p[0]!='/')p="/"+p;if(!f.isDirectory()&&p.compare(0,prefix.size(),prefix)==0){path=p;f.close();break;}f.close();}root.close();return true;
 }
 bool exists(const std::string& p) override {return LittleFS.exists(p.c_str());}
 bool read(const std::string& p,std::string& d,size_t limit) override {
  auto f=LittleFS.open(p.c_str(),"r"); if(!f||f.isDirectory()||f.size()>limit)return false;
  d.resize(f.size()); auto n=f.read(reinterpret_cast<uint8_t*>(d.data()),d.size()); f.close(); return n==d.size();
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
  auto f=LittleFS.open(p.c_str(),"w"); if(!f)return false;
  auto n=f.write(reinterpret_cast<const uint8_t*>(d.data()),d.size()); f.flush(); f.close(); return n==d.size();
 }
 bool replace(const std::string& a,const std::string& b) override {return LittleFS.rename(a.c_str(),b.c_str());}
 bool remove(const std::string& p) override {return !exists(p)||LittleFS.remove(p.c_str());}
};
}
#endif
