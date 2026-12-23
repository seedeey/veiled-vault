// SIMD multi-nonce BSF-1 engines. AVX2: bsf1_eval8 (8 nonces).
// AVX-512 (only when compiled with -mavx512f etc): bsf1_eval16 (16 nonces).
// Dict stored transposed D[entry][k] = vector over lanes; gathers for
// data-dependent lookups. Scratch must be 32B (eval8) / 64B (eval16) aligned.
#pragma once
#include <immintrin.h>
#include <string.h>
#include "bsf1.h"

// ---------------- AVX2, 8 lanes ----------------
typedef struct { __m256i D[512][16]; } bsf1_scratch8;

#define QR8(a,b,c,d) do{ \
  x[a]=_mm256_add_epi32(x[a],x[b]); x[d]=_mm256_xor_si256(x[d],x[a]); \
  x[d]=_mm256_or_si256(_mm256_slli_epi32(x[d],16),_mm256_srli_epi32(x[d],16)); \
  x[c]=_mm256_add_epi32(x[c],x[d]); x[b]=_mm256_xor_si256(x[b],x[c]); \
  x[b]=_mm256_or_si256(_mm256_slli_epi32(x[b],12),_mm256_srli_epi32(x[b],20)); \
  x[a]=_mm256_add_epi32(x[a],x[b]); x[d]=_mm256_xor_si256(x[d],x[a]); \
  x[d]=_mm256_or_si256(_mm256_slli_epi32(x[d],8),_mm256_srli_epi32(x[d],24)); \
  x[c]=_mm256_add_epi32(x[c],x[d]); x[b]=_mm256_xor_si256(x[b],x[c]); \
  x[b]=_mm256_or_si256(_mm256_slli_epi32(x[b],7),_mm256_srli_epi32(x[b],25)); }while(0)

static inline void chacha4_8(__m256i x[16]){
  __m256i in[16]; for(int k=0;k<16;k++) in[k]=x[k];
  for(int dr=0;dr<2;dr++){
    QR8(0,4,8,12); QR8(1,5,9,13); QR8(2,6,10,14); QR8(3,7,11,15);
    QR8(0,5,10,15); QR8(1,6,11,12); QR8(2,7,8,13); QR8(3,4,9,14);
  }
  for(int k=0;k<16;k++) x[k]=_mm256_add_epi32(x[k],in[k]);
}

// gather D[entry_l][k] for all k into out[16]; D as u32 array, entry stride 128 u32
static inline void gather_dict8(const uint32_t*D, __m256i entry, __m256i lane, __m256i out[16]){
  __m256i base=_mm256_add_epi32(_mm256_slli_epi32(entry,7),lane); // entry*128+lane
  for(int k=0;k<16;k++)
    out[k]=_mm256_i32gather_epi32((const int*)D,_mm256_add_epi32(base,_mm256_set1_epi32(k*8)),4);
}
static inline void gather_frame8(const uint32_t*F, __m256i entry, __m256i out[16]){
  // frame scalar layout: entry*16+k, same k for all lanes but entry differs:
  // element = F[entry_l*16 + k]
  __m256i base=_mm256_slli_epi32(entry,4);
  for(int k=0;k<16;k++)
    out[k]=_mm256_i32gather_epi32((const int*)F,_mm256_add_epi32(base,_mm256_set1_epi32(k)),4);
}

