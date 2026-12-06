#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <Windows.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <unistd.h>
#include <dlfcn.h>
#endif
#include "third_party_host.h"
#include "../third_party/nlohmann/json.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <stdexcept>
#include <cctype>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <climits>
#if defined(__ANDROID__)
#include <sys/un.h>
#endif
namespace BetterEndfieldNext::ThirdParty {
namespace {
using J=nlohmann::json;
constexpr size_t kLimit=1024*1024;
#ifdef _WIN32
using Socket=SOCKET;constexpr Socket kInvalid=INVALID_SOCKET;
void Close(Socket fd){closesocket(fd);}
#else
using Socket=int;constexpr Socket kInvalid=-1;
void Close(Socket fd){close(fd);}
#endif
void Require(bool condition,const char* reason){if(!condition)throw std::runtime_error(reason);}
std::string Read(const std::filesystem::path& path){std::ifstream in(path,std::ios::binary|std::ios::ate);Require(bool(in),"Module metadata cannot be opened");auto size=in.tellg();Require(size>0 && static_cast<uint64_t>(size)<=kLimit,"Module metadata exceeds limit");std::string data(static_cast<size_t>(size),'\0');in.seekg(0);Require(bool(in.read(data.data(),data.size())),"Module metadata read failed");return data;}
std::filesystem::path UtfPath(const std::string& value){return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(value.data()),value.size()));}
bool Id(const std::string& id){if(id.empty() || id.size()>96 || !std::isalnum(static_cast<unsigned char>(id[0])))return false;for(unsigned char c:id)if(!std::isalnum(c)&&c!='_'&&c!='.'&&c!='-')return false;std::string lower=id;std::transform(lower.begin(),lower.end(),lower.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});return !lower.starts_with("betterendfieldnext.")&&lower!="voice.character";}
std::filesystem::path Child(const std::filesystem::path& root,const std::string& relative){Require(!relative.empty() && relative.find('\\')==relative.npos && relative.find(':')==relative.npos && relative.find('\0')==relative.npos,"Invalid package-relative path");auto path=UtfPath(relative);Require(!path.is_absolute(),"Absolute package library path");for(const auto& part:path)Require(part!="."&&part!=".."&&!part.empty(),"Invalid package path segment");auto base=std::filesystem::weakly_canonical(root);auto candidate=std::filesystem::weakly_canonical(base/path);auto rel=candidate.lexically_relative(base);Require(!rel.empty()&&!rel.is_absolute()&&*rel.begin()!="..","Library escapes module generation");Require(std::filesystem::is_regular_file(candidate),"Native module library is missing");return candidate;}
J Parse(const std::string& data){Require(data.size()<=kLimit,"JSON exceeds limit");try{return J::parse(data);}catch(const J::parse_error&){throw std::runtime_error("Invalid module JSON");}}
bool ConstantEqual(const std::string& a,const std::string& b){size_t diff=a.size()^b.size();for(size_t i=0;i<(std::max)(a.size(),b.size());++i)diff|=(i<a.size()?a[i]:0)^(i<b.size()?b[i]:0);return diff==0;}
struct Sha256 {
    uint32_t s[8]{0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    uint64_t bits=0; uint8_t buf[64]{}; size_t n=0;
    static uint32_t R(uint32_t x,uint32_t c){return (x>>c)|(x<<(32-c));}
    void block(const uint8_t* p){
        static const uint32_t k[64]={
            0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
            0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
            0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
            0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
            0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
            0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
            0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
            0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
        uint32_t w[64];
        for(int i=0;i<16;++i) w[i]=(uint32_t)p[i*4]<<24|(uint32_t)p[i*4+1]<<16|(uint32_t)p[i*4+2]<<8|p[i*4+3];
        for(int i=16;i<64;++i){
            uint32_t s0=R(w[i-15],7)^R(w[i-15],18)^(w[i-15]>>3);
            uint32_t s1=R(w[i-2],17)^R(w[i-2],19)^(w[i-2]>>10);
            w[i]=w[i-16]+s0+w[i-7]+s1;
        }
        uint32_t a=s[0],b=s[1],c=s[2],d=s[3],e=s[4],f=s[5],g=s[6],h=s[7];
        for(int i=0;i<64;++i){
            uint32_t S1=R(e,6)^R(e,11)^R(e,25);
            uint32_t ch=(e&f)^(~e&g);
            uint32_t t1=h+S1+ch+k[i]+w[i];
            uint32_t S0=R(a,2)^R(a,13)^R(a,22);
            uint32_t maj=(a&b)^(a&c)^(b&c);
            h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+S0+maj;
        }
        s[0]+=a;s[1]+=b;s[2]+=c;s[3]+=d;s[4]+=e;s[5]+=f;s[6]+=g;s[7]+=h;
    }
    void update_raw(const void* data,size_t len){
        const auto* p=static_cast<const uint8_t*>(data);
        while(len){
            size_t take=(std::min)(len,size_t(64)-n);
            std::memcpy(buf+n,p,take); n+=take; p+=take; len-=take;
            if(n==64){block(buf); n=0;}
        }
    }
    void update(const void* data,size_t len){bits+=uint64_t(len)*8; update_raw(data,len);}
    std::string hex() const {
        Sha256 copy=*this; uint8_t one=0x80; copy.update_raw(&one,1);
        uint8_t zero=0; while(copy.n!=56) copy.update_raw(&zero,1);
        uint8_t be[8]; for(int i=0;i<8;++i) be[i]=uint8_t(bits>>((7-i)*8));
        std::memcpy(copy.buf+copy.n,be,8); copy.block(copy.buf);
        static const char* digits="0123456789abcdef";
        std::string out(64,' ');
        for(int i=0;i<8;++i) for(int b=0;b<4;++b){uint8_t v=uint8_t(copy.s[i]>>((3-b)*8)); out[i*8+b*2]=digits[v>>4]; out[i*8+b*2+1]=digits[v&15];}
        return out;
    }
};
bool Sha256SelfCheck(){
    Sha256 empty,abc; abc.update("abc",3);
    return empty.hex()=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
        && abc.hex()=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
}
std::string Sha256Bytes(const void* data,size_t len){Sha256 hash; if(len) hash.update(data,len); return hash.hex();}
std::string Sha256File(const std::filesystem::path& path){
    std::ifstream in(path,std::ios::binary); Require(bool(in),"Native module library cannot be hashed");
    Sha256 hash; char buffer[8192];
    while(in){in.read(buffer,sizeof(buffer)); auto count=in.gcount(); if(count>0) hash.update(buffer,static_cast<size_t>(count));}
    Require(!in.bad(),"Native module library cannot be hashed");
    return hash.hex();
}
// Abstract socket names can be visible to other processes. Hash the bearer token
// so the name is not itself a credential. HTTP authorization still requires the token.
#if defined(__ANDROID__)
std::string BridgeName(const std::string& token){return "be"+Sha256Bytes(token.data(),token.size());}
#endif
}
struct ThirdPartyHost::Impl {
    struct Module {
        Impl* owner=nullptr;std::string id,directory,configuration="{}",generation,status="disabled",error,librarySha;
        bool requested=false,active=false,pinned=false,restart=false;
        void* library=nullptr;const BE_ThirdPartyModuleV1* api=nullptr;
        BE_ThirdPartyHostV1 host{};
        std::vector<std::string> dependencies;
        std::mutex eventsMutex;std::deque<J> events;size_t eventBytes=0;
        std::mutex logsMutex;std::deque<std::string> logs;
    };
    std::filesystem::path indexPath;std::string platform,token;uint16_t port=0;
    Log log;std::atomic<const BE_HostApiV1*> runtime{nullptr};const BE_HookChainApiV1* hooks=nullptr;
    std::atomic_bool stopping{false};std::thread worker;Socket listener=kInvalid;
    std::map<std::string,std::unique_ptr<Module>> modules;std::vector<std::string> order,loadedOrder;
    struct Message {std::string module,request,body;};std::deque<Message> inbox;size_t inboxBytes=0;
    std::mutex updateMutex;std::string pending;
    std::filesystem::file_time_type stamp{};
    void Receipt(const J& index,bool accepted,const std::string& error={}){
        if(!index.contains("publication_id")||!index.at("publication_id").is_string())return;
        const auto publication=index.at("publication_id").get<std::string>();
        if(publication.size()!=36||!std::all_of(publication.begin(),publication.end(),[](unsigned char c){return std::isxdigit(c)||c=='-';}))return;
        J states=J::array();for(const auto& [id,m]:modules)states.push_back({{"id",id},{"status",m->status},{"restart_required",m->restart}});
        const auto data=J{{"publication_id",publication},{"accepted",accepted},{"error",error},{"modules",states}}.dump();
        const auto target=indexPath.string()+".receipt",temporary=target+".tmp";
        try{std::ofstream output(temporary,std::ios::binary|std::ios::trunc);Require(bool(output.write(data.data(),data.size()).flush()),"Cannot write module receipt");output.close();std::filesystem::rename(temporary,target);}
        catch(const std::exception& failure){if(log)log("third-party",failure.what());std::error_code ignored;std::filesystem::remove(temporary,ignored);}
    }
    void Apply(const J& index,bool initial){try{Configure(index,initial);Receipt(index,true);}catch(const std::exception& error){Receipt(index,false,error.what());throw;}}
    static void BE_CALL LogMessage(void* context,const char* message){
        auto* m=static_cast<Module*>(context);if(!m||!message)return;size_t size=0;while(size<4096&&message[size])++size;std::string text(message,size);
        {std::lock_guard lock(m->logsMutex);if(m->logs.size()>=64)m->logs.pop_front();m->logs.push_back(text);}
        if(m->owner->log)m->owner->log(m->id,text);
    }
    static const BE_HostApiV1* BE_CALL GetRuntime(void* context){auto* m=static_cast<Module*>(context);return m?m->owner->runtime.load():nullptr;}
    static void AddEvent(Module& module,J event){auto size=event.dump().size();if(size>kLimit)return;std::lock_guard lock(module.eventsMutex);while(!module.events.empty()&&(module.events.size()>=256||module.eventBytes+size>2*kLimit)){module.eventBytes-=module.events.front().dump().size();module.events.pop_front();}module.eventBytes+=size;module.events.push_back(std::move(event));}
    static BE_Result BE_CALL Reply(void* context,const char* request,BE_Result result,const char* json){try{auto* m=static_cast<Module*>(context);if(!m||!request||std::strlen(request)>128||!json)return BE_Result_InvalidArgument;AddEvent(*m,{{"kind","reply"},{"request_id",request},{"result",result},{"body",Parse(json)}});return BE_Result_Ok;}catch(...){return BE_Result_InvalidArgument;}}
    static BE_Result BE_CALL Emit(void* context,const char* json){try{auto* m=static_cast<Module*>(context);if(!m||!json)return BE_Result_InvalidArgument;AddEvent(*m,{{"kind","event"},{"body",Parse(json)}});return BE_Result_Ok;}catch(...){return BE_Result_InvalidArgument;}}
    // shutdown stops callbacks only. A loaded library stays mapped until the process exits.
    void Disable(Module& module){if(module.active){module.active=false;try{if(module.api->shutdown)module.api->shutdown();}catch(...){module.error="Module shutdown threw an exception";}if(hooks&&hooks->disable_module)hooks->disable_module(hooks->context,module.id.c_str());}module.status="disabled";}
    void Configure(const J& index,bool initial){
        Require(index.is_object()&&index.value("schema",0)==1&&index.at("modules").is_array()&&index.at("modules").size()<=128,"Invalid third-party index");
        if(!initial)Require(index.at("port")==port && index.at("token")==token,"Changing connection credentials requires restart");
        std::set<std::string> validated;
        for(const auto& record:index.at("modules")){
            const auto id=record.at("id").get<std::string>();
            Require(Id(id)&&validated.insert(id).second,"Invalid or duplicate third-party ID");
            Require(record.at("directory").is_string()&&record.at("generation").is_string()&&record.at("enabled").is_boolean()&&record.at("configuration").is_object(),"Invalid third-party module record");
        }
        std::set<std::string> present;order.clear();
        for(const auto& record:index.at("modules")){
            const auto id=record.at("id").get<std::string>();Require(Id(id)&&present.insert(id).second,"Invalid or duplicate third-party ID");
            auto& entry=modules[id];if(!entry){entry=std::make_unique<Module>();entry->owner=this;entry->id=id;}
            auto& m=*entry;order.push_back(id);
            const auto directory=record.at("directory").get<std::string>();const auto generation=record.value("generation",directory);
            const auto config=record.value("configuration",J::object());Require(config.is_object(),"Module configuration must be an object");const auto encoded=config.dump();
            const auto librarySha=record.value("library_sha256",std::string{});
            if(!librarySha.empty()) Require(librarySha.size()==64&&std::all_of(librarySha.begin(),librarySha.end(),[](unsigned char c){return std::isxdigit(c)!=0;}),"Invalid native module hash");
            const bool enabled=record.value("enabled",false);
            if(record.contains("preparation_error") && m.active){m.restart=true;m.error=record.at("preparation_error").get<std::string>()+"; previous module retained";continue;}
            if(m.pinned && (m.directory!=directory || m.generation!=generation)){m.restart=true;m.error="Installed module generation changed; restart required";m.requested=enabled;continue;}
            if(m.directory!=directory)m.directory=directory;if(m.generation!=generation)m.generation=generation;m.requested=enabled;
            m.librarySha=librarySha;
            if(record.contains("preparation_error")){m.status="failed";m.error=record.at("preparation_error").get<std::string>();}
            if(m.configuration!=encoded){m.configuration=encoded;if(m.active&&enabled&&m.api->configuration_changed){auto result=m.api->configuration_changed(encoded.c_str());if(result!=BE_Result_Ok){m.error="Configuration callback rejected update";}}}
        }
        for(auto& [id,m]:modules)if(!present.contains(id)){m->requested=false;m->restart=m->pinned;}
        std::set<std::string> stop;
        for(const auto& [id,m]:modules)if(m->active&&!m->requested)stop.insert(id);
        for(size_t pass=0;pass<modules.size();++pass)for(const auto& [id,m]:modules)if(m->active)
            for(const auto& dep:m->dependencies){const auto found=modules.find(dep);if(found==modules.end()||(!found->second->active&&!(found->second->status=="ui_only"&&found->second->requested))||stop.contains(dep))stop.insert(id);}
        for(auto it=loadedOrder.rbegin();it!=loadedOrder.rend();++it)if(stop.contains(*it)){auto& m=*modules.at(*it);Disable(m);if(m.requested){m.status="waiting_dependencies";m.error="Module dependency is inactive";}}
        for(auto& [id,m]:modules)if(!m->active&&!m->requested&&m->status!="failed")m->status="disabled";
        // Read manifests before ordering; no native code runs before dependency
        // and package identity validation. Untrusted binaries are never unloaded.
        for(const auto& id:order){auto& m=*modules.at(id);if(!m.requested||m.active||m.restart)continue;try{
            const auto manifest=Parse(Read(UtfPath(m.directory)/"module.json"));
            Require(manifest.value("format",0)==1&&manifest.value("abi",0)==1&&manifest.at("id")==id,"Module identity/ABI differs");
            m.dependencies=manifest.value("dependencies",std::vector<std::string>{});Require(m.dependencies.size()<=128,"Too many module dependencies");
            for(const auto& dependency:m.dependencies)Require(Id(dependency)&&dependency!=id,"Invalid module dependency");
            if(!manifest.at("libraries").contains(platform)){
                Require(manifest.contains("ui"),"Module has no runtime or UI for this platform");Child(UtfPath(m.directory),manifest.at("ui").get<std::string>());
                m.status="ui_only";m.error.clear();continue;
            }
            m.status="waiting_dependencies";m.error.clear();
        }catch(const std::exception& error){m.status="failed";m.error=error.what();}}
        for(size_t pass=0;pass<order.size();++pass){bool progressed=false;for(const auto& id:order){auto& m=*modules.at(id);if(!m.requested||m.active||m.restart||m.status!="waiting_dependencies")continue;
            if(!std::all_of(m.dependencies.begin(),m.dependencies.end(),[&](const auto& dep){auto it=modules.find(dep);return it!=modules.end()&&(it->second->active||(it->second->status=="ui_only"&&it->second->requested));}))continue;
            try{Load(m);progressed=true;}catch(const std::exception& error){m.status="failed";m.error=error.what();}catch(...){m.status="failed";m.error="Module native callback failed";}
        }if(!progressed)break;}
        for(const auto& id:order){auto& m=*modules.at(id);if(m.status=="waiting_dependencies")m.error="Missing, disabled, failed, or cyclic module dependency";}
    }
    void Load(Module& module){
        const auto manifest=Parse(Read(UtfPath(module.directory)/"module.json"));const auto library=Child(UtfPath(module.directory),manifest.at("libraries").at(platform).get<std::string>());
        Require(module.librarySha.size()==64,"Native module hash is missing");
        Require(ConstantEqual(Sha256File(library),module.librarySha),"Native module hash does not match");
        if(!module.library){
#ifdef _WIN32
            Require(library.extension()==L".dll","Windows module must be a DLL");module.library=LoadLibraryExW(library.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            Require(module.library,"Native module library failed to load");auto entry=reinterpret_cast<BE_GetThirdPartyModuleV1Fn>(GetProcAddress(static_cast<HMODULE>(module.library),BETTER_ENDFIELD_THIRD_PARTY_ENTRY_V1));
#else
            Require(library.extension()==".so","Android module must be a shared library");module.library=dlopen(library.c_str(),RTLD_NOW|RTLD_LOCAL);Require(module.library,"Native module library failed to load");auto entry=reinterpret_cast<BE_GetThirdPartyModuleV1Fn>(dlsym(module.library,BETTER_ENDFIELD_THIRD_PARTY_ENTRY_V1));
#endif
            module.pinned=true;Require(entry,"Third-party module entry point is missing");const auto candidate=entry();
            Require(candidate && candidate->struct_size>=sizeof(BE_ThirdPartyModuleV1)&&candidate->version==1&&candidate->id&&module.id==candidate->id&&candidate->initialize&&candidate->on_message,"Third-party module ABI differs");module.api=candidate;
            module.host={sizeof(BE_ThirdPartyHostV1),1,&module,module.id.c_str(),platform.c_str(),module.directory.c_str(),runtime.load(),hooks,LogMessage,Reply,Emit,GetRuntime};
        }
        Require(module.api,"Rejected module library requires restart");
        BE_Result result=BE_Result_Failed;try{result=module.api->initialize(&module.host,module.configuration.c_str());}catch(...){
            try{if(module.api->shutdown)module.api->shutdown();}catch(...){}if(hooks&&hooks->disable_module)hooks->disable_module(hooks->context,module.id.c_str());throw;
        }
        if(result!=BE_Result_Ok){try{if(module.api->shutdown)module.api->shutdown();}catch(...){}if(hooks&&hooks->disable_module)hooks->disable_module(hooks->context,module.id.c_str());}
        Require(result==BE_Result_Ok,"Third-party initialization rejected");module.active=true;module.status="ready";module.error.clear();std::erase(loadedOrder,module.id);loadedOrder.push_back(module.id);LogMessage(&module,"Third-party module started (worker callbacks)");
    }
    J Handle(const std::string& method,const std::string& path,const std::string& body){
        if(method=="GET"&&path=="/status"){J result={{"connected",true},{"protocol",1},{"callback_thread","worker"},{"modules",J::array()}};for(const auto& [id,m]:modules){J logs=J::array();{std::lock_guard lock(m->logsMutex);for(const auto& line:m->logs)logs.push_back(line);}result["modules"].push_back({{"id",id},{"status",m->status},{"error",m->error},{"enabled",m->active},{"requested_enabled",m->requested},{"restart_required",m->restart},{"logs",logs}});}return result;}
        Require(method=="POST","Unsupported request method");const auto request=Parse(body);const auto id=request.at("module_id").get<std::string>();auto found=modules.find(id);Require(found!=modules.end(),"Unknown module ID");auto& m=*found->second;
        if(path=="/poll"){J messages=J::array();std::lock_guard lock(m.eventsMutex);while(!m.events.empty()){messages.push_back(std::move(m.events.front()));m.events.pop_front();}m.eventBytes=0;return {{"messages",messages}};}
        if(path=="/send"){Require(m.active,"Module is not active");const auto requestId=request.at("request_id").get<std::string>();Require(!requestId.empty()&&requestId.size()<=128&&requestId.find('\0')==requestId.npos,"Invalid request ID");const auto payload=request.at("body").dump();Require(inbox.size()<256&&inboxBytes+payload.size()<=4*kLimit,"Module message queue is full");inboxBytes+=payload.size();inbox.push_back({id,requestId,payload});return {{"accepted",true},{"result",BE_Result_Ok}};}
        if(path=="/configure"){const auto config=request.at("configuration");Require(config.is_object(),"Configuration must be an object");const auto encoded=config.dump();m.configuration=encoded;BE_Result result=BE_Result_Ok;if(m.active&&m.api->configuration_changed)result=m.api->configuration_changed(encoded.c_str());return {{"accepted",result==BE_Result_Ok},{"result",result}};}
        throw std::runtime_error("Unknown endpoint");
    }
    void Client(Socket fd){
#ifdef _WIN32
        DWORD timeout=2000;setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout));setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout));
