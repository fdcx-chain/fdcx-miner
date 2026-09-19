/*
    fdcxhash.cl - FDCXHash (FishHash + BLAKE3, Bitcoin 80-byte header) OpenCL kernels.
    Part of fdcx-miner (GPL-3.0), FearDC 2026.

    Correctness-first port: 1 work-item = 1 hash (search) / 1 dataset item (DAG gen).
    No cooperative-thread optimization yet - that comes after KAT passes.

    Ground truth: src/fdcx-hash (FDCXHash CPU). Keccak-512 = original Keccak
    (0x01 pad, rate 72), matching src/fdcx-hash/3rdParty/keccak.c.
*/

// ---- constants (must match src/fdcx-hash/fdcxhash.cpp) ----
#define FNV_PRIME 0x01000193u
#define ACCESSES 32
#define PARENTS  512

// dag item count + cache item count are passed as kernel args.

// =====================================================================
//  Keccak-f1600 + Keccak-512 (64-byte input) - original Keccak domain
// =====================================================================
__constant ulong keccak_rc[24] = {
    0x0000000000000001UL,0x0000000000008082UL,0x800000000000808aUL,0x8000000080008000UL,
    0x000000000000808bUL,0x0000000080000001UL,0x8000000080008081UL,0x8000000000008009UL,
    0x000000000000008aUL,0x0000000000000088UL,0x0000000080008009UL,0x000000008000000aUL,
    0x000000008000808bUL,0x800000000000008bUL,0x8000000000008089UL,0x8000000000008003UL,
    0x8000000000008002UL,0x8000000000000080UL,0x000000000000800aUL,0x800000008000000aUL,
    0x8000000080008081UL,0x8000000000008080UL,0x0000000080000001UL,0x8000000080008008UL };

#define ROTL64(x,n) rotate((ulong)(x),(ulong)(n))

static void keccakf(ulong s[25]) {
    for (int r = 0; r < 24; ++r) {
        ulong c0,c1,c2,c3,c4,d;
        c0 = s[0]^s[5]^s[10]^s[15]^s[20];
        c1 = s[1]^s[6]^s[11]^s[16]^s[21];
        c2 = s[2]^s[7]^s[12]^s[17]^s[22];
        c3 = s[3]^s[8]^s[13]^s[18]^s[23];
        c4 = s[4]^s[9]^s[14]^s[19]^s[24];
        d = c4 ^ ROTL64(c1,1); s[0]^=d; s[5]^=d; s[10]^=d; s[15]^=d; s[20]^=d;
        d = c0 ^ ROTL64(c2,1); s[1]^=d; s[6]^=d; s[11]^=d; s[16]^=d; s[21]^=d;
        d = c1 ^ ROTL64(c3,1); s[2]^=d; s[7]^=d; s[12]^=d; s[17]^=d; s[22]^=d;
        d = c2 ^ ROTL64(c4,1); s[3]^=d; s[8]^=d; s[13]^=d; s[18]^=d; s[23]^=d;
        d = c3 ^ ROTL64(c0,1); s[4]^=d; s[9]^=d; s[14]^=d; s[19]^=d; s[24]^=d;
        // rho + pi
        ulong b[25];
        b[0]=s[0];
        b[10]=ROTL64(s[1],1);   b[7]=ROTL64(s[10],3);  b[11]=ROTL64(s[7],6);  b[17]=ROTL64(s[11],10);
        b[18]=ROTL64(s[17],15); b[3]=ROTL64(s[18],21); b[5]=ROTL64(s[3],28);  b[16]=ROTL64(s[5],36);
        b[8]=ROTL64(s[16],45);  b[21]=ROTL64(s[8],55); b[24]=ROTL64(s[21],2); b[4]=ROTL64(s[24],14);
        b[15]=ROTL64(s[4],27);  b[23]=ROTL64(s[15],41);b[19]=ROTL64(s[23],56);b[13]=ROTL64(s[19],8);
        b[12]=ROTL64(s[13],25); b[2]=ROTL64(s[12],43); b[20]=ROTL64(s[2],62); b[14]=ROTL64(s[20],18);
        b[22]=ROTL64(s[14],39); b[9]=ROTL64(s[22],61); b[6]=ROTL64(s[9],20);  b[1]=ROTL64(s[6],44);
        // chi
        for (int i = 0; i < 25; i += 5) {
            ulong t0=b[i],t1=b[i+1],t2=b[i+2],t3=b[i+3],t4=b[i+4];
            s[i]  =t0^((~t1)&t2);
            s[i+1]=t1^((~t2)&t3);
            s[i+2]=t2^((~t3)&t4);
            s[i+3]=t3^((~t4)&t0);
            s[i+4]=t4^((~t0)&t1);
        }
        s[0]^=keccak_rc[r];
    }
}

