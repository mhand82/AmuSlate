#pragma once
#include <string>
#include <cstdint>
#include <array>
#include <cstring>
#include <algorithm>
#include <functional>
namespace amuslate {
// Backend must provide atomic same-filesystem replacement and durable closed writes.
class H2DurableFiles {
public:
 virtual ~H2DurableFiles()=default;
 virtual bool capacity(uint64_t& total,uint64_t& used){total=used=0;return false;}
 virtual bool mount()=0;
 // Count primary/backup checkpoint identities without allocating a directory index.
 virtual bool checkpointSlots(size_t& count){count=0;return false;}
 using CheckpointExclusion = std::function<bool(const std::string&)>;
 virtual bool checkpointSlots(size_t& count, const CheckpointExclusion&) {
  return checkpointSlots(count);
 }
 // Return one matching file; empty result means enumeration complete.
 virtual bool firstWithPrefix(const std::string&,std::string& path){path.clear();return false;}
 virtual bool exists(const std::string& path)=0;
 virtual bool read(const std::string& path,std::string& data,size_t limit)=0;
 virtual bool verify(const std::string& path,const std::string& expected,size_t limit){std::string actual;return read(path,actual,limit)&&actual==expected;}
 virtual bool write(const std::string& path,const std::string& data)=0;
 virtual bool replace(const std::string& from,const std::string& to)=0;
 virtual bool remove(const std::string& path)=0;
};
// Single-writer primitive: old or new complete record, never a partial destination.
inline bool durableReplace(H2DurableFiles& fs,const std::string& path,const std::string& data,size_t limit){
 if(data.size()>limit) return false;
 const auto temp=path+".stage";
 if(!fs.write(temp,data)) return false;
 if(!fs.verify(temp,data,limit)) return false;
 return fs.replace(temp,path);
}
}
