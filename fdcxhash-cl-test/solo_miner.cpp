/*
    solo_miner — minimal GPU solo miner for FDCX testnet.
    Part of fdcx-miner (GPL-3.0), FearDC 2026.

    TEMP scaffolding: proves the full loop (getblocktemplate -> GPU search ->
    submitblock -> accepted block). Folds into the ethminer framework later.
    Cleanup tracked in fdcx/ROADMAP.md (M6).

    Reuses the proven fdcxhash.cl kernel + FDCXHash CPU (for final verify).
    Coinbase-only blocks, pre-BIP34/pre-segwit (fresh low-height testnet).

    Run:
      solo_miner <rpcurl> <rpcuser> <rpcpass> <payout_scriptPubKey_hex> [path/to/fdcxhash.cl]
    e.g.
      solo_miner http://192.168.1.220:13328 fdcx PASS 0014b976...d008
*/
#define CL_TARGET_OPENCL_VERSION 120
#include <CL/cl.h>
#include <curl/curl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <chrono>
#include <thread>

#include "fdcxhash.h"

#define CK(x) do{ cl_int _e=(x); if(_e!=CL_SUCCESS){ std::printf("CL error %d at %s:%d\n",_e,__FILE__,__LINE__); std::exit(1);} }while(0)

// ---------- hex ----------
static std::string toHex(const uint8_t* b, size_t n){ static const char* h="0123456789abcdef"; std::string s; s.resize(n*2); for(size_t i=0;i<n;i++){s[2*i]=h[b[i]>>4]; s[2*i+1]=h[b[i]&15];} return s; }
static std::vector<uint8_t> fromHex(const std::string& s){ std::vector<uint8_t> v; for(size_t i=0;i+1<s.size();i+=2){ auto hv=[](char c)->int{ if(c>='0'&&c<='9')return c-'0'; if(c>='a'&&c<='f')return c-'a'+10; if(c>='A'&&c<='F')return c-'A'+10; return 0;}; v.push_back((hv(s[i])<<4)|hv(s[i+1])); } return v; }

