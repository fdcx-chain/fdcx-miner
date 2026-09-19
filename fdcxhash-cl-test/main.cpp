/*
    fdcxhash-cl-test — standalone OpenCL correctness + speed harness for FDCXHash.
    Part of fdcx-miner (GPL-3.0), FearDC 2026.

    TEMP scaffolding: this host is a throwaway validation driver. The KERNEL
    (fdcxhash.cl) is the production artifact and moves into ethminer once KAT passes.
    Cleanup tracked in fdcx/ROADMAP.md (M6).

    Ground truth = src/fdcx-hash (FDCXHash CPU). Proves the GPU kernel computes
    FDCXHash bit-for-bit, then benchmarks hashrate.

    Run:  ./fdcxhash-cl-test [path/to/fdcxhash.cl]
*/
#define CL_TARGET_OPENCL_VERSION 120
#include <CL/cl.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <vector>
#include <string>
#include <chrono>

#include "fdcxhash.h"
#include "3rdParty/blake3.h"

#define CK(x) do{ cl_int _e=(x); if(_e!=CL_SUCCESS){ std::printf("CL error %d at %s:%d\n",_e,__FILE__,__LINE__); std::exit(1);} }while(0)

static std::string readFile(const char* p){
    FILE* f = std::fopen(p,"rb");
    if(!f){ std::printf("cannot open %s\n",p); std::exit(1); }
    std::fseek(f,0,SEEK_END); long n=std::ftell(f); std::fseek(f,0,SEEK_SET);
    std::string s; s.resize(n); if(std::fread(&s[0],1,n,f)!=(size_t)n){} std::fclose(f);
    return s;
}
static void hex(const void* p, int n){ const uint8_t* b=(const uint8_t*)p; for(int i=0;i<n;i++) std::printf("%02x",b[i]); }

