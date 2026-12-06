#include "amuslate/h2_checkpoint_files.h"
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
int main(){std::map<std::string,std::string> disk; Fake f(disk); H2CheckpointFiles store(f); Checkpoint a; a.ownerAccountId="alice";a.matchId="match";a.publicJson="old";assert(store.save("alice",a)==Status::Ok);auto b=a;b.ownerAccountId="bob";assert(store.save("bob",b)==Status::Ok);a.publicJson="new";for(int i=1;i<=3;i++){f.fail=i;assert(store.save("alice",a)==Status::IoFail);Fake reboot(disk);H2CheckpointFiles r(reboot);Checkpoint got;assert(r.load("alice","match",got)==Status::Ok&&got.publicJson=="old");}f.fail=0;assert(store.save("alice",a)==Status::Ok);Fake reboot(disk);H2CheckpointFiles r(reboot);Checkpoint got;assert(r.load("alice","match",got)==Status::Ok&&got.publicJson=="new");assert(r.load("bob","match",got)==Status::Ok&&got.publicJson=="old");assert(r.save("bob",a)==Status::AccountMismatch);disk["/h2c_5_alice_match"].back()^=1;bool backup=false;assert(r.load("alice","match",got,&backup)==Status::Ok&&backup&&got.publicJson=="old");assert(r.load("alice","../bad",got)==Status::BadArg);std::cout<<"H2_DURABLE_CHECKPOINT_PASS\n";}