// ---------- SHA-256 (for merkle/txid double-SHA256) ----------
struct SHA256 {
    uint32_t s[8]; uint64_t len; uint8_t buf[64]; size_t bl;
    static uint32_t ror(uint32_t x,int n){return (x>>n)|(x<<(32-n));}
    void init(){ s[0]=0x6a09e667;s[1]=0xbb67ae85;s[2]=0x3c6ef372;s[3]=0xa54ff53a;s[4]=0x510e527f;s[5]=0x9b05688c;s[6]=0x1f83d9ab;s[7]=0x5be0cd19; len=0; bl=0; }
    void block(const uint8_t* p){
        static const uint32_t K[64]={
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
        uint32_t w[64];
        for(int i=0;i<16;i++) w[i]=(p[4*i]<<24)|(p[4*i+1]<<16)|(p[4*i+2]<<8)|p[4*i+3];
        for(int i=16;i<64;i++){ uint32_t a=ror(w[i-15],7)^ror(w[i-15],18)^(w[i-15]>>3), b=ror(w[i-2],17)^ror(w[i-2],19)^(w[i-2]>>10); w[i]=w[i-16]+a+w[i-7]+b; }
        uint32_t a=s[0],b=s[1],c=s[2],d=s[3],e=s[4],f=s[5],g=s[6],h=s[7];
        for(int i=0;i<64;i++){ uint32_t S1=ror(e,6)^ror(e,11)^ror(e,25),ch=(e&f)^((~e)&g),t1=h+S1+ch+K[i]+w[i];
            uint32_t S0=ror(a,2)^ror(a,13)^ror(a,22),mj=(a&b)^(a&c)^(b&c),t2=S0+mj;
            h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2; }
        s[0]+=a;s[1]+=b;s[2]+=c;s[3]+=d;s[4]+=e;s[5]+=f;s[6]+=g;s[7]+=h;
    }
    void update(const uint8_t* p, size_t n){ len+=n; while(n){ size_t k=64-bl; if(k>n)k=n; memcpy(buf+bl,p,k); bl+=k; p+=k; n-=k; if(bl==64){block(buf); bl=0;} } }
    void fin(uint8_t out[32]){ uint64_t bits=len*8; uint8_t pad=0x80; update(&pad,1); uint8_t z=0; while(bl!=56) update(&z,1); uint8_t L[8]; for(int i=0;i<8;i++)L[i]=(bits>>(56-8*i))&0xff; update(L,8); for(int i=0;i<8;i++){out[4*i]=s[i]>>24;out[4*i+1]=s[i]>>16;out[4*i+2]=s[i]>>8;out[4*i+3]=s[i];} }
};
static void dsha256(const uint8_t* p, size_t n, uint8_t out[32]){ uint8_t t[32]; SHA256 a; a.init(); a.update(p,n); a.fin(t); SHA256 b; b.init(); b.update(t,32); b.fin(out); }

// ---------- serialization helpers ----------
static void putU32LE(std::vector<uint8_t>& v, uint32_t x){ v.push_back(x); v.push_back(x>>8); v.push_back(x>>16); v.push_back(x>>24); }
static void putI64LE(std::vector<uint8_t>& v, int64_t x){ for(int i=0;i<8;i++) v.push_back((x>>(8*i))&0xff); }
static void putVarint(std::vector<uint8_t>& v, uint64_t x){ if(x<0xfd) v.push_back(x); else if(x<=0xffff){v.push_back(0xfd); v.push_back(x); v.push_back(x>>8);} else if(x<=0xffffffff){v.push_back(0xfe); putU32LE(v,x);} else {v.push_back(0xff); for(int i=0;i<8;i++)v.push_back((x>>(8*i))&0xff);} }

// BIP34: block height as a minimal CScriptNum (little-endian), for the coinbase scriptSig.
static std::vector<uint8_t> encodeScriptNum(int64_t h){
    std::vector<uint8_t> r; uint64_t a=(uint64_t)h;
    while(a){ r.push_back(a&0xff); a>>=8; }
    if(!r.empty() && (r.back()&0x80)) r.push_back(0x00);
    return r;
}

// ---------- tiny JSON field extractors (GBT result is a flat, known object) ----------
static std::string jStr(const std::string& s, const std::string& key){ auto k="\""+key+"\":\""; auto p=s.find(k); if(p==std::string::npos)return""; p+=k.size(); auto e=s.find('"',p); return s.substr(p,e-p); }
static long long jNum(const std::string& s, const std::string& key){ auto k="\""+key+"\":"; auto p=s.find(k); if(p==std::string::npos)return -1; p+=k.size(); return strtoll(s.c_str()+p,nullptr,10); }

// ---------- RPC ----------
static size_t wcb(char* p, size_t s, size_t n, void* u){ ((std::string*)u)->append(p,s*n); return s*n; }
static std::string rpc(const std::string& url,const std::string& user,const std::string& pass,const std::string& method,const std::string& params){
    std::string body="{\"jsonrpc\":\"1.0\",\"id\":\"m\",\"method\":\""+method+"\",\"params\":"+params+"}", resp;
    CURL* c=curl_easy_init(); if(!c) return"";
    curl_easy_setopt(c,CURLOPT_URL,url.c_str());
    curl_easy_setopt(c,CURLOPT_USERPWD,(user+":"+pass).c_str());
    curl_easy_setopt(c,CURLOPT_POSTFIELDS,body.c_str());
    curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,wcb);
    curl_easy_setopt(c,CURLOPT_WRITEDATA,&resp);
    struct curl_slist* h=curl_slist_append(nullptr,"Content-Type: text/plain");
    curl_easy_setopt(c,CURLOPT_HTTPHEADER,h);
    CURLcode e=curl_easy_perform(c); curl_slist_free_all(h); curl_easy_cleanup(c);
    if(e!=CURLE_OK){ std::printf("rpc curl error: %s\n",curl_easy_strerror(e)); return""; }
    return resp;
}