#else
        timeval timeout{2,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
#endif
        int code=200;J response;try{
            std::string data;char buffer[4096];size_t boundary=std::string::npos;
            while((boundary=data.find("\r\n\r\n"))==std::string::npos){const auto count=recv(fd,buffer,sizeof(buffer),0);Require(count>0,"Incomplete HTTP headers");data.append(buffer,count);Require(data.size()<=16384,"HTTP headers exceed limit");}
            const auto first=data.find("\r\n");const auto space=data.find(' '),second=data.find(' ',space+1);Require(first!=data.npos&&space<first&&second<first,"Malformed HTTP request");auto method=data.substr(0,space),path=data.substr(space+1,second-space-1);
            std::map<std::string,std::string> headers;size_t start=first+2;while(start<boundary){auto end=data.find("\r\n",start),colon=data.find(':',start);Require(colon<end,"Malformed HTTP header");auto key=data.substr(start,colon-start);std::transform(key.begin(),key.end(),key.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});auto value=data.substr(colon+1,end-colon-1);while(!value.empty()&&value.front()==' ')value.erase(value.begin());Require(headers.emplace(key,value).second,"Duplicate HTTP header");start=end+2;}
            if(!ConstantEqual(headers["authorization"],"Bearer "+token)){code=401;response={{"error","Unauthorized"}};}
            else{Require(!headers.contains("transfer-encoding"),"Chunked requests unsupported");size_t length=0;if(headers.contains("content-length")){const auto& value=headers.at("content-length");Require(!value.empty()&&std::all_of(value.begin(),value.end(),[](unsigned char c){return std::isdigit(c);}),"Invalid content length");length=std::stoull(value);}Require(length<=kLimit,"Request body exceeds limit");const auto offset=boundary+4;while(data.size()-offset<length){const auto count=recv(fd,buffer,sizeof(buffer),0);Require(count>0,"Incomplete request body");data.append(buffer,count);Require(data.size()-offset<=kLimit,"Request body exceeds limit");}response=Handle(method,path,data.substr(offset,length));}
        }catch(const std::exception& error){code=400;response={{"error",error.what()}};}catch(...){code=500;response={{"error","Module callback failed"}};}
        const auto body=response.dump();const auto output="HTTP/1.1 "+std::to_string(code)+" "+(code==200?"OK":"Error")+"\r\nContent-Type: application/json; charset=utf-8\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: "+std::to_string(body.size())+"\r\n\r\n"+body;size_t sent=0;int flags=0;
