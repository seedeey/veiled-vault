// BSF-1 core, bit-for-bit port of official JS miner (ink20-cli/src/cli.mjs).
// Scalar reference implementation; used by miner.c and as CPU reference for CUDA.
#pragma once
#include <stdint.h>
#include <string.h>

static const uint32_t BSF1_BLAKE_IV[8] = {
  0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
  0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
static const uint8_t BSF1_SIGMA[160] = {
  0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,
  14,10,4,8,9,15,13,6,1,12,0,2,11,7,5,3,
  11,8,12,0,5,2,15,13,10,14,3,6,7,1,9,4,
  7,9,3,1,13,12,11,14,2,6,5,10,4,0,15,8,
  9,0,5,7,2,4,10,15,14,1,11,12,6,8,3,13,
  2,12,6,10,0,11,8,3,4,13,7,5,15,14,1,9,
  12,5,1,15,14,13,4,10,0,7,6,3,9,2,8,11,
  13,11,7,14,12,1,3,9,5,0,15,4,8,6,2,10,
  6,15,14,9,11,3,0,8,12,2,13,7,1,4,10,5,
  10,2,8,4,7,6,1,5,15,11,9,14,3,12,13,0};
static const uint32_t BSF1_EVM_SEED[8] = {
  0x60806040u,0x52348015u,0x61001057u,0x600080fdu,
  0x50600436u,0x10610041u,0x57600035u,0x60e01c80u};

#define BSF1_ROTR(x,n) (((x)>>(n))|((x)<<(32-(n))))
#define BSF1_ROTL(x,n) (((x)<<(n))|((x)>>(32-(n))))

static inline void bsf1_blake_compress(uint32_t h[8], const uint32_t m[16], uint32_t tlow, int last){
  uint32_t v[16];
  for(int i=0;i<8;i++){ v[i]=h[i]; v[i+8]=BSF1_BLAKE_IV[i]; }
  v[12]^=tlow; if(last) v[14]^=0xffffffffu;
#define BG(a,b,c,d,mx,my) do{ \
  v[a]=v[a]+v[b]+(mx); v[d]=BSF1_ROTR(v[d]^v[a],16); \
  v[c]=v[c]+v[d];      v[b]=BSF1_ROTR(v[b]^v[c],12); \
  v[a]=v[a]+v[b]+(my); v[d]=BSF1_ROTR(v[d]^v[a],8);  \
  v[c]=v[c]+v[d];      v[b]=BSF1_ROTR(v[b]^v[c],7); }while(0)
  for(int r=0;r<10;r++){
    const uint8_t*s=BSF1_SIGMA+(r<<4);
    BG(0,4,8,12, m[s[0]],m[s[1]]);  BG(1,5,9,13, m[s[2]],m[s[3]]);
    BG(2,6,10,14,m[s[4]],m[s[5]]);  BG(3,7,11,15,m[s[6]],m[s[7]]);
    BG(0,5,10,15,m[s[8]],m[s[9]]);  BG(1,6,11,12,m[s[10]],m[s[11]]);
    BG(2,7,8,13, m[s[12]],m[s[13]]);BG(3,4,9,14, m[s[14]],m[s[15]]);
  }
#undef BG
  for(int i=0;i<8;i++) h[i]^=v[i]^v[i+8];
}

static inline void bsf1_blake2s_words(const uint8_t*in, uint32_t len, uint32_t out[8]){
  uint32_t h[8]; memcpy(h,BSF1_BLAKE_IV,32); h[0]^=0x01010020u;
  uint32_t off=0;
  while(len-off>64){
    uint32_t m[16]; memcpy(m,in+off,64); off+=64;
    bsf1_blake_compress(h,m,off,0);
  }
  uint8_t block[64]={0}; memcpy(block,in+off,len-off);
  uint32_t m[16]; memcpy(m,block,64);
  bsf1_blake_compress(h,m,len,1);
  memcpy(out,h,32);
}

#define BQR(a,b,c,d) do{ \
  x##a+=x##b; x##d^=x##a; x##d=BSF1_ROTL(x##d,16); \
  x##c+=x##d; x##b^=x##c; x##b=BSF1_ROTL(x##b,12); \
  x##a+=x##b; x##d^=x##a; x##d=BSF1_ROTL(x##d,8);  \
  x##c+=x##d; x##b^=x##c; x##b=BSF1_ROTL(x##b,7); }while(0)

// ChaCha4 permute: out = permute(in) + in. in/out may alias.
static inline void bsf1_chacha4(const uint32_t* inp, uint32_t* out){
  uint32_t i0=inp[0],i1=inp[1],i2=inp[2],i3=inp[3],i4=inp[4],i5=inp[5],i6=inp[6],i7=inp[7];
  uint32_t i8=inp[8],i9=inp[9],i10=inp[10],i11=inp[11],i12=inp[12],i13=inp[13],i14=inp[14],i15=inp[15];
  uint32_t x0=i0,x1=i1,x2=i2,x3=i3,x4=i4,x5=i5,x6=i6,x7=i7;
  uint32_t x8=i8,x9=i9,x10=i10,x11=i11,x12=i12,x13=i13,x14=i14,x15=i15;
  for(int dr=0;dr<2;dr++){
    BQR(0,4,8,12); BQR(1,5,9,13); BQR(2,6,10,14); BQR(3,7,11,15);
    BQR(0,5,10,15); BQR(1,6,11,12); BQR(2,7,8,13); BQR(3,4,9,14);
  }
  out[0]=x0+i0; out[1]=x1+i1; out[2]=x2+i2; out[3]=x3+i3;
  out[4]=x4+i4; out[5]=x5+i5; out[6]=x6+i6; out[7]=x7+i7;
  out[8]=x8+i8; out[9]=x9+i9; out[10]=x10+i10; out[11]=x11+i11;
  out[12]=x12+i12; out[13]=x13+i13; out[14]=x14+i14; out[15]=x15+i15;
}

