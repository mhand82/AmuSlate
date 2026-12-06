#include "amuslate/h2_durable_files.h"
#include <cassert>
#include <map>
#include <iostream>
using namespace amuslate;
struct Fake: H2DurableFiles {
 std::map<std::string,std::string>& disk; int fail=0;
 explicit Fake(std::map<std::string,std::string>& d):disk(d){}
 bool mount() override{return true;}
 bool exists(const std::string& p) override{return disk.count(p);}
 bool read(const std::string& p,std::string& d,size_t l) override{if(fail==2||!exists(p)||disk.at(p).size()>l)return false;d=disk.at(p);return true;}
 bool write(const std::string& p,const std::string& d) override{disk[p]=fail==1?d.substr(0,1):d;return fail!=1;}
 bool replace(const std::string& a,const std::string& b) override{if(fail==3)return false;disk[b]=disk.at(a);disk.erase(a);return true;}
 bool remove(const std::string& p) override{disk.erase(p);return true;}
};
int main(){std::map<std::string,std::string> disk;Fake f(disk);assert(durableReplace(f,"/save","old",10));for(int i=1;i<=3;i++){f.fail=i;assert(!durableReplace(f,"/save","new",10));Fake reboot(disk);std::string s;assert(reboot.read("/save",s,10)&&s=="old");}f.fail=0;assert(durableReplace(f,"/save","new",10));Fake reboot(disk);std::string s;assert(reboot.read("/save",s,10)&&s=="new");assert(!durableReplace(f,"/save","oversize",2));std::cout<<"DURABLE_REPLACE_MODEL_PASS\n";}