#if defined(MSG_NOSIGNAL)
        flags=MSG_NOSIGNAL;
#endif
        while(sent<output.size()){const auto count=send(fd,output.data()+sent,static_cast<int>(std::min<size_t>(output.size()-sent,INT_MAX)),flags);if(count<=0)break;sent+=count;}
    }
    void Loop(J initial){try{Apply(initial,true);}catch(const std::exception& error){if(log)log("third-party",error.what());}
        auto next=std::chrono::steady_clock::now();while(!stopping.load()){
            std::string update;{std::lock_guard lock(updateMutex);update.swap(pending);}if(!update.empty())try{Apply(Parse(update),false);}catch(const std::exception& error){if(log)log("third-party",error.what());}
            if(std::chrono::steady_clock::now()>=next){next=std::chrono::steady_clock::now()+std::chrono::seconds(1);try{auto current=std::filesystem::last_write_time(indexPath);if(current!=stamp){stamp=current;Apply(Parse(Read(indexPath)),false);}}catch(const std::exception& error){if(log)log("third-party",error.what());}}
            while(!inbox.empty()&&!stopping.load()){
                auto message=std::move(inbox.front());inbox.pop_front();inboxBytes-=message.body.size();auto found=modules.find(message.module);
                if(found==modules.end())continue;auto& module=*found->second;BE_Result result=BE_Result_NotReady;
                try{if(module.active)result=module.api->on_message(message.request.c_str(),message.body.c_str());}catch(...){result=BE_Result_Failed;}
                if(result!=BE_Result_Ok)Reply(&module,message.request.c_str(),result,"{\"error\":\"Module message was rejected\"}");
            }
            fd_set set;FD_ZERO(&set);FD_SET(listener,&set);timeval timeout{0,200000};if(select(static_cast<int>(listener+1),&set,nullptr,nullptr,&timeout)>0){auto client=accept(listener,nullptr,nullptr);if(client!=kInvalid){Client(client);Close(client);}}
        }
        for(auto it=loadedOrder.rbegin();it!=loadedOrder.rend();++it)Disable(*modules.at(*it));for(auto& [id,m]:modules)Disable(*m);
    }
};
ThirdPartyHost::ThirdPartyHost():impl_(std::make_unique<Impl>()){}
ThirdPartyHost::~ThirdPartyHost(){Stop();}
bool ThirdPartyHost::Start(const std::filesystem::path& index,const std::string& platform,Log log,const BE_HostApiV1* runtime,const BE_HookChainApiV1* hooks){
    auto& s=*impl_;if(s.worker.joinable())return false;s.indexPath=index;s.platform=platform;s.log=std::move(log);s.runtime=runtime;s.hooks=hooks;
    if(!std::filesystem::is_regular_file(index))return false;try{auto initial=Parse(Read(index));Require(initial.value("schema",0)==1,"Unknown runtime index schema");const auto port=initial.at("port").get<uint32_t>();Require(port>=1024&&port<=65535,"Invalid localhost port");s.port=static_cast<uint16_t>(port);s.token=initial.at("token").get<std::string>();Require(s.token.size()>=32&&s.token.size()<=128&&std::all_of(s.token.begin(),s.token.end(),[](unsigned char c){return std::isalnum(c)||c=='_'||c=='-';}),"Invalid localhost credential");Require(Sha256SelfCheck(),"SHA-256 self-check failed");
#if defined(__ANDROID__)
        // The settings app and the game have different UIDs, so a mode 0600 socket in
        // either private directory is unreachable to the other. An abstract name derived
        // from the token avoids TCP cleartext and the bind-after-release port race.
        const auto name=BridgeName(s.token);Require(name.size()+1<sizeof(sockaddr_un::sun_path),"Module bridge name is too long");
        s.listener=socket(AF_UNIX,SOCK_STREAM,0);Require(s.listener!=kInvalid,"Socket creation failed");
        sockaddr_un address{};address.sun_family=AF_UNIX;address.sun_path[0]='\0';std::memcpy(address.sun_path+1,name.data(),name.size());
        const socklen_t length=static_cast<socklen_t>(offsetof(sockaddr_un,sun_path)+1+name.size());
        Require(bind(s.listener,reinterpret_cast<sockaddr*>(&address),length)==0&&listen(s.listener,8)==0,"Module bridge socket unavailable");
#else
#ifdef _WIN32
        WSADATA ws{};Require(WSAStartup(MAKEWORD(2,2),&ws)==0,"Socket initialization failed");
#endif
        s.listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);Require(s.listener!=kInvalid,"Socket creation failed");
#if !defined(_WIN32)
        int reuse=1;setsockopt(s.listener,SOL_SOCKET,SO_REUSEADDR,&reuse,sizeof(reuse));
#endif
        sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);address.sin_port=htons(s.port);Require(bind(s.listener,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0&&listen(s.listener,8)==0,"Localhost module port unavailable");
#endif
        s.stamp=std::filesystem::last_write_time(index);s.stopping=false;s.worker=std::thread([&s,initial=std::move(initial)]{s.Loop(initial);});return true;
    }catch(const std::exception& error){if(s.listener!=kInvalid){Close(s.listener);s.listener=kInvalid;}if(s.log)s.log("third-party",error.what());return false;}
}
bool ThirdPartyHost::UpdateIndex(const std::string& json){if(json.size()>kLimit||!impl_->worker.joinable())return false;try{Parse(json);}catch(...){return false;}std::lock_guard lock(impl_->updateMutex);impl_->pending=json;return true;}
void ThirdPartyHost::SetRuntime(const BE_HostApiV1* runtime){impl_->runtime.store(runtime);}
void ThirdPartyHost::Stop(){auto& s=*impl_;s.stopping=true;if(s.worker.joinable())s.worker.join();if(s.listener!=kInvalid){Close(s.listener);s.listener=kInvalid;}}
}