// ---------- GPU ----------
struct Gpu {
    cl_context ctx; cl_command_queue q; cl_program prog; cl_mem cache; cl_mem dag[4];
    cl_uint dag_items, cache_items, items_per_buf; cl_mem d_hdr, d_res; cl_kernel ksearch;
};
static std::string readFile(const char* p){ FILE* f=fopen(p,"rb"); if(!f){std::printf("cannot open %s\n",p); std::exit(1);} fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET); std::string s; s.resize(n); if(fread(&s[0],1,n,f)!=(size_t)n){} fclose(f); return s; }

static void gpuInit(Gpu& g, const char* clpath){
    cl_uint np=0; CK(clGetPlatformIDs(0,nullptr,&np)); std::vector<cl_platform_id> pl(np); CK(clGetPlatformIDs(np,pl.data(),nullptr));
    cl_device_id dev=nullptr;
    for(auto p:pl){ cl_uint nd=0; if(clGetDeviceIDs(p,CL_DEVICE_TYPE_GPU,0,nullptr,&nd)==CL_SUCCESS&&nd){ std::vector<cl_device_id> d(nd); clGetDeviceIDs(p,CL_DEVICE_TYPE_GPU,nd,d.data(),nullptr); dev=d[0]; break; } }
    if(!dev){ std::printf("no GPU\n"); std::exit(1); }
    char nm[256]={0}; clGetDeviceInfo(dev,CL_DEVICE_NAME,256,nm,nullptr); std::printf("GPU: %s\n",nm);
    cl_int err; g.ctx=clCreateContext(nullptr,1,&dev,nullptr,nullptr,&err); CK(err);
    g.q=clCreateCommandQueue(g.ctx,dev,0,&err); CK(err);
    std::string src=readFile(clpath); const char* sp=src.c_str(); size_t sn=src.size();
    g.prog=clCreateProgramWithSource(g.ctx,1,&sp,&sn,&err); CK(err);
    if(clBuildProgram(g.prog,1,&dev,"",nullptr,nullptr)!=CL_SUCCESS){ size_t ln=0; clGetProgramBuildInfo(g.prog,dev,CL_PROGRAM_BUILD_LOG,0,nullptr,&ln); std::string log(ln,'\0'); clGetProgramBuildInfo(g.prog,dev,CL_PROGRAM_BUILD_LOG,ln,&log[0],nullptr); std::printf("build log:\n%s\n",log.c_str()); std::exit(1); }

    FDCXHash::fdcxhash_context* c=FDCXHash::get_context(false);
    g.cache_items=(cl_uint)c->light_cache_num_items; g.dag_items=(cl_uint)c->full_dataset_num_items;
    g.cache=clCreateBuffer(g.ctx,CL_MEM_READ_ONLY,(size_t)g.cache_items*64,nullptr,&err); CK(err);
    CK(clEnqueueWriteBuffer(g.q,g.cache,CL_TRUE,0,(size_t)g.cache_items*64,c->light_cache,0,nullptr,nullptr));
    g.items_per_buf=(g.dag_items+3)/4;
    for(int b=0;b<4;b++){ size_t cnt=g.items_per_buf; if((size_t)b*g.items_per_buf+cnt>g.dag_items) cnt=g.dag_items-(size_t)b*g.items_per_buf; g.dag[b]=clCreateBuffer(g.ctx,CL_MEM_READ_WRITE,cnt*128,nullptr,&err); CK(err); }
    cl_kernel kb=clCreateKernel(g.prog,"build_dag",&err); CK(err);
    std::printf("building DAG on GPU...\n"); auto t0=std::chrono::steady_clock::now();
    const cl_uint chunk=1u<<17;
    for(cl_uint start=0;start<g.dag_items;start+=chunk){
        CK(clSetKernelArg(kb,0,4,&start));
        for(int b=0;b<4;b++) CK(clSetKernelArg(kb,1+b,sizeof(cl_mem),&g.dag[b]));
        CK(clSetKernelArg(kb,5,4,&g.items_per_buf)); CK(clSetKernelArg(kb,6,sizeof(cl_mem),&g.cache));
        CK(clSetKernelArg(kb,7,4,&g.dag_items)); CK(clSetKernelArg(kb,8,4,&g.cache_items));
        size_t gw=(start+chunk>g.dag_items)?(g.dag_items-start):chunk; size_t l=64,gg=((gw+l-1)/l)*l;
        CK(clEnqueueNDRangeKernel(g.q,kb,1,nullptr,&gg,&l,0,nullptr,nullptr)); CK(clFinish(g.q));
    }
    std::printf("DAG built in %.1f s\n",std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count());
    clReleaseKernel(kb);
    g.d_hdr=clCreateBuffer(g.ctx,CL_MEM_READ_ONLY,80,nullptr,&err); CK(err);
    g.d_res=clCreateBuffer(g.ctx,CL_MEM_READ_WRITE,64,nullptr,&err); CK(err);
    g.ksearch=clCreateKernel(g.prog,"search",&err); CK(err);
}