// Keccak-512 of exactly 64 input bytes (given as 8 little-endian ulongs), output 8 ulongs (in place ok).
static void keccak512_64(ulong out[8], const ulong in[8]) {
    ulong s[25];
    for (int i = 0; i < 25; ++i) s[i] = 0;
    for (int i = 0; i < 8; ++i) s[i] = in[i];
    s[8] ^= 0x0000000000000001UL;          // 0x01 pad right after 64-byte input (word 8)
    s[8] ^= 0x8000000000000000UL;          // final bit at last word of rate (72/8 - 1 = 8)
    keccakf(s);
    for (int i = 0; i < 8; ++i) out[i] = s[i];
}

// =====================================================================
//  BLAKE3 (single chunk, input <= 1024 bytes; we use 80 and 96)
// =====================================================================
__constant uint blake3_iv[8] = {
    0x6A09E667u,0xBB67AE85u,0x3C6EF372u,0xA54FF53Au,
    0x510E527Fu,0x9B05688Cu,0x1F83D9ABu,0x5BE0CD19u };

#define CHUNK_START 1u
#define CHUNK_END   2u
#define ROOT        8u
#define ROTR32(x,n) rotate((uint)(x),(uint)(32u-(n)))

#define G(a,b,c,d,mx,my) \
    a=a+b+mx; d=ROTR32(d^a,16u); c=c+d; b=ROTR32(b^c,12u); \
    a=a+b+my; d=ROTR32(d^a,8u);  c=c+d; b=ROTR32(b^c,7u);

// compress: cv[8] in, block m[16], produces full 16-word output (extended form).
static void blake3_compress(const uint cv[8], const uint m_in[16],
                            uint counter_lo, uint counter_hi, uint block_len, uint flags,
                            uint out[16]) {
    uint v[16];
    for (int i=0;i<8;i++) v[i]=cv[i];
    v[8]=blake3_iv[0]; v[9]=blake3_iv[1]; v[10]=blake3_iv[2]; v[11]=blake3_iv[3];
    v[12]=counter_lo;  v[13]=counter_hi;  v[14]=block_len;    v[15]=flags;
    uint m[16];
    for (int i=0;i<16;i++) m[i]=m_in[i];

    for (int r=0;r<7;r++) {
        G(v[0],v[4],v[8], v[12], m[0], m[1]);
        G(v[1],v[5],v[9], v[13], m[2], m[3]);
        G(v[2],v[6],v[10],v[14], m[4], m[5]);
        G(v[3],v[7],v[11],v[15], m[6], m[7]);
        G(v[0],v[5],v[10],v[15], m[8], m[9]);
        G(v[1],v[6],v[11],v[12], m[10],m[11]);
        G(v[2],v[7],v[8], v[13], m[12],m[13]);
        G(v[3],v[4],v[9], v[14], m[14],m[15]);
        if (r < 6) { // permute message schedule
            uint t[16];
            const int sigma[16]={2,6,3,10,7,0,4,13,1,11,12,5,9,14,15,8};
            for (int i=0;i<16;i++) t[i]=m[sigma[i]];
            for (int i=0;i<16;i++) m[i]=t[i];
        }
    }
    for (int i=0;i<8;i++) { out[i]=v[i]^v[i+8]; out[i+8]=v[i+8]^cv[i]; }
}

