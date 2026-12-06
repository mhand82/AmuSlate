#define AMUSLATE_H2_TEST
#include "../src/core/h2_storage.cpp"
#include <cassert>
#include <iostream>
using namespace amuslate;
int main(){Checkpoint c,d;c.ownerAccountId="12345678-1234-1234-1234-123456789abc";c.matchId="abcdef01-1234-1234-1234-123456789abc";c.gameSlug="game";c.sessionId="session";c.publicJson="{}";c.privateJson="{\"x\":1}";c.activeSeat=2;c.ackedCloudVersion=3;c.stateVersion=4;c.epochSec=123456;std::string r;assert(encodeH2Record(c,r));assert(decodeH2Record(r,d)==Status::Ok);assert(d.ownerAccountId==c.ownerAccountId);assert(d.matchId==c.matchId);std::cout<<"UUID_ACCOUNT_AND_MATCH_PASS\n";
ActiveMatchCheckpoint h;assert(decodeCheckpointFrame(reinterpret_cast<const uint8_t*>(r.data()),192,h,c.ownerAccountId.c_str(),c.matchId.c_str())==FrameDecodeStatus::Ok);std::array<uint8_t,192> header;assert(encodeCheckpointFrame(h,header));assert(std::memcmp(header.data(),r.data(),192)==0);std::cout<<"SHARED_HEADER_BIDIRECTIONAL_PASS\n";
assert(d.publicJson==c.publicJson&&d.privateJson==c.privateJson&&d.activeSeat==2&&d.ackedCloudVersion==3&&d.epochSec==123456&&d.stateVersion==4);std::cout<<"PAYLOAD_METADATA_PASS\n";
auto bad=r;bad[30]^=1;assert(decodeH2Record(bad,d)==Status::BadCrc);bad=r;bad.back()^=1;assert(decodeH2Record(bad,d)==Status::BadCrc);bad=r;bad[200]^=1;assert(decodeH2Record(bad,d)==Status::BadCrc);std::cout<<"HEADER_PAYLOAD_EXTENSION_CRC_PASS\n";
auto invalid=c;invalid.containerVer=99;assert(!encodeH2Record(invalid,bad));invalid=c;invalid.topology=255;assert(!encodeH2Record(invalid,bad));assert(decodeH2Record(r.substr(0,r.size()-1),d)==Status::Corrupted);std::cout<<"VERSION_ENUM_TRUNCATION_PASS\n";
c.publicJson.assign(16384,'x');c.privateJson.assign(8192,'y');assert(encodeH2Record(c,r)&&r.size()==24800&&decodeH2Record(r,d)==Status::Ok&&d.publicJson==c.publicJson&&d.privateJson==c.privateJson);std::cout<<"MAX_RECORD_PASS\n";
H2StorageRepo repo;assert(repo.mount()==Status::Ok);assert(repo.saveCheckpoint(c.ownerAccountId,c)==Status::Ok);assert(repo.loadCheckpoint("other",c.matchId,d,nullptr)==Status::NotFound);assert(repo.saveCheckpoint("other",c)==Status::AccountMismatch);std::cout<<"CROSS_ACCOUNT_PASS\n";
}
