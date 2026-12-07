#include "amuslate/h2_record.h"
#include <limits>
namespace amuslate {
namespace {
void put(std::string& s,size_t p,uint64_t v,size_t n){while(n){s[p+--n]=static_cast<char>(v&255);v>>=8;}}
uint64_t get(const std::string& s,size_t p,size_t n){uint64_t v=0;while(n--)v=(v<<8)|static_cast<unsigned char>(s[p++]);return v;}
template<size_t N> bool copyId(char (&dst)[N],const std::string& s){if(s.size()>=N || s.find('\0')!=std::string::npos)return false;std::memcpy(dst,s.data(),s.size());return true;}
uint32_t recordCrc(const std::string& s){ // CRC over entire record with checksum field treated as zero
 uint32_t c=0xffffffffU;for(size_t i=0;i<s.size();++i){c^=(i>=216&&i<220)?0U:static_cast<unsigned char>(s[i]);for(int b=0;b<8;++b)c=(c>>1)^((c&1)?0xedb88320U:0U);}return ~c;
}
}
bool encodeH2Record(const Checkpoint& c,std::string& out){
 if(c.stateVersion<0||c.ackedCloudVersion<0||c.gameStateVer!=1||c.activeSeat>255||c.epochSec>UINT32_MAX)return false;
 ActiveMatchCheckpoint h{};h.containerVersion=c.containerVer;h.checkpointSchemaVersion=c.checkpointVer;h.gameStateSchemaVersion=c.gameStateVer;h.matchVersion=c.stateVersion;h.publicStateLen=c.publicJson.size();h.privateStateLen=c.privateJson.size();h.topology=static_cast<GameplayTopology>(c.topology);h.turnState=static_cast<TurnState>(c.turnState);h.lifecycle=static_cast<MatchLifecycle>(c.lifecycle);h.syncState=static_cast<SyncState>(c.syncState);
 if(!copyId(h.accountId,c.ownerAccountId)||!copyId(h.matchId,c.matchId)||!copyId(h.gameSlug,c.gameSlug)||!copyId(h.localSessionId,c.sessionId))return false;
 std::array<uint8_t,192> header{};if(!encodeCheckpointFrame(h,header))return false;
 std::string r;
 r.reserve(224 + c.publicJson.size() + c.privateJson.size());
 r.assign(reinterpret_cast<const char*>(header.data()),header.size());r.resize(224,0);r.replace(192,4,"H2E1");put(r,196,c.ackedCloudVersion,4);put(r,200,c.epochSec,8);put(r,208,c.activeSeat,2);r+=c.publicJson;r+=c.privateJson;put(r,216,recordCrc(r),4);out.swap(r);return true;
}
namespace {
Status decodeRecord(const std::string& r,Checkpoint& out,bool includePayload){
 if(r.size()<224||r.size()>24800)return Status::Corrupted;
 ActiveMatchCheckpoint h{};auto st=decodeCheckpointFrame(reinterpret_cast<const uint8_t*>(r.data()),192,h,nullptr,nullptr);
 if(st!=FrameDecodeStatus::Ok){if(st==FrameDecodeStatus::CrcMismatch)return Status::BadCrc;if(st==FrameDecodeStatus::UnsupportedContainerVersion||st==FrameDecodeStatus::UnsupportedCheckpointSchema)return Status::BadVersion;return Status::Corrupted;}
 if(r.compare(192,4,"H2E1")!=0||h.flags!=0||h.gameStateSchemaVersion!=1)return Status::BadVersion;
 if(r.size()!=224+h.publicStateLen+h.privateStateLen)return Status::Corrupted;
 if(get(r,216,4)!=recordCrc(r))return Status::BadCrc;
 if(get(r,210,6)||get(r,220,4)||get(r,208,2)>255||get(r,200,8)>UINT32_MAX||get(r,196,4)>INT32_MAX||h.matchVersion>INT32_MAX)return Status::Corrupted;
 Checkpoint c;c.ownerAccountId=h.accountId;c.matchId=h.matchId;c.gameSlug=h.gameSlug;c.sessionId=h.localSessionId;c.containerVer=h.containerVersion;c.checkpointVer=h.checkpointSchemaVersion;c.gameStateVer=h.gameStateSchemaVersion;c.stateVersion=h.matchVersion;c.ackedCloudVersion=get(r,196,4);c.epochSec=get(r,200,8);c.activeSeat=get(r,208,2);c.topology=static_cast<uint8_t>(h.topology);c.turnState=static_cast<uint8_t>(h.turnState);c.lifecycle=static_cast<uint8_t>(h.lifecycle);c.syncState=static_cast<uint8_t>(h.syncState);
 if (includePayload) {
  c.publicJson.assign(r, 224, h.publicStateLen);
  c.privateJson.assign(r, 224 + h.publicStateLen, h.privateStateLen);
 }
 out = std::move(c);
 return Status::Ok;
}
}
Status decodeH2Record(const std::string& record, Checkpoint& out) {
 return decodeRecord(record, out, true);
}

Status decodeH2RecordMetadata(const std::string& record, Checkpoint& out) {
 return decodeRecord(record, out, false);
}
}