static void bsf1_eval8(const uint32_t seed[8], const uint32_t*frame, uint32_t base,
                  uint32_t out[8], bsf1_scratch8*sc){
  const __m256i lane=_mm256_setr_epi32(0,1,2,3,4,5,6,7);
  __m256i nonce=_mm256_add_epi32(_mm256_set1_epi32((int)base),lane);
  __m256i x[16];
  x[0]=_mm256_set1_epi32(0x61707865); x[1]=_mm256_set1_epi32(0x3320646e);
  x[2]=_mm256_set1_epi32(0x79622d32); x[3]=_mm256_set1_epi32(0x6b206574);
  for(int i=0;i<8;i++) x[4+i]=_mm256_set1_epi32((int)seed[i]);
  x[12]=nonce;
  x[13]=_mm256_xor_si256(nonce,_mm256_set1_epi32(0x9e3779b9));
  x[14]=_mm256_xor_si256(_mm256_set1_epi32((int)seed[0]),nonce);
  x[15]=_mm256_set1_epi32(0x494e4b31);
  chacha4_8(x);
  __m256i fentry=_mm256_and_si256(x[4],_mm256_set1_epi32(255));
  __m256i fv[16]; gather_frame8(frame,fentry,fv);
  for(int k=0;k<16;k++) x[k]=_mm256_xor_si256(x[k],fv[k]);
  chacha4_8(x);
  for(int k=0;k<16;k++) sc->D[0][k]=x[k];

  const uint32_t*Draw=(const uint32_t*)sc->D;
  for(int i=1;i<512;i++){
    __m256i prev0=sc->D[i-1][0], prev4=sc->D[i-1][4];
    // j = prev0 % i  (scalar per lane; i not power of two)
    uint32_t p0[8],p4[8];
    _mm256_storeu_si256((__m256i*)p0,prev0);
    _mm256_storeu_si256((__m256i*)p4,prev4);
    uint32_t jarr[8],farr[8];
    for(int l=0;l<8;l++){ jarr[l]=p0[l]%(uint32_t)i; farr[l]=(p4[l]^(uint32_t)i)&255; }
    __m256i jv=_mm256_loadu_si256((const __m256i*)jarr);
    __m256i frv=_mm256_loadu_si256((const __m256i*)farr);
    __m256i jw[16],fw[16];
    gather_dict8(Draw,jv,lane,jw);
    gather_frame8(frame,frv,fw);
    for(int k=0;k<16;k++)
      x[k]=_mm256_xor_si256(_mm256_xor_si256(sc->D[i-1][k],jw[k]),fw[k]);
    chacha4_8(x);
    for(int k=0;k<16;k++) sc->D[i][k]=x[k];
  }
  __m256i acc[16];
  for(int k=0;k<16;k++) acc[k]=sc->D[511][k];
  for(int r=0;r<512;r++){
    __m256i idx=_mm256_and_si256(acc[0],_mm256_set1_epi32(511));
    __m256i a4=acc[4];
    __m256i partner=_mm256_and_si256(
      _mm256_xor_si256(_mm256_or_si256(_mm256_srli_epi32(a4,7),_mm256_slli_epi32(a4,25)),
                       _mm256_set1_epi32(r)),_mm256_set1_epi32(255));
    __m256i dw[16],fw[16],mw[16];
    gather_dict8(Draw,idx,lane,dw);
    gather_frame8(frame,partner,fw);
    for(int k=0;k<16;k++)
      x[k]=_mm256_xor_si256(_mm256_xor_si256(acc[k],dw[k]),fw[k]);
    chacha4_8(x); // x = folded
    __m256i mixoff=_mm256_and_si256(
      _mm256_xor_si256(_mm256_xor_si256(idx,_mm256_set1_epi32(256)),partner),
      _mm256_set1_epi32(511));
    gather_dict8(Draw,mixoff,lane,mw);
    // scatter D[idx_l][k][l] = folded[k][l] ^ mw[(k+5)&15][l]
    uint32_t idxa[8]; _mm256_storeu_si256((__m256i*)idxa,idx);
    uint32_t tmp[16][8], mtmp[16][8];
    for(int k=0;k<16;k++){
      _mm256_storeu_si256((__m256i*)tmp[k],x[k]);
      _mm256_storeu_si256((__m256i*)mtmp[k],mw[k]);
    }
    uint32_t*DrawW=(uint32_t*)sc->D;
    for(int l=0;l<8;l++){
      uint32_t*dst=DrawW+idxa[l]*128+l;
      for(int k=0;k<16;k++) dst[k*8]=tmp[k][l]^mtmp[(k+5)&15][l];
    }
    for(int k=0;k<16;k++) acc[k]=x[k];
  }
  // Blake seal per lane (scalar)
  uint32_t acca[16][8];
  for(int k=0;k<16;k++) _mm256_storeu_si256((__m256i*)acca[k],acc[k]);
  for(int l=0;l<8;l++){
    uint32_t a[16]; for(int k=0;k<16;k++) a[k]=acca[k][l];
    uint32_t h[8]; memcpy(h,BSF1_BLAKE_IV,32); h[0]^=0x01010020u;
    bsf1_blake_compress(h,a,64,0);
    uint32_t tail[16];
    const uint32_t*Drow=(const uint32_t*)sc->D+((a[15]&511)*128)+l;
    for(int k=0;k<16;k++) tail[k]=Drow[k*8];
    bsf1_blake_compress(h,tail,128,1);
    uint32_t w=h[0];
    out[l]=((w&0xff)<<24)|(((w>>8)&0xff)<<16)|(((w>>16)&0xff)<<8)|((w>>24)&0xff);
  }
}

