// MineOnChain share miner: keccak256(seed32 | egg u64 BE | nonce u64 BE) < target
// Usage: miner <seed_hex> <egg_id> <target_hex> <want_shares> <start_nonce> <threads>
// Prints one 16-hex nonce per line, then "HASHES <n> MS <ms>".
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>

static const uint64_t RC[24] = {
 0x0000000000000001ULL,0x0000000000008082ULL,0x800000000000808aULL,0x8000000080008000ULL,
 0x000000000000808bULL,0x0000000080000001ULL,0x8000000080008081ULL,0x8000000000008009ULL,
 0x000000000000008aULL,0x0000000000000088ULL,0x0000000080008009ULL,0x000000008000000aULL,
 0x000000008000808bULL,0x800000000000008bULL,0x8000000000008089ULL,0x8000000000008003ULL,
 0x8000000000008002ULL,0x8000000000000080ULL,0x000000000000800aULL,0x800000008000000aULL,
 0x8000000080008081ULL,0x8000000000008080ULL,0x0000000080000001ULL,0x8000000080008008ULL};
static const int RHO[25] = {0,1,62,28,27,36,44,6,55,20,3,10,43,25,39,41,45,15,21,8,18,2,61,56,14};
static const int PI[25]  = {0,10,20,5,15,16,1,11,21,6,7,17,2,12,22,23,8,18,3,13,14,24,9,19,4};
// PI[dest] = source lane index for rho/pi step (standard keccak pi mapping)

static inline uint64_t rol(uint64_t x,int n){ return n? (x<<n)|(x>>(64-n)) : x; }

static inline void keccakf(uint64_t s[25]){
  for(int round=0; round<24; round++){
    uint64_t c[5], d[5], b[25];
    for(int x=0;x<5;x++) c[x]=s[x]^s[x+5]^s[x+10]^s[x+15]^s[x+20];
    for(int x=0;x<5;x++) d[x]=c[(x+4)%5]^rol(c[(x+1)%5],1);
    for(int x=0;x<5;x++) for(int y=0;y<5;y++) s[x+5*y]^=d[x];
    for(int i=0;i<25;i++) b[PI[i]]=rol(s[i], RHO[i]);
    for(int x=0;x<5;x++) for(int y=0;y<5;y++)
      s[x+5*y]=b[x+5*y]^((~b[((x+1)%5)+5*y])&b[((x+2)%5)+5*y]);
    s[0]^=RC[round];
  }
}

static uint64_t base_lanes[6]; // lanes 0..5 template (lane5 gets nonce bytes)
static uint64_t target_top;    // first 8 hash bytes as BE u64; share if hash_top < target_top approx via full compare below
static uint8_t target_bytes[32];
static int want;
static volatile int found_count;
static uint64_t found_nonces[64];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static uint64_t total_hashes;

typedef struct { uint64_t start; uint64_t stride; } job_t;

static void *worker(void *arg){
  job_t *j=(job_t*)arg;
  uint64_t nonce=j->start, local=0;
  while(found_count < want){
    uint64_t s[25]={0};
    memcpy(s, base_lanes, sizeof(base_lanes));
    // nonce u64 BE at message bytes 40..47 -> lane5 little-endian load
    uint64_t nb=__builtin_bswap64(nonce);
    s[5]=nb;
    s[6]=0x01;                       // pad10*1 start at byte 48
    s[16]=0x8000000000000000ULL;     // final pad bit at byte 135
    keccakf(s);
    local++;
    uint64_t top=__builtin_bswap64(s[0]);
    if(top < target_top){
      // full 32-byte BE compare to be exact
      uint8_t h[32]; int ok=1;
      for(int i=0;i<4;i++){ uint64_t v=__builtin_bswap64(s[i]); memcpy(h+i*8,&v,8); }
      // h currently holds BE words in native order after bswap store: fix by explicit bytes
      for(int i=0;i<4;i++){ uint64_t w=s[i]; for(int k=0;k<8;k++) h[i*8+k]=(uint8_t)(w>>(8*k)); }
      ok = memcmp(h,target_bytes,32)<0;
      if(ok){
        pthread_mutex_lock(&mu);
        if(found_count<want) found_nonces[found_count++]=nonce;
        pthread_mutex_unlock(&mu);
      }
    }
    nonce+=j->stride;
    if((local & 0xFFFFF)==0 && found_count>=want) break;
  }
  pthread_mutex_lock(&mu); total_hashes+=local; pthread_mutex_unlock(&mu);
  return NULL;
}

static int hexval(char c){ if(c>='0'&&c<='9')return c-'0'; if(c>='a'&&c<='f')return c-'a'+10; if(c>='A'&&c<='F')return c-'A'+10; return -1; }

int main(int argc,char**argv){
  if(argc<7){ fprintf(stderr,"usage: miner seed egg target want start threads\n"); return 2; }
  const char*seed=argv[1]; if(seed[0]=='0'&&(seed[1]=='x'||seed[1]=='X'))seed+=2;
  uint64_t egg=strtoull(argv[2],NULL,10);
  const char*tgt=argv[3]; if(tgt[0]=='0'&&(tgt[1]=='x'||tgt[1]=='X'))tgt+=2;
  want=atoi(argv[4]); if(want>64)want=64;
  uint64_t start=strtoull(argv[5],NULL,10);
  int threads=atoi(argv[6]); if(threads<1)threads=1; if(threads>16)threads=16;
  uint8_t msg[48]={0};
  for(int i=0;i<32;i++) msg[i]=(uint8_t)(hexval(seed[2*i])*16+hexval(seed[2*i+1]));
  for(int i=0;i<8;i++) msg[32+i]=(uint8_t)(egg>>(56-8*i));
  for(int i=0;i<32;i++) target_bytes[i]=(uint8_t)(hexval(tgt[2*i])*16+hexval(tgt[2*i+1]));
  target_top=0; for(int i=0;i<8;i++) target_top=(target_top<<8)|target_bytes[i];
  // if target_top is 0, no share possible via top check; bump handled by full compare only when top<target_top fails.
  // Target in practice is 0x0001..., so fine. Guard: if target_top==0 set to 1 (shares then verified by full compare).
  if(target_top==0) target_top=1;
  for(int lane=0;lane<6;lane++){ uint64_t v=0; for(int k=0;k<8;k++) v|=((uint64_t)msg[lane*8+k])<<(8*k); base_lanes[lane]=v; }
  struct timespec t0,t1; clock_gettime(CLOCK_MONOTONIC,&t0);
  pthread_t th[16]; job_t jobs[16];
  for(int i=0;i<threads;i++){ jobs[i].start=start+i; jobs[i].stride=threads; pthread_create(&th[i],NULL,worker,&jobs[i]); }
  for(int i=0;i<threads;i++) pthread_join(th[i],NULL);
  clock_gettime(CLOCK_MONOTONIC,&t1);
  for(int i=0;i<found_count;i++) printf("%016llx\n",(unsigned long long)found_nonces[i]);
  long ms=(t1.tv_sec-t0.tv_sec)*1000+(t1.tv_nsec-t0.tv_nsec)/1000000;
  printf("HASHES %llu MS %ld\n",(unsigned long long)total_hashes,ms);
  return 0;
}