int main(int argc, char** argv){
    const char* clpath = argc>1 ? argv[1] : "fdcxhash.cl";

    // --- pick a GPU ---
    cl_uint np=0; CK(clGetPlatformIDs(0,nullptr,&np));
    std::vector<cl_platform_id> plats(np); CK(clGetPlatformIDs(np,plats.data(),nullptr));
    cl_device_id dev=nullptr;
    for(auto p:plats){ cl_uint nd=0; if(clGetDeviceIDs(p,CL_DEVICE_TYPE_GPU,0,nullptr,&nd)==CL_SUCCESS && nd){ std::vector<cl_device_id> ds(nd); clGetDeviceIDs(p,CL_DEVICE_TYPE_GPU,nd,ds.data(),nullptr); dev=ds[0]; break; } }
    if(!dev){ std::printf("no GPU device found\n"); return 1; }
    char name[256]={0}; clGetDeviceInfo(dev,CL_DEVICE_NAME,256,name,nullptr);
    cl_ulong gmem=0,maxalloc=0; clGetDeviceInfo(dev,CL_DEVICE_GLOBAL_MEM_SIZE,8,&gmem,nullptr); clGetDeviceInfo(dev,CL_DEVICE_MAX_MEM_ALLOC_SIZE,8,&maxalloc,nullptr);
    std::printf("GPU: %s  vram=%.2f GB  maxAlloc=%.2f GB\n",name,gmem/1e9,maxalloc/1e9);

    cl_int err;
    cl_context ctx=clCreateContext(nullptr,1,&dev,nullptr,nullptr,&err); CK(err);
    cl_command_queue q=clCreateCommandQueue(ctx,dev,0,&err); CK(err);

    std::string src=readFile(clpath);
    const char* sp=src.c_str(); size_t sn=src.size();
    cl_program prog=clCreateProgramWithSource(ctx,1,&sp,&sn,&err); CK(err);
    if(clBuildProgram(prog,1,&dev,"",nullptr,nullptr)!=CL_SUCCESS){
        size_t ln=0; clGetProgramBuildInfo(prog,dev,CL_PROGRAM_BUILD_LOG,0,nullptr,&ln);
        std::string log(ln,'\0'); clGetProgramBuildInfo(prog,dev,CL_PROGRAM_BUILD_LOG,ln,&log[0],nullptr);
        std::printf("kernel build log:\n%s\n",log.c_str()); return 1;
    }

    // --- CPU context: light cache (75 MB), from our seed ---
    FDCXHash::fdcxhash_context* c = FDCXHash::get_context(false);
    if(!c){ std::printf("get_context failed\n"); return 1; }
    cl_uint cache_items=(cl_uint)c->light_cache_num_items;
    cl_uint dag_items=(cl_uint)c->full_dataset_num_items;
    size_t cacheBytes=(size_t)cache_items*64, dagBytes=(size_t)dag_items*128;
    std::printf("cache_items=%u (%.1f MB)  dag_items=%u (%.2f GB)\n",cache_items,cacheBytes/1e6,dag_items,dagBytes/1e9);

    cl_mem d_cache=clCreateBuffer(ctx,CL_MEM_READ_ONLY,cacheBytes,nullptr,&err); CK(err);
    CK(clEnqueueWriteBuffer(q,d_cache,CL_TRUE,0,cacheBytes,c->light_cache,0,nullptr,nullptr));

    // fixed test header (bytes 0..79 = 0..79), nonce at 76..79
    uint8_t hdr[80]; for(int i=0;i<80;i++) hdr[i]=(uint8_t)i;
    uint32_t nonce=0x12345678u;
    hdr[76]=nonce&0xff; hdr[77]=(nonce>>8)&0xff; hdr[78]=(nonce>>16)&0xff; hdr[79]=(nonce>>24)&0xff;
    cl_mem d_hdr=clCreateBuffer(ctx,CL_MEM_READ_ONLY,80,nullptr,&err); CK(err);
    CK(clEnqueueWriteBuffer(q,d_hdr,CL_TRUE,0,80,hdr,0,nullptr,nullptr));
    cl_mem d_out=clCreateBuffer(ctx,CL_MEM_READ_WRITE,64,nullptr,&err); CK(err);

    // --- Test A: BLAKE3 header->seed (no DAG needed; fast fail if BLAKE3 wrong) ---
    {
        cl_kernel k=clCreateKernel(prog,"test_seed",&err); CK(err);
        CK(clSetKernelArg(k,0,sizeof(cl_mem),&d_hdr));
        CK(clSetKernelArg(k,1,4,&nonce));
        CK(clSetKernelArg(k,2,sizeof(cl_mem),&d_out));
        size_t g=64,l=64; CK(clEnqueueNDRangeKernel(q,k,1,nullptr,&g,&l,0,nullptr,nullptr)); CK(clFinish(q));
        uint8_t gseed[64]; CK(clEnqueueReadBuffer(q,d_out,CL_TRUE,0,64,gseed,0,nullptr,nullptr));
        uint8_t cseed[64]; blake3_hasher h; blake3_hasher_init(&h); blake3_hasher_update(&h,hdr,80); blake3_hasher_finalize(&h,cseed,64);
        bool ok=std::memcmp(gseed,cseed,64)==0;
        std::printf("Test A (BLAKE3 seed): %s\n", ok?"PASS":"FAIL");
        if(!ok){ std::printf("  GPU "); hex(gseed,64); std::printf("\n  CPU "); hex(cseed,64); std::printf("\n"); }
        clReleaseKernel(k);
    }

    // --- build DAG on GPU (static; built once), split across 4 buffers ---
    const int NBUF=4;
    cl_uint items_per_buf=(dag_items + NBUF-1)/NBUF;
    size_t bufBytesMax=(size_t)items_per_buf*128;
    std::printf("DAG split: %d buffers x %.2f GB\n",NBUF,bufBytesMax/1e9);
    if(bufBytesMax>maxalloc){
        std::printf("split buffer (%.2f GB) still exceeds maxAlloc (%.2f GB); need more buffers.\n",bufBytesMax/1e9,maxalloc/1e9);
        return 1;
    }
    cl_mem d_dag[NBUF];
    for(int b=0;b<NBUF;b++){
        size_t cnt=items_per_buf;
        if((size_t)b*items_per_buf+cnt>dag_items) cnt=dag_items-(size_t)b*items_per_buf;
        d_dag[b]=clCreateBuffer(ctx,CL_MEM_READ_WRITE,cnt*128,nullptr,&err);
        if(err!=CL_SUCCESS){ std::printf("DAG buffer %d alloc failed (%d)\n",b,err); return 1; }
    }
    {
        cl_kernel k=clCreateKernel(prog,"build_dag",&err); CK(err);
        std::printf("building DAG on GPU (staged)...\n");
        auto t0=std::chrono::steady_clock::now();
        const cl_uint chunk=1u<<17; // 131072 items/dispatch (keeps each dispatch short vs watchdog)
        for(cl_uint start=0; start<dag_items; start+=chunk){
            CK(clSetKernelArg(k,0,4,&start));
            CK(clSetKernelArg(k,1,sizeof(cl_mem),&d_dag[0]));
            CK(clSetKernelArg(k,2,sizeof(cl_mem),&d_dag[1]));
            CK(clSetKernelArg(k,3,sizeof(cl_mem),&d_dag[2]));
            CK(clSetKernelArg(k,4,sizeof(cl_mem),&d_dag[3]));
            CK(clSetKernelArg(k,5,4,&items_per_buf));
            CK(clSetKernelArg(k,6,sizeof(cl_mem),&d_cache));
            CK(clSetKernelArg(k,7,4,&dag_items));
            CK(clSetKernelArg(k,8,4,&cache_items));
            size_t gws=(start+chunk>dag_items)?(dag_items-start):chunk;
            size_t l=64, g=((gws+l-1)/l)*l;
            CK(clEnqueueNDRangeKernel(q,k,1,nullptr,&g,&l,0,nullptr,nullptr)); CK(clFinish(q));
            std::printf("\r  %.1f%%",100.0*(start+gws)/dag_items); std::fflush(stdout);
        }
        auto t1=std::chrono::steady_clock::now();
        std::printf("\nDAG built in %.1f s\n",std::chrono::duration<double>(t1-t0).count());
        clReleaseKernel(k);
    }

    // --- Test D: full FDCXHash KAT (GPU vs CPU) ---
    {
        cl_kernel k=clCreateKernel(prog,"test_hash",&err); CK(err);
        CK(clSetKernelArg(k,0,sizeof(cl_mem),&d_hdr));
        CK(clSetKernelArg(k,1,4,&nonce));
        CK(clSetKernelArg(k,2,sizeof(cl_mem),&d_dag[0]));
        CK(clSetKernelArg(k,3,sizeof(cl_mem),&d_dag[1]));
        CK(clSetKernelArg(k,4,sizeof(cl_mem),&d_dag[2]));
        CK(clSetKernelArg(k,5,sizeof(cl_mem),&d_dag[3]));
        CK(clSetKernelArg(k,6,4,&items_per_buf));
        CK(clSetKernelArg(k,7,4,&dag_items));
        CK(clSetKernelArg(k,8,sizeof(cl_mem),&d_out));
        size_t g=64,l=64; CK(clEnqueueNDRangeKernel(q,k,1,nullptr,&g,&l,0,nullptr,nullptr)); CK(clFinish(q));
        uint8_t ghash[32]; CK(clEnqueueReadBuffer(q,d_out,CL_TRUE,0,32,ghash,0,nullptr,nullptr));
        uint8_t chash[32]; FDCXHash::hash(chash,c,hdr,80);
        bool ok=std::memcmp(ghash,chash,32)==0;
        std::printf("Test D (full FDCXHash KAT): %s\n", ok?"PASS":"FAIL");
        std::printf("  GPU "); hex(ghash,32); std::printf("\n  CPU "); hex(chash,32); std::printf("\n");
        clReleaseKernel(k);
    }

    // --- Test E: cooperative full FDCXHash KAT (COOP threads share one hash) ---
    {
        const size_t COOP=4;  // must match #define COOP in fdcxhash.cl
        cl_kernel k=clCreateKernel(prog,"test_hash_coop",&err); CK(err);
        CK(clSetKernelArg(k,0,sizeof(cl_mem),&d_hdr));
        CK(clSetKernelArg(k,1,4,&nonce));
        CK(clSetKernelArg(k,2,sizeof(cl_mem),&d_dag[0]));
        CK(clSetKernelArg(k,3,sizeof(cl_mem),&d_dag[1]));
        CK(clSetKernelArg(k,4,sizeof(cl_mem),&d_dag[2]));
        CK(clSetKernelArg(k,5,sizeof(cl_mem),&d_dag[3]));
        CK(clSetKernelArg(k,6,4,&items_per_buf));
        CK(clSetKernelArg(k,7,4,&dag_items));
        CK(clSetKernelArg(k,8,sizeof(cl_mem),&d_out));
        size_t g=COOP,l=COOP; CK(clEnqueueNDRangeKernel(q,k,1,nullptr,&g,&l,0,nullptr,nullptr)); CK(clFinish(q));
        uint8_t ghash[32]; CK(clEnqueueReadBuffer(q,d_out,CL_TRUE,0,32,ghash,0,nullptr,nullptr));
        uint8_t chash[32]; FDCXHash::hash(chash,c,hdr,80);
        bool ok=std::memcmp(ghash,chash,32)==0;
        std::printf("Test E (cooperative FDCXHash KAT): %s\n", ok?"PASS":"FAIL");
        std::printf("  GPU "); hex(ghash,32); std::printf("\n  CPU "); hex(chash,32); std::printf("\n");
        clReleaseKernel(k);
    }

    // --- Bench: search kernel (target=0 so no atomics) ---
    {
        cl_kernel k=clCreateKernel(prog,"search",&err); CK(err);
        cl_mem d_res=clCreateBuffer(ctx,CL_MEM_READ_WRITE,64,nullptr,&err); CK(err);
        uint32_t z=0; CK(clEnqueueWriteBuffer(q,d_res,CL_TRUE,0,4,&z,0,nullptr,nullptr));
        cl_ulong target=0; cl_uint startn=0; size_t total=1u<<22; // 4M
        CK(clSetKernelArg(k,0,4,&startn));
        CK(clSetKernelArg(k,1,sizeof(cl_mem),&d_hdr));
        CK(clSetKernelArg(k,2,sizeof(cl_mem),&d_dag[0]));
        CK(clSetKernelArg(k,3,sizeof(cl_mem),&d_dag[1]));
        CK(clSetKernelArg(k,4,sizeof(cl_mem),&d_dag[2]));
        CK(clSetKernelArg(k,5,sizeof(cl_mem),&d_dag[3]));
        CK(clSetKernelArg(k,6,4,&items_per_buf));
        CK(clSetKernelArg(k,7,4,&dag_items));
        CK(clSetKernelArg(k,8,8,&target));
        CK(clSetKernelArg(k,9,sizeof(cl_mem),&d_res));
        size_t l=64, g=((total+l-1)/l)*l;
        auto b0=std::chrono::steady_clock::now();
        CK(clEnqueueNDRangeKernel(q,k,1,nullptr,&g,&l,0,nullptr,nullptr)); CK(clFinish(q));
        auto b1=std::chrono::steady_clock::now();
        double s=std::chrono::duration<double>(b1-b0).count();
        std::printf("Bench: %zu hashes in %.2f s = %.2f MH/s\n",total,s,total/s/1e6);
        clReleaseKernel(k);
    }

    std::printf("done.\n");
    return 0;
}