#ifdef __AVX512F__
// ---------------- AVX-512, 16 lanes ----------------
typedef struct { __m512i D[512][16]; } bsf1_scratch16;
#define QR16(a,b,c,d) do{ \
  x[a]=_mm512_add_epi32(x[a],x[b]); x[d]=_mm512_xor_si512(x[d],x[a]); \
  x[d]=_mm512_rol_epi32(x[d],16); \
  x[c]=_mm512_add_epi32(x[c],x[d]); x[b]=_mm512_xor_si512(x[b],x[c]); \
  x[b]=_mm512_rol_epi32(x[b],12); \
  x[a]=_mm512_add_epi32(x[a],x[b]); x[d]=_mm512_xor_si512(x[d],x[a]); \
  x[d]=_mm512_rol_epi32(x[d],8); \
  x[c]=_mm512_add_epi32(x[c],x[d]); x[b]=_mm512_xor_si512(x[b],x[c]); \
  x[b]=_mm512_rol_epi32(x[b],7); }while(0)
static inline void chacha4_16(__m512i x[16]){
  __m512i in[16]; for(int k=0;k<16;k++) in[k]=x[k];
  for(int dr=0;dr<2;dr++){
    QR16(0,4,8,12); QR16(1,5,9,13); QR16(2,6,10,14); QR16(3,7,11,15);
    QR16(0,5,10,15); QR16(1,6,11,12); QR16(2,7,8,13); QR16(3,4,9,14);
  }
  for(int k=0;k<16;k++) x[k]=_mm512_add_epi32(x[k],in[k]);
}
static inline void gather_dict16(const uint32_t*D, __m512i entry, __m512i lane, __m512i out[16]){
  __m512i base=_mm512_add_epi32(_mm512_slli_epi32(entry,8),lane); // entry*256+lane
  for(int k=0;k<16;k++)
    out[k]=_mm512_i32gather_epi32(_mm512_add_epi32(base,_mm512_set1_epi32(k*16)),D,4);
}
static inline void gather_frame16(const uint32_t*F, __m512i entry, __m512i out[16]){
  __m512i base=_mm512_slli_epi32(entry,4);
  for(int k=0;k<16;k++)
    out[k]=_mm512_i32gather_epi32(_mm512_add_epi32(base,_mm512_set1_epi32(k)),F,4);
}
static void bsf1_eval16(const uint32_t seed[8], const uint32_t*frame, uint32_t base,
                   uint32_t out[16], bsf1_scratch16*sc){
  const __m512i lane=_mm512_setr_epi32(0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15);
  __m512i nonce=_mm512_add_epi32(_mm512_set1_epi32((int)base),lane);
  __m512i x[16];
  x[0]=_mm512_set1_epi32(0x61707865); x[1]=_mm512_set1_epi32(0x3320646e);
  x[2]=_mm512_set1_epi32(0x79622d32); x[3]=_mm512_set1_epi32(0x6b206574);
  for(int i=0;i<8;i++) x[4+i]=_mm512_set1_epi32((int)seed[i]);
  x[12]=nonce;
  x[13]=_mm512_xor_si512(nonce,_mm512_set1_epi32(0x9e3779b9));
  x[14]=_mm512_xor_si512(_mm512_set1_epi32((int)seed[0]),nonce);
  x[15]=_mm512_set1_epi32(0x494e4b31);
  chacha4_16(x);
  __m512i fv[16];
  gather_frame16(frame,_mm512_and_si512(x[4],_mm512_set1_epi32(255)),fv);
  for(int k=0;k<16;k++) x[k]=_mm512_xor_si512(x[k],fv[k]);
  chacha4_16(x);
  for(int k=0;k<16;k++) sc->D[0][k]=x[k];
  const uint32_t*Draw=(const uint32_t*)sc->D;
  for(int i=1;i<512;i++){
    uint32_t p0[16],p4[16],jarr[16],farr[16];
    _mm512_storeu_si512(p0,sc->D[i-1][0]);
    _mm512_storeu_si512(p4,sc->D[i-1][4]);
    for(int l=0;l<16;l++){ jarr[l]=p0[l]%(uint32_t)i; farr[l]=(p4[l]^(uint32_t)i)&255; }
    __m512i jw[16],fw[16];
    gather_dict16(Draw,_mm512_loadu_si512(jarr),lane,jw);
    gather_frame16(frame,_mm512_loadu_si512(farr),fw);
    for(int k=0;k<16;k++)
      x[k]=_mm512_xor_si512(_mm512_xor_si512(sc->D[i-1][k],jw[k]),fw[k]);
    chacha4_16(x);
    for(int k=0;k<16;k++) sc->D[i][k]=x[k];
  }
  __m512i acc[16];
  for(int k=0;k<16;k++) acc[k]=sc->D[511][k];
  for(int r=0;r<512;r++){
    __m512i idx=_mm512_and_si512(acc[0],_mm512_set1_epi32(511));
    __m512i partner=_mm512_and_si512(
      _mm512_xor_si512(_mm512_ror_epi32(acc[4],7),_mm512_set1_epi32(r)),
      _mm512_set1_epi32(255));
    __m512i dw[16],fw[16],mw[16];
    gather_dict16(Draw,idx,lane,dw);
    gather_frame16(frame,partner,fw);
    for(int k=0;k<16;k++)
      x[k]=_mm512_xor_si512(_mm512_xor_si512(acc[k],dw[k]),fw[k]);
    chacha4_16(x);
    __m512i mixoff=_mm512_and_si512(
      _mm512_xor_si512(_mm512_xor_si512(idx,_mm512_set1_epi32(256)),partner),
      _mm512_set1_epi32(511));
    gather_dict16(Draw,mixoff,lane,mw);
    __m512i baseoff=_mm512_add_epi32(_mm512_slli_epi32(idx,8),lane);
    for(int k=0;k<16;k++){
      __m512i val=_mm512_xor_si512(x[k],mw[(k+5)&15]);
      _mm512_i32scatter_epi32((uint32_t*)sc->D,
        _mm512_add_epi32(baseoff,_mm512_set1_epi32(k*16)),val,4);
    }
    for(int k=0;k<16;k++) acc[k]=x[k];
  }
  uint32_t acca[16][16];
  for(int k=0;k<16;k++) _mm512_storeu_si512(acca[k],acc[k]);
  for(int l=0;l<16;l++){
    uint32_t a[16]; for(int k=0;k<16;k++) a[k]=acca[k][l];
    uint32_t h[8]; memcpy(h,BSF1_BLAKE_IV,32); h[0]^=0x01010020u;
    bsf1_blake_compress(h,a,64,0);
    uint32_t tail[16];
    const uint32_t*Drow=(const uint32_t*)sc->D+((a[15]&511)*256)+l;
    for(int k=0;k<16;k++) tail[k]=Drow[k*16];
    bsf1_blake_compress(h,tail,128,1);
    uint32_t w=h[0];
    out[l]=((w&0xff)<<24)|(((w>>8)&0xff)<<16)|(((w>>16)&0xff)<<8)|((w>>24)&0xff);
  }
}
#endif