// search [start, start+count) for nonces whose top-64 <= target_top; return candidates.
static std::vector<uint32_t> gpuSearch(Gpu& g, const uint8_t hdr[80], uint64_t target_top, uint32_t start, uint32_t count){
    CK(clEnqueueWriteBuffer(g.q,g.d_hdr,CL_TRUE,0,80,hdr,0,nullptr,nullptr));
    uint32_t zero[16]={0}; CK(clEnqueueWriteBuffer(g.q,g.d_res,CL_TRUE,0,64,zero,0,nullptr,nullptr));
    CK(clSetKernelArg(g.ksearch,0,4,&start)); CK(clSetKernelArg(g.ksearch,1,sizeof(cl_mem),&g.d_hdr));
    for(int b=0;b<4;b++) CK(clSetKernelArg(g.ksearch,2+b,sizeof(cl_mem),&g.dag[b]));
    CK(clSetKernelArg(g.ksearch,6,4,&g.items_per_buf)); CK(clSetKernelArg(g.ksearch,7,4,&g.dag_items));
    CK(clSetKernelArg(g.ksearch,8,8,&target_top)); CK(clSetKernelArg(g.ksearch,9,sizeof(cl_mem),&g.d_res));
    size_t l=64, gg=((count+l-1)/l)*l;
    CK(clEnqueueNDRangeKernel(g.q,g.ksearch,1,nullptr,&gg,&l,0,nullptr,nullptr)); CK(clFinish(g.q));
    uint32_t res[16]; CK(clEnqueueReadBuffer(g.q,g.d_res,CL_TRUE,0,64,res,0,nullptr,nullptr));
    std::vector<uint32_t> out; uint32_t cnt=res[0]; if(cnt>15)cnt=15; for(uint32_t i=0;i<cnt;i++) out.push_back(res[1+i]);
    return out;
}