// Hash `len` bytes (from a uchar array) into out_words little-endian uints.
// out_words = 16 for 64-byte seed, 8 for 32-byte final. len<=1024 (single chunk).
static void blake3_hash(const uchar* in, uint len, uint out[16], int want_words) {
    uint cv[8];
    for (int i=0;i<8;i++) cv[i]=blake3_iv[i];
    uint nblocks = (len + 63) / 64; if (nblocks==0) nblocks=1;
    uint outbuf[16];
    for (uint b=0; b<nblocks; b++) {
        uint off = b*64;
        uint blen = (len - off) >= 64 ? 64 : (len - off);
        uint m[16];
        for (int w=0; w<16; w++) {
            uint base = off + w*4;
            uint b0 = base+0<len ? in[base+0] : 0;
            uint b1 = base+1<len ? in[base+1] : 0;
            uint b2 = base+2<len ? in[base+2] : 0;
            uint b3 = base+3<len ? in[base+3] : 0;
            m[w] = b0 | (b1<<8) | (b2<<16) | (b3<<24);
        }
        uint flags = 0;
        if (b==0) flags |= CHUNK_START;
        if (b==nblocks-1) flags |= CHUNK_END | ROOT;
        blake3_compress(cv, m, 0u, 0u, blen, flags, outbuf);
        if (b != nblocks-1) { for (int i=0;i<8;i++) cv[i]=outbuf[i]; }
    }
    for (int i=0;i<want_words;i++) out[i]=outbuf[i];
}

// =====================================================================
//  FNV
// =====================================================================
static inline uint fnv1(uint u, uint v) { return (u * FNV_PRIME) ^ v; }

// =====================================================================
//  Dataset item calculation (1024-bit) - mirrors calculate_dataset_item_1024
//  light cache is __global uint* (16 uints per hash512 item).
// =====================================================================

// keccak512 over a 16-uint (64-byte) buffer, little-endian pack to 8 ulong.
static void keccak512_words(uint w[16]) {
    ulong in[8], out[8];
    for (int i=0;i<8;i++) in[i] = (ulong)w[2*i] | ((ulong)w[2*i+1] << 32);
    keccak512_64(out, in);
    for (int i=0;i<8;i++) { w[2*i] = (uint)(out[i] & 0xffffffffUL); w[2*i+1] = (uint)(out[i] >> 32); }
}

// Compute one 512-bit node (16 uints) at node index `nidx` into `mix[16]`.
static void calc_node(__global const uint* cache, uint cache_items, uint nidx, uint mix[16]) {
    uint idx0 = nidx % cache_items;
    for (int i=0;i<16;i++) mix[i] = cache[idx0*16 + i];
    mix[0] ^= nidx;
    keccak512_words(mix);
    for (uint j=0; j<PARENTS; j++) {
        uint t = fnv1(nidx ^ j, mix[j & 15]);
        uint pidx = t % cache_items;
        for (int i=0;i<16;i++) mix[i] = fnv1(mix[i], cache[pidx*16 + i]);
    }
    keccak512_words(mix);
}

// DAG is split across up to 4 buffers (NVIDIA caps a single alloc at ~1/4 VRAM).
// Item i lives in buffer (i / items_per_buf) at local index (i % items_per_buf).

// dag item i (0..dag_items-1) = { node(2i), node(2i+1) }, 32 uints (128 bytes).
__kernel void build_dag(uint start,
                        __global uint* d0, __global uint* d1, __global uint* d2, __global uint* d3,
                        uint items_per_buf, __global const uint* cache,
                        uint dag_items, uint cache_items) {
    uint i = start + get_global_id(0);
    if (i >= dag_items) return;
    uint n0[16], n1[16];
    calc_node(cache, cache_items, 2*i,   n0);
    calc_node(cache, cache_items, 2*i+1, n1);
    uint b = i / items_per_buf, loc = i - b*items_per_buf;
    __global uint* base = d0;
    if (b==1) base=d1; else if (b==2) base=d2; else if (b==3) base=d3;
    __global uint* d = base + (ulong)loc*32;
    for (int k=0;k<16;k++) { d[k]=n0[k]; d[16+k]=n1[k]; }
}

