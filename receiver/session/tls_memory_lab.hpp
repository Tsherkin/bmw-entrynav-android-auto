// SPDX-License-Identifier: GPL-3.0-or-later
// TEST ONLY: bounded in-memory transport and TLS peer; never opens a socket.
// Receiver uses the actual AASDK Cryptor with explicit local test credentials.
#pragma once
#include <algorithm>
#include <deque>
#include <stdexcept>
#include <openssl/ssl.h>
#include <openssl/pem.h>
#include <f1x/aasdk/Messenger/Cryptor.hpp>
#include <f1x/aasdk/Transport/SSLWrapper.hpp>
#include <f1x/aasdk/Transport/ITransport.hpp>

namespace entrynav_lab {
namespace aa=f1x::aasdk;
using Data=aa::common::Data;
inline void require(bool value,const char* reason) {if(!value)throw std::runtime_error(reason);}

class VerifiedLabSSL final:public aa::transport::SSLWrapper {
public:
    VerifiedLabSSL(std::string cert,std::string key,std::string trust,std::string host)
        :cert_(std::move(cert)),key_(std::move(key)),trust_(std::move(trust)),host_(std::move(host)) {}
    X509* readCertificate(const std::string&) override {
        BIO* b=BIO_new_file(cert_.c_str(),"r");if(!b)return nullptr;
        X509* c=PEM_read_bio_X509(b,nullptr,nullptr,nullptr);BIO_free(b);return c;
    }
    EVP_PKEY* readPrivateKey(const std::string&) override {
        BIO* b=BIO_new_file(key_.c_str(),"r");if(!b)return nullptr;
        EVP_PKEY* k=PEM_read_bio_PrivateKey(b,nullptr,nullptr,nullptr);BIO_free(b);return k;
    }
    SSL_CTX* createContext(const SSL_METHOD* method) override {
        SSL_CTX* c=SSL_CTX_new(method);
        if(!c)return nullptr;
        // Lab scope is TLS 1.2. This does not change the SDK's global policy.
        if(SSL_CTX_set_min_proto_version(c,TLS1_2_VERSION)!=1 ||
           SSL_CTX_set_max_proto_version(c,TLS1_2_VERSION)!=1 ||
           SSL_CTX_load_verify_locations(c,trust_.c_str(),nullptr)!=1) {
            SSL_CTX_free(c);throw std::runtime_error("Lab TLS context configuration failed");
        }
        return c;
    }
    void setConnectState(SSL* s) override {
        SSL_set_connect_state(s);SSL_set_verify(s,SSL_VERIFY_PEER,nullptr);
#if OPENSSL_VERSION_NUMBER >= 0x40000000L
        require(SSL_set1_dnsname(s,host_.c_str())==1,"Hostname configuration failed");
#else
        require(SSL_set1_host(s,host_.c_str())==1,"Hostname configuration failed");
#endif
    }
private:
    std::string cert_,key_,trust_,host_;
};

class ManagedCryptor final:public aa::messenger::Cryptor {
public:
    explicit ManagedCryptor(aa::transport::ISSLWrapper::Pointer w):Cryptor(std::move(w)) {}
    ~ManagedCryptor() override {deinit();}
};

class PeerTLS final:public aa::messenger::ICryptor {
    std::unique_ptr<SSL_CTX,decltype(&SSL_CTX_free)> ctx_{nullptr,SSL_CTX_free};
    std::unique_ptr<SSL,decltype(&SSL_free)> ssl_{nullptr,SSL_free};
public:
    PeerTLS(const std::string& cert,const std::string& key) {
        ctx_.reset(SSL_CTX_new(TLS_server_method()));require(bool(ctx_),"TLS peer context");
        require(SSL_CTX_set_min_proto_version(ctx_.get(),TLS1_2_VERSION)==1 &&
                SSL_CTX_set_max_proto_version(ctx_.get(),TLS1_2_VERSION)==1,"TLS peer version");
        require(SSL_CTX_use_certificate_file(ctx_.get(),cert.c_str(),SSL_FILETYPE_PEM)==1 &&
                SSL_CTX_use_PrivateKey_file(ctx_.get(),key.c_str(),SSL_FILETYPE_PEM)==1 &&
                SSL_CTX_check_private_key(ctx_.get())==1,"TLS peer credentials");
        require(SSL_CTX_load_verify_locations(ctx_.get(),cert.c_str(),nullptr)==1,"TLS peer trust");
        SSL_CTX_set_verify(ctx_.get(),SSL_VERIFY_PEER|SSL_VERIFY_FAIL_IF_NO_PEER_CERT,nullptr);
        ssl_.reset(SSL_new(ctx_.get()));require(bool(ssl_),"TLS peer instance");
        BIO* r=BIO_new(BIO_s_mem());BIO* w=BIO_new(BIO_s_mem());
        if(!r || !w) {BIO_free(r);BIO_free(w);throw std::runtime_error("TLS peer BIO allocation");}
        SSL_set_bio(ssl_.get(),r,w);SSL_set_accept_state(ssl_.get());
    }
    void init() override {}
    void deinit() override {ssl_.reset();ctx_.reset();}
    bool doHandshake() override {
        int n=SSL_do_handshake(ssl_.get());if(n==1)return true;
        int e=SSL_get_error(ssl_.get(),n);
        if(e==SSL_ERROR_WANT_READ)return false;
        throw aa::error::Error(aa::error::ErrorCode::SSL_HANDSHAKE,e);
    }
    bool isActive() const override {return ssl_ && SSL_is_init_finished(ssl_.get());}
    std::string version() const {return SSL_get_version(ssl_.get());}
    std::string cipher() const {return SSL_get_cipher_name(ssl_.get());}
    bool verifiedClient() const {return SSL_get0_peer_certificate(ssl_.get()) && SSL_get_verify_result(ssl_.get())==X509_V_OK;}
    Data readHandshakeBuffer() override {
        BIO* w=SSL_get_wbio(ssl_.get());size_t n=BIO_ctrl_pending(w);
        require(n<=1024*1024,"TLS BIO output bound");Data out(n);
        if(n)require(BIO_read(w,out.data(),n)==int(n),"TLS BIO short read");
        return out;
    }
    void writeHandshakeBuffer(const aa::common::DataConstBuffer& b) override {
        require(b.size<=1024*1024,"TLS BIO input bound");
        if(b.size)require(BIO_write(SSL_get_rbio(ssl_.get()),b.cdata,b.size)==int(b.size),"TLS BIO short write");
    }
    size_t encrypt(Data& out,const aa::common::DataConstBuffer& b) override {
        require(b.size>0 && b.size<=16384,"Peer plaintext bound");
        int n=SSL_write(ssl_.get(),b.cdata,b.size);
        if(n!=int(b.size))throw aa::error::Error(aa::error::ErrorCode::SSL_WRITE);
        auto bytes=readHandshakeBuffer();out.insert(out.end(),bytes.begin(),bytes.end());return bytes.size();
    }
    size_t decrypt(Data& out,const aa::common::DataConstBuffer& b) override {
        writeHandshakeBuffer(b);unsigned char chunk[32768];size_t count=0;
        do {
            int n=SSL_read(ssl_.get(),chunk,sizeof(chunk));
            if(n<=0)throw aa::error::Error(aa::error::ErrorCode::SSL_READ,SSL_get_error(ssl_.get(),n));
            out.insert(out.end(),chunk,chunk+n);count+=n;
            require(count<=65536,"Peer decrypt bound");
        } while(SSL_pending(ssl_.get())>0);
        return count;
    }
};

inline unsigned handshake(ManagedCryptor& client,PeerTLS& peer) {
    client.init();bool a=false,b=false;size_t transferred=0;
    for(unsigned rounds=1;rounds<=32;++rounds) {
        if(!a)a=client.doHandshake();
        auto fromClient=client.readHandshakeBuffer();transferred+=fromClient.size();
        if(!fromClient.empty())peer.writeHandshakeBuffer(aa::common::DataConstBuffer(fromClient));
        if(!b)b=peer.doHandshake();
        auto fromPeer=peer.readHandshakeBuffer();transferred+=fromPeer.size();
        if(!fromPeer.empty())client.writeHandshakeBuffer(aa::common::DataConstBuffer(fromPeer));
        require(transferred<=1024*1024,"TLS handshake byte bound");
        if(a && b) {require(peer.verifiedClient(),"Peer did not verify client");return rounds;}
    }
    throw std::runtime_error("TLS handshake round bound");
}

class MemoryEndpoint final:public aa::transport::ITransport {
    Data inbox_;size_t requested_=0;
    ReceivePromise::Pointer pending_;
    void pump() {
        if(pending_ && inbox_.size()>=requested_) {
            Data data(inbox_.begin(),inbox_.begin()+requested_);
            inbox_.erase(inbox_.begin(),inbox_.begin()+requested_);
            auto p=std::move(pending_);requested_=0;p->resolve(std::move(data));
        }
    }
public:
    std::weak_ptr<MemoryEndpoint> other;
    size_t chunkSize=17,frames=0,encryptedFrames=0,fragmentFrames=0,bytes=0,cancelledReads=0;
    bool stopped=false,corruptNext=false,dropLastNext=false,rejectNext=false;
    Data lastFrame;
    bool pending() const {return bool(pending_);}
    void receive(size_t n,ReceivePromise::Pointer p) override {
        if(stopped) {p->reject(aa::error::Error(aa::error::ErrorCode::OPERATION_ABORTED));return;}
        require(!pending_ && n<=65536,"Memory receive contract");requested_=n;pending_=std::move(p);pump();
    }
    void feed(const unsigned char* begin,size_t size) {
        if(stopped)return;
        require(inbox_.size()+size<=4*1024*1024,"Memory transport bound");
        inbox_.insert(inbox_.end(),begin,begin+size);pump();
    }
    void send(Data data,SendPromise::Pointer p) override {
        auto dest=other.lock();
        if(stopped || !dest || dest->stopped || rejectNext) {
            rejectNext=false;p->reject(aa::error::Error(aa::error::ErrorCode::OPERATION_ABORTED));return;
        }
        require(data.size()>=4 && chunkSize>0,"Frame/send chunk contract");
        ++frames;bytes+=data.size();if(data[1]&8)++encryptedFrames;if((data[1]&3)!=3)++fragmentFrames;
        if(corruptNext) {data.back()^=1;corruptNext=false;}
        if(dropLastNext) {data.pop_back();dropLastNext=false;}
        lastFrame=data;
        for(size_t i=0;i<data.size();i+=chunkSize)dest->feed(data.data()+i,std::min(chunkSize,data.size()-i));
        p->resolve();
    }
    void stop() override {
        if(stopped)return;
        stopped=true;inbox_.clear();
        if(pending_) {++cancelledReads;auto p=std::move(pending_);requested_=0;p->reject(aa::error::Error(aa::error::ErrorCode::OPERATION_ABORTED));}
    }
};
}