// Context construction (mirrors computeSeedWords / buildFrame).
static inline int bsf1_hexbytes(const char*hex, uint8_t*out, int n){
  if(hex[0]=='0'&&(hex[1]=='x'||hex[1]=='X')) hex+=2;
  for(int i=0;i<n;i++){
    unsigned v; char c1=hex[2*i],c2=hex[2*i+1];
    if(!c1||!c2) return -1;
    v=0;
    for(int j=0;j<2;j++){ char c=j?c2:c1; v<<=4;
      if(c>='0'&&c<='9')v|=c-'0'; else if(c>='a'&&c<='f')v|=c-'a'+10;
      else if(c>='A'&&c<='F')v|=c-'A'+10; else return -1; }
    out[i]=(uint8_t)v;
  }
  return 0;
}
static inline void bsf1_w64le(uint8_t*buf,int off,uint64_t v){
  for(int i=0;i<8;i++){ buf[off+i]=v&0xff; v>>=8; }
}
static inline int bsf1_seed_words(uint64_t chainId,const char*deployTx,const char*deployBlock,
    const char*anchorBlock,const char*miner,uint64_t seq,uint32_t seed[8]){
  uint8_t buf[144]={0};
  memcpy(buf,"INK-20:BSF1\0",12);
  bsf1_w64le(buf,12,chainId);
  if(bsf1_hexbytes(deployTx,buf+20,32))return -1;
  if(bsf1_hexbytes(deployBlock,buf+52,32))return -1;
  if(bsf1_hexbytes(anchorBlock,buf+84,32))return -1;
  if(bsf1_hexbytes(miner,buf+116,20))return -1;
  bsf1_w64le(buf,136,seq);
  bsf1_blake2s_words(buf,144,seed);
  return 0;
}
static inline int bsf1_build_frame(const char*deployBlock,const char*anchorBlock,uint32_t*frame){
  uint8_t pre[76]={0};
  memcpy(pre,"INK-20:FRAME",12);
  if(bsf1_hexbytes(deployBlock,pre+12,32))return -1;
  if(bsf1_hexbytes(anchorBlock,pre+44,32))return -1;
  uint32_t seed[8]; bsf1_blake2s_words(pre,76,seed);
  uint32_t tmp[16];
  for(int i=0;i<8;i++){ tmp[i]=seed[i]; tmp[i+8]=BSF1_EVM_SEED[i]; }
  bsf1_chacha4(tmp,frame);
  for(int m=1;m<256;m++){
    const uint32_t*prev=frame+((m-1)<<4);
    uint32_t base=(uint32_t)(m*0x9e3779b9u);
    for(int k=0;k<16;k++) tmp[k]=prev[k]^(base+k);
    bsf1_chacha4(tmp,frame+(m<<4));
  }
  return 0;
}

// Per-thread scratch: dict 512x16 u32 (32KB).
typedef struct { uint32_t dict[512*16]; } bsf1_scratch;

static inline uint32_t bsf1_eval(const uint32_t seed[8], const uint32_t*__restrict__ frame,
                                 uint32_t n, bsf1_scratch*__restrict__ sc){
  uint32_t*__restrict__ dict=sc->dict;
  uint32_t s[16], mix[16], acc[16], folded[16];
  s[0]=0x61707865u; s[1]=0x3320646eu; s[2]=0x79622d32u; s[3]=0x6b206574u;
  for(int i=0;i<8;i++) s[4+i]=seed[i];
  s[12]=n; s[13]=n^0x9e3779b9u; s[14]=seed[0]^n; s[15]=0x494e4b31u;
  bsf1_chacha4(s,s);

  const uint32_t* f=frame+((s[4]&255)<<4);
  for(int k=0;k<16;k++) mix[k]=s[k]^f[k];
  bsf1_chacha4(mix,dict);

  for(int i=1;i<512;i++){
    const uint32_t*prev=dict+((i-1)<<4);
    const uint32_t*j=dict+((prev[0]%(uint32_t)i)<<4);
    const uint32_t*fr=frame+(((prev[4]^(uint32_t)i)&255)<<4);
    for(int k=0;k<16;k++) mix[k]=prev[k]^j[k]^fr[k];
    bsf1_chacha4(mix,dict+(i<<4));
  }
  memcpy(acc,dict+(511<<4),64);

  for(int r=0;r<512;r++){
    uint32_t idx=acc[0]&511;
    uint32_t a4=acc[4];
    uint32_t partner=(BSF1_ROTR(a4,7)^(uint32_t)r)&255;
    const uint32_t*d=dict+(idx<<4);
    const uint32_t*fr=frame+(partner<<4);
    for(int k=0;k<16;k++) mix[k]=acc[k]^d[k]^fr[k];
    bsf1_chacha4(mix,folded);
    const uint32_t*mo=dict+(((idx^256^partner)&511)<<4);
    uint32_t*dst=dict+(idx<<4);
    for(int k=0;k<16;k++){ dst[k]=folded[k]^mo[(k+5)&15]; acc[k]=folded[k]; }
  }

  uint32_t h[8]; memcpy(h,BSF1_BLAKE_IV,32); h[0]^=0x01010020u;
  bsf1_blake_compress(h,acc,64,0);
  bsf1_blake_compress(h,dict+((acc[15]&511)<<4),128,1);
  uint32_t w=h[0];
  return ((w&0xff)<<24)|(((w>>8)&0xff)<<16)|(((w>>16)&0xff)<<8)|((w>>24)&0xff);
}