int main(int argc, char** argv){
    if(argc<5){ std::printf("usage: %s <rpcurl> <user> <pass> <scriptPubKeyHex> [fdcxhash.cl]\n",argv[0]); return 1; }
    std::string url=argv[1],user=argv[2],pass=argv[3]; auto spk=fromHex(argv[4]);
    const char* clpath=argc>5?argv[5]:"fdcxhash.cl";
    curl_global_init(CURL_GLOBAL_DEFAULT);

    Gpu g; gpuInit(g, clpath);
    FDCXHash::fdcxhash_context* cctx=FDCXHash::get_context(false);
    uint32_t extranonce=0;

    while(true){
        std::string r=rpc(url,user,pass,"getblocktemplate","[{\"rules\":[\"segwit\"]}]");
        if(r.empty()||r.find("\"result\"")==std::string::npos||r.find("\"result\":null")!=std::string::npos){ std::printf("GBT failed: %s\n",r.substr(0,200).c_str()); std::this_thread::sleep_for(std::chrono::seconds(2)); continue; }
        long long version=jNum(r,"version"), curtime=jNum(r,"curtime"), height=jNum(r,"height"); long long cbval=jNum(r,"coinbasevalue");
        std::string prevhash=jStr(r,"previousblockhash"), bitsHex=jStr(r,"bits"), targetHex=jStr(r,"target");
        // transactions must be empty on this testnet (we only build the coinbase)
        { auto tp=r.find("\"transactions\":["); if(tp!=std::string::npos && r[tp+16]!=']') std::printf("WARNING: template has extra transactions; this miner only builds the coinbase.\n"); }
        if(prevhash.size()!=64||targetHex.size()!=64||bitsHex.size()!=8){ std::printf("bad GBT fields\n"); std::this_thread::sleep_for(std::chrono::seconds(2)); continue; }
        uint32_t bits=(uint32_t)strtoul(bitsHex.c_str(),nullptr,16);
        auto tgtBE=fromHex(targetHex); // 32 bytes, big-endian (index 0 = MSB)
        uint64_t target_top=0; for(int i=0;i<8;i++) target_top=(target_top<<8)|tgtBE[i];

        // coinbase (v2, coinbase-only, pre-BIP34/segwit)
        std::vector<uint8_t> cb;
        putU32LE(cb,2);
        putVarint(cb,1);
        for(int i=0;i<32;i++) cb.push_back(0);
        putU32LE(cb,0xffffffff);
        std::vector<uint8_t> ss; auto hb=encodeScriptNum(height); ss.push_back((uint8_t)hb.size()); ss.insert(ss.end(),hb.begin(),hb.end()); ss.push_back(0x04); putU32LE(ss,extranonce);
        putVarint(cb,ss.size()); cb.insert(cb.end(),ss.begin(),ss.end());
        putU32LE(cb,0xffffffff);
        putVarint(cb,1);
        putI64LE(cb,(int64_t)cbval);
        putVarint(cb,spk.size()); cb.insert(cb.end(),spk.begin(),spk.end());
        putU32LE(cb,0);

        uint8_t merkle[32]; dsha256(cb.data(),cb.size(),merkle);

        // 80-byte header
        uint8_t hdr[80]; size_t o=0;
        hdr[o++]=version; hdr[o++]=version>>8; hdr[o++]=version>>16; hdr[o++]=version>>24;
        auto ph=fromHex(prevhash); for(int i=0;i<32;i++) hdr[o++]=ph[31-i]; // reverse to internal LE
        for(int i=0;i<32;i++) hdr[o++]=merkle[i];
        hdr[o++]=curtime; hdr[o++]=curtime>>8; hdr[o++]=curtime>>16; hdr[o++]=curtime>>24;
        hdr[o++]=bits; hdr[o++]=bits>>8; hdr[o++]=bits>>16; hdr[o++]=bits>>24;
        hdr[o++]=0;hdr[o++]=0;hdr[o++]=0;hdr[o++]=0; // nonce placeholder

        std::printf("mining height %lld (extranonce %u)...\n",height,extranonce);
        auto cands=gpuSearch(g,hdr,target_top,0,1u<<22);

        bool submitted=false;
        for(uint32_t nonce:cands){
            hdr[76]=nonce; hdr[77]=nonce>>8; hdr[78]=nonce>>16; hdr[79]=nonce>>24;
            uint8_t h[32]; FDCXHash::hash(h,cctx,hdr,80);
            uint8_t hbe[32]; for(int i=0;i<32;i++) hbe[i]=h[31-i]; // big-endian to compare vs tgtBE
            if(memcmp(hbe,tgtBE.data(),32)<=0){
                std::vector<uint8_t> block(hdr,hdr+80);
                putVarint(block,1); block.insert(block.end(),cb.begin(),cb.end());
                std::string sr=rpc(url,user,pass,"submitblock","[\""+toHex(block.data(),block.size())+"\"]");
                if(sr.find("\"result\":null")!=std::string::npos){ std::printf("*** BLOCK ACCEPTED at height %lld (nonce %u) ***\n",height,nonce); submitted=true; break; }
                else std::printf("submitblock rejected: %s\n",sr.c_str());
            }
        }
        if(!submitted){ extranonce++; } else { extranonce=0; std::this_thread::sleep_for(std::chrono::milliseconds(200)); }
    }
    return 0;
}
