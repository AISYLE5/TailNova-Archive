// SPDX-License-Identifier: BSD-3-Clause
// Test fixtures for actual LocalAPI request framing, including streamed ZIPs.
#pragma once
#include "../../../desktop/common/files.hpp"
#include <atomic>
#include <cstring>
#include <filesystem>
namespace tn::localFixture {
struct Upload {string peer,name,data;};
inline Upload upload(string_view request,const LocalProducer& produce){
    constexpr string_view prefix="PUT /localapi/v0/file-put/";
    require(request.starts_with(prefix)&&produce);
    auto end=request.find(' ',prefix.size());require(end!=request.npos);
    auto target=request.substr(prefix.size(),end-prefix.size());
    auto slash=target.find('/');require(slash!=target.npos);
    Upload file{string(target.substr(0,slash)),{},{}};
    auto name=target.substr(slash+1);
    while(!name.empty()){
        if(name.front()=='%'){
            require(name.size()>=3);file.name+=char(httpNumber(name.substr(1,2),16));name.remove_prefix(3);
        }else{file.name+=name.front();name.remove_prefix(1);}
    }
    string wire;produce([&](string_view p){wire+=p;});
    if(request.find("Transfer-Encoding: chunked\r\n")!=request.npos){
        string_view in(wire);
        for(;;){
            auto e=in.find("\r\n");require(e!=in.npos);
            auto n=httpNumber(in.substr(0,e),16);in.remove_prefix(e+2);
            require(n<=in.size()&&in.size()-n>=2&&in.substr(size_t(n),2)=="\r\n");
            file.data+=in.substr(0,size_t(n));in.remove_prefix(size_t(n)+2);
            if(!n){require(in.empty());break;}
        }
    }else{
        auto at=request.find("Content-Length: ");require(at!=request.npos);at+=16;
        auto e=request.find("\r\n",at);require(e!=request.npos&&httpNumber(request.substr(at,e-at))==wire.size());
        file.data=std::move(wire);
    }
    return file;
}
// Shared fragmented wire decoder: exercises production HTTP framing with an
// independent in-memory transport, including premature EOF.
inline void response(string_view wire,unsigned expected,const LocalSink& sink,
                     std::optional<uint64_t> length={},size_t fragment=3){
    size_t pos=0;
    readLocalResponse([&](char* data,size_t capacity){
        auto n=std::min({capacity,fragment,wire.size()-pos});
        std::memcpy(data,wire.data()+pos,n);pos+=n;return n;
    },expected,sink,length);
}
struct Inbox {
    std::atomic_bool deleted=false;
    bool shortBody=false,batch=false,lost=false;
    bool switchDuringRead=false,failRead=false,failAck=false;
    std::atomic_bool switched=false;
    unsigned reads=0,acks=0;
    void exercise(const NativeString& dir){
        ExchangeDeadline transfer{transferTimeoutMs,true};
        require(transfer.next(0,true)==10000&&transfer.next(3600001)==3900001);
        require(transfer.next(transferTimeoutMs-1)==transferTimeoutMs);
        auto name=string(248,'x')+"中.txt";
        auto conflict=utf8(numberedReceiveName(nativeString(name),999));
        require(validTaildropName(conflict)&&conflict.ends_with(" (999).txt"));
        vector<Entry> entries;
        size_t bytes=32*1024*1024-1;
        appendEntry(entries,bytes,"","x",false);
        bool rejected=false;
        try{appendEntry(entries,bytes,"","x",false);}catch(const Error&){rejected=true;}
        require(rejected&&entries.size()==1);
        entries.clear();
        bytes=0;
        for(unsigned i=0;i<100000;++i)appendEntry(entries,bytes,"a/",std::to_string(i),false);
        rejected=false;
        try{appendEntry(entries,bytes,"a/","extra",false);}catch(const Error&){rejected=true;}
        require(rejected&&entries.size()==100000&&bytes==688890);
        printf("ZIP: %zu entries, %zu path bytes, %zu bytes of entry capacity\n",
               entries.size(),bytes,entries.capacity()*sizeof(Entry));
        batch=true;
        require(!collectInbox(dir,noLocalCancel)&&reads==2&&acks==2);
        // A destination that is a regular file must stop the entire round before GET.
        const std::filesystem::path root(dir);
        bool failed=false;
        try{collectInbox((root/"B").native(),noLocalCancel);}catch(const Error&){failed=true;}
        require(failed&&reads==2&&acks==2);
        switchDuringRead=true;
        failed=false;
        try{collectInbox(dir,noLocalCancel);}catch(const Error&){failed=true;}
        require(failed&&switched&&reads==3&&acks==2&&!std::filesystem::exists(root/"B (1)"));
        switched=false;
        switchDuringRead=false;
        batch=false;
        lost=true;
        require(!collectInbox(dir,noLocalCancel)&&reads==4&&acks==3);
        // A same-name replacement after a lost DELETE response is ambiguous.
        require(!collectInbox(dir,noLocalCancel)&&reads==4&&acks==3);
        lost=false;
        batch=true;
        failRead=true;
        require(!collectInbox(dir,noLocalCancel)&&reads==6&&acks==4);
        failRead=false;
        failAck=true;
        require(!collectInbox(dir,noLocalCancel)&&reads==8&&acks==6);
        failAck=false;
        require(!collectInbox(dir,noLocalCancel)&&reads==9&&acks==7);
        batch=false;
        require(!inboxReady(Network{}));
        for(unsigned i=0;i<1000;++i)
            require(std::filesystem::create_directory(root/numberedReceiveName(TN_TEXT("occupied"),i)));
        bool exhausted=false;
        try{
            receiveFileAtomically(dir,TN_TEXT("occupied"),[](const LocalSink& sink){sink("x");},[]{});
        }catch(const ReceiveNameError&){exhausted=true;}
        require(exhausted&&!std::filesystem::exists(root/"occupied (1000)"));
        puts("ok: unusable destination, mid-read account change and exhausted conflict names");
        puts("ok: receive isolation, ambiguous acknowledgement, name, ZIP and timeout limits");
    }
    // The caller supplies platform-specific cancellable long polling only
    // after successful DELETE; all file protocol and integrity cases are shared.
    bool serve(string_view request,unsigned expected,const LocalSink& consume,
               std::optional<uint64_t> length,const std::function<void()>& wait={}){
        if((batch||lost)&&request.find("/localapi/v0/files/")!=request.npos){
            if(request.starts_with("GET /localapi/v0/files/?")){
                consume(batch?R"([{"Name":"A/invalid","Size":1},{"Name":"B","Size":1},{"Name":"C","Size":1}])":
                              R"([{"Name":"uncertain","Size":1}])");
            }else if(request.starts_with("GET ")){
                require(length==1);
                ++reads;
                if(failRead&&request.find("/files/B ")!=request.npos)throw Error{};
                consume("x");
                if(switchDuringRead)switched=true;
            }else{
                require(request.starts_with("DELETE ")&&expected==204);
                ++acks;
                if(lost||(failAck&&request.find("/files/B ")!=request.npos))throw Error{};
            }
            return true;
        }
        if(request.starts_with("GET /localapi/v0/files/?")){
            require(expected==200);
            if(!deleted){consume(R"([{"Name":"collected.txt","Size":9}])");return true;}
            require(bool(wait));wait();throw Error{};
        }
        if(request.starts_with("GET /localapi/v0/files/collected.txt ")){
            require(expected==200&&length==9&&!deleted);
            string wire="HTTP/1.0 200 OK\r\nContent-Length: 9\r\n\r\n";
            wire+=shortBody?"col":"collected";
            response(wire,expected,consume,length);return true;
        }
        if(request.starts_with("DELETE /localapi/v0/files/collected.txt ")){
            require(expected==204&&!deleted);deleted=true;return true;
        }
        return false;
    }
};

}