static inline __global const uint* dag_item(uint p, uint items_per_buf,
        __global const uint* d0, __global const uint* d1,
        __global const uint* d2, __global const uint* d3) {
    uint b = p / items_per_buf, loc = p - b*items_per_buf;
    __global const uint* base = d0;
    if (b==1) base=d1; else if (b==2) base=d2; else if (b==3) base=d3;
    return base + (ulong)loc*32;
}

// =====================================================================
//  FDCXHash core (mix loop) + full hash
// =====================================================================

// seed = 16 uints (64-byte BLAKE3 of header). Produces 8-uint (32-byte) mix_hash.
static void fdcx_mix(__global const uint* d0, __global const uint* d1,
                     __global const uint* d2, __global const uint* d3,
                     uint items_per_buf, uint dag_items, const uint seed[16], uint mixhash[8]) {
    // mix1024 = {seed, seed} -> 32 uints
    uint mix[32];
    for (int i=0;i<16;i++) { mix[i]=seed[i]; mix[16+i]=seed[i]; }

    for (uint a=0; a<ACCESSES; a++) {
        uint p0 = mix[0] % dag_items;
        uint p1 = mix[4] % dag_items;
        uint p2 = mix[8] % dag_items;
        __global const uint* f0 = dag_item(p0, items_per_buf, d0,d1,d2,d3);
        __global const uint* f1 = dag_item(p1, items_per_buf, d0,d1,d2,d3);
        __global const uint* f2 = dag_item(p2, items_per_buf, d0,d1,d2,d3);
        uint fetch0[32], fetch1[32], fetch2[32];
        for (int j=0;j<32;j++) {
            fetch0[j]=f0[j];
            fetch1[j]=fnv1(mix[j], f1[j]);
            fetch2[j]=mix[j] ^ f2[j];
        }
        // mix.word64[k] = fetch0*fetch1 + fetch2 (64-bit lanes, k=0..15)
        for (int k=0;k<16;k++) {
            ulong a0 = (ulong)fetch0[2*k] | ((ulong)fetch0[2*k+1]<<32);
            ulong a1 = (ulong)fetch1[2*k] | ((ulong)fetch1[2*k+1]<<32);
            ulong a2 = (ulong)fetch2[2*k] | ((ulong)fetch2[2*k+1]<<32);
            ulong r = a0*a1 + a2;
            mix[2*k]   = (uint)(r & 0xffffffffUL);
            mix[2*k+1] = (uint)(r >> 32);
        }
    }
    // collapse 32 -> 8 words via fnv
    for (int i=0;i<32;i+=4) {
        uint h1 = fnv1(mix[i],   mix[i+1]);
        uint h2 = fnv1(h1,       mix[i+2]);
        uint h3 = fnv1(h2,       mix[i+3]);
        mixhash[i/4] = h3;
    }
}

// Assemble the 80-byte header with `nonce` at bytes 76..79, BLAKE3 -> seed, mix, BLAKE3 final -> out8.
static void fdcx_full_hash(__global const uchar* header80, uint nonce,
                           __global const uint* d0, __global const uint* d1,
                           __global const uint* d2, __global const uint* d3,
                           uint items_per_buf, uint dag_items, uint out8[8]) {
    uchar hdr[80];
    for (int i=0;i<76;i++) hdr[i]=header80[i];
    hdr[76]=(uchar)(nonce & 0xff);
    hdr[77]=(uchar)((nonce>>8)&0xff);
    hdr[78]=(uchar)((nonce>>16)&0xff);
    hdr[79]=(uchar)((nonce>>24)&0xff);

    uint seed[16];
    blake3_hash(hdr, 80, seed, 16);

    uint mixhash[8];
    fdcx_mix(d0,d1,d2,d3, items_per_buf, dag_items, seed, mixhash);

    // final = BLAKE3(seed(64) || mixhash(32)) -> 32 bytes
    uchar fin[96];
    for (int i=0;i<16;i++) { fin[i*4+0]=(uchar)(seed[i]&0xff); fin[i*4+1]=(uchar)((seed[i]>>8)&0xff);
                             fin[i*4+2]=(uchar)((seed[i]>>16)&0xff); fin[i*4+3]=(uchar)((seed[i]>>24)&0xff); }
    for (int i=0;i<8;i++)  { fin[64+i*4+0]=(uchar)(mixhash[i]&0xff); fin[64+i*4+1]=(uchar)((mixhash[i]>>8)&0xff);
                             fin[64+i*4+2]=(uchar)((mixhash[i]>>16)&0xff); fin[64+i*4+3]=(uchar)((mixhash[i]>>24)&0xff); }
    uint out16[16];
    blake3_hash(fin, 96, out16, 8);
    for (int i=0;i<8;i++) out8[i]=out16[i];
}

// =====================================================================
//  Test / search kernels
// =====================================================================

// TEST: BLAKE3(header80 with nonce) -> 64-byte seed. Writes 16 uints for gid 0.
__kernel void test_seed(__global const uchar* header80, uint nonce, __global uint* out) {
    if (get_global_id(0) != 0) return;
    uchar hdr[80];
    for (int i=0;i<76;i++) hdr[i]=header80[i];
    hdr[76]=(uchar)(nonce&0xff); hdr[77]=(uchar)((nonce>>8)&0xff);
    hdr[78]=(uchar)((nonce>>16)&0xff); hdr[79]=(uchar)((nonce>>24)&0xff);
    uint seed[16];
    blake3_hash(hdr, 80, seed, 16);
    for (int i=0;i<16;i++) out[i]=seed[i];
}

// TEST: full FDCXHash of header80+nonce -> 32-byte hash (8 uints) for gid 0.
__kernel void test_hash(__global const uchar* header80, uint nonce,
                        __global const uint* d0, __global const uint* d1,
                        __global const uint* d2, __global const uint* d3,
                        uint items_per_buf, uint dag_items, __global uint* out) {
    if (get_global_id(0) != 0) return;
    uint h[8];
    fdcx_full_hash(header80, nonce, d0,d1,d2,d3, items_per_buf, dag_items, h);
    for (int i=0;i<8;i++) out[i]=h[i];
}

// SEARCH: nonce = start + gid; if hash (as big-endian 256-bit) <= target -> record.
// target passed as top 64 bits (big-endian) for the GPU pre-filter; host re-checks full 256-bit.
// out[0]=count, out[1..]=winning nonces.
__kernel void search(uint start_nonce, __global const uchar* header80,
                     __global const uint* d0, __global const uint* d1,
                     __global const uint* d2, __global const uint* d3,
                     uint items_per_buf, uint dag_items,
                     ulong target_top, __global uint* out) {
    uint nonce = start_nonce + get_global_id(0);
    uint h[8];
    fdcx_full_hash(header80, nonce, d0,d1,d2,d3, items_per_buf, dag_items, h);
    // PoW hash is compared big-endian; top 8 bytes = last two words (h[7],h[6]) as BE.
    // h is little-endian words of the 32-byte output; byte0 = h[0]&0xff is the most-significant
    // for Bitcoin-style (hash interpreted little-endian as a 256-bit number => low bytes first).
    // We compare the full number: top 64 bits (most significant) = bytes 31..24 => words h[7],h[6] swapped.
    ulong top = ((ulong)as_uchar4(h[7]).s3<<56)|((ulong)as_uchar4(h[7]).s2<<48)
              | ((ulong)as_uchar4(h[7]).s1<<40)|((ulong)as_uchar4(h[7]).s0<<32)
              | ((ulong)as_uchar4(h[6]).s3<<24)|((ulong)as_uchar4(h[6]).s2<<16)
              | ((ulong)as_uchar4(h[6]).s1<<8) |((ulong)as_uchar4(h[6]).s0);
    if (top <= target_top) {
        uint slot = atomic_inc(&out[0]);
        if (slot < 15) out[1+slot] = nonce;
    }
}

// =====================================================================
//  Cooperative path: COOP threads share one hash (coalesced quarter-item reads).
//  Each lane owns 8 uints (one 256-bit quarter) of the 1024-bit mix; only the 3
//  round indices, the seed and the final collapse cross lanes via __local.
// =====================================================================
#ifndef COOP
#define COOP 4
#endif
#define COOP_MAX_SLOTS 64  // local size = COOP * slots, slots <= 64  (=> local <= 256)

// out8 is valid on lane 0 only. Lseed[slot*16+i], Lp[slot*3+i], Lmh[slot*8+i].
static void fdcx_full_hash_coop(
        __global const uchar* header80, uint nonce,
        __global const uint* d0, __global const uint* d1,
        __global const uint* d2, __global const uint* d3,
        uint items_per_buf, uint dag_items, uint lane, uint slot,
        __local uint* Lseed, __local uint* Lp, __local uint* Lmh, uint out8[8]) {
    // lane 0: seed = BLAKE3(header80 with nonce at 76..79)
    if (lane == 0) {
        uchar hdr[80];
        for (int i=0;i<76;i++) hdr[i]=header80[i];
        hdr[76]=(uchar)(nonce&0xff); hdr[77]=(uchar)((nonce>>8)&0xff);
        hdr[78]=(uchar)((nonce>>16)&0xff); hdr[79]=(uchar)((nonce>>24)&0xff);
        uint seed[16];
        blake3_hash(hdr, 80, seed, 16);
        for (int i=0;i<16;i++) Lseed[slot*16+i]=seed[i];
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    // mix1024 = {seed,seed}; lane owns mix[8*lane .. 8*lane+7] = seed[(8*lane+j)&15]
    uint m[8];
    for (int j=0;j<8;j++) m[j] = Lseed[slot*16 + ((8*lane+j)&15)];

    for (uint a=0; a<ACCESSES; a++) {
        // indices from global mix[0],mix[4] (lane 0) and mix[8] (lane 1)
        if (lane==0) { Lp[slot*3+0]=m[0]; Lp[slot*3+1]=m[4]; }
        if (lane==1) { Lp[slot*3+2]=m[0]; }
        barrier(CLK_LOCAL_MEM_FENCE);
        uint p0 = Lp[slot*3+0] % dag_items;
        uint p1 = Lp[slot*3+1] % dag_items;
        uint p2 = Lp[slot*3+2] % dag_items;
        barrier(CLK_LOCAL_MEM_FENCE);
        __global const uint* f0 = dag_item(p0, items_per_buf, d0,d1,d2,d3) + 8*lane;
        __global const uint* f1 = dag_item(p1, items_per_buf, d0,d1,d2,d3) + 8*lane;
        __global const uint* f2 = dag_item(p2, items_per_buf, d0,d1,d2,d3) + 8*lane;
        uint F0[8],F1[8],F2[8];
        for (int j=0;j<8;j++) { F0[j]=f0[j]; F1[j]=fnv1(m[j],f1[j]); F2[j]=m[j]^f2[j]; }
        for (int mm=0;mm<4;mm++) {
            ulong a0=(ulong)F0[2*mm]|((ulong)F0[2*mm+1]<<32);
            ulong a1=(ulong)F1[2*mm]|((ulong)F1[2*mm+1]<<32);
            ulong a2=(ulong)F2[2*mm]|((ulong)F2[2*mm+1]<<32);
            ulong r=a0*a1+a2;
            m[2*mm]=(uint)(r&0xffffffffUL); m[2*mm+1]=(uint)(r>>32);
        }
    }
    // collapse: lane L owns groups 2L (m[0..3]) and 2L+1 (m[4..7])
    uint h1=fnv1(m[0],m[1]); h1=fnv1(h1,m[2]); Lmh[slot*8+2*lane]  =fnv1(h1,m[3]);
    uint g1=fnv1(m[4],m[5]); g1=fnv1(g1,m[6]); Lmh[slot*8+2*lane+1]=fnv1(g1,m[7]);
    barrier(CLK_LOCAL_MEM_FENCE);

    if (lane==0) {
        uchar fin[96];
        for (int i=0;i<16;i++){ uint s=Lseed[slot*16+i];
            fin[i*4+0]=(uchar)(s&0xff); fin[i*4+1]=(uchar)((s>>8)&0xff);
            fin[i*4+2]=(uchar)((s>>16)&0xff); fin[i*4+3]=(uchar)((s>>24)&0xff); }
        for (int i=0;i<8;i++){ uint mh=Lmh[slot*8+i];
            fin[64+i*4+0]=(uchar)(mh&0xff); fin[64+i*4+1]=(uchar)((mh>>8)&0xff);
            fin[64+i*4+2]=(uchar)((mh>>16)&0xff); fin[64+i*4+3]=(uchar)((mh>>24)&0xff); }
        uint out16[16];
        blake3_hash(fin, 96, out16, 8);
        for (int i=0;i<8;i++) out8[i]=out16[i];
    }
}

// TEST (coop): launch global = local = COOP (one hash group) so no thread diverges at a barrier.
__kernel void test_hash_coop(__global const uchar* header80, uint nonce,
                        __global const uint* d0, __global const uint* d1,
                        __global const uint* d2, __global const uint* d3,
                        uint items_per_buf, uint dag_items, __global uint* out) {
    uint lane = get_local_id(0) % COOP;
    uint slot = get_local_id(0) / COOP;
    __local uint Lseed[COOP_MAX_SLOTS*16];
    __local uint Lp[COOP_MAX_SLOTS*3];
    __local uint Lmh[COOP_MAX_SLOTS*8];
    uint h[8];
    fdcx_full_hash_coop(header80, nonce, d0,d1,d2,d3, items_per_buf, dag_items,
                        lane, slot, Lseed, Lp, Lmh, h);
    if (lane==0) for (int i=0;i<8;i++) out[i]=h[i];
}

// SEARCH (coop): global size = nonces * COOP, local a multiple of COOP. nonce = start + gid/COOP.
__kernel void search_coop(uint start_nonce, __global const uchar* header80,
                     __global const uint* d0, __global const uint* d1,
                     __global const uint* d2, __global const uint* d3,
                     uint items_per_buf, uint dag_items,
                     ulong target_top, __global uint* out) {
    uint lane = get_local_id(0) % COOP;
    uint slot = get_local_id(0) / COOP;
    uint nonce = start_nonce + (get_global_id(0) / COOP);
    __local uint Lseed[COOP_MAX_SLOTS*16];
    __local uint Lp[COOP_MAX_SLOTS*3];
    __local uint Lmh[COOP_MAX_SLOTS*8];
    uint h[8];
    fdcx_full_hash_coop(header80, nonce, d0,d1,d2,d3, items_per_buf, dag_items,
                        lane, slot, Lseed, Lp, Lmh, h);
    if (lane==0) {
        ulong top = ((ulong)as_uchar4(h[7]).s3<<56)|((ulong)as_uchar4(h[7]).s2<<48)
                  | ((ulong)as_uchar4(h[7]).s1<<40)|((ulong)as_uchar4(h[7]).s0<<32)
                  | ((ulong)as_uchar4(h[6]).s3<<24)|((ulong)as_uchar4(h[6]).s2<<16)
                  | ((ulong)as_uchar4(h[6]).s1<<8) |((ulong)as_uchar4(h[6]).s0);
        if (top <= target_top) {
            uint s = atomic_inc(&out[0]);
            if (s < 15) out[1+s] = nonce;
        }
    }
}
