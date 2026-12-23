// INK-20 BSF-1 native CPU miner. No wallet/tx logic: finds hit nonces only.
// Usage:
//   ./miner selftest
//   ./miner bench [seconds] [threads]
//   ./miner eval <nonce...>                 (bench context, prints scores)
//   ./miner mine --deploy-tx H --deploy-block H --anchor-block H --miner ADDR
//                [--seq N] [--chain-id N] --threshold N [--start N]
//                [--count N] [--threads N]   (prints "HIT nonce score" lines)
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <stdatomic.h>
#include "bsf1.h"
#if defined(__AVX2__)
#include "bsf1_simd.h"
#endif
static int g_engine; // 0 scalar, 8 avx2, 16 avx512

static uint32_t g_seed[8];
static uint32_t g_frame[256*16];
static uint32_t g_threshold;
static atomic_ullong g_next;      // next nonce chunk base
static atomic_int g_stop;
static double now_s(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);
  return ts.tv_sec+ts.tv_nsec*1e-9; }

static int bench_ctx(void){
  if(bsf1_seed_words(57073,
    "0x1111111111111111111111111111111111111111111111111111111111111111",
    "0x2222222222222222222222222222222222222222222222222222222222222222",
    "0x3333333333333333333333333333333333333333333333333333333333333333",
    "0x742d35Cc6634C0532925a3b844Bc454e4438f44e",0,g_seed)) return -1;
  return bsf1_build_frame(
    "0x2222222222222222222222222222222222222222222222222222222222222222",
    "0x3333333333333333333333333333333333333333333333333333333333333333",g_frame);
}

typedef struct { double secs; unsigned long long done; uint32_t sink; } bench_arg;
static void* bench_worker(void*p){
  bench_arg*a=p; double end=now_s()+a->secs;
  unsigned long long n=0; uint32_t sink=0,nonce=0;
#if defined(__AVX512F__)
  if(g_engine==16){ bsf1_scratch16*sc=aligned_alloc(64,sizeof*sc); uint32_t out[16];
    while(now_s()<end){ for(int i=0;i<64;i++){ bsf1_eval16(g_seed,g_frame,nonce,out,sc);
      sink^=out[0]; nonce+=16; } n+=1024; }
    a->done=n; a->sink=sink; free(sc); return NULL; }
#endif
#if defined(__AVX2__)
  if(g_engine==8){ bsf1_scratch8*sc=aligned_alloc(32,sizeof*sc); uint32_t out[8];
    while(now_s()<end){ for(int i=0;i<128;i++){ bsf1_eval8(g_seed,g_frame,nonce,out,sc);
      sink^=out[0]; nonce+=8; } n+=1024; }
    a->done=n; a->sink=sink; free(sc); return NULL; }
#endif
  bsf1_scratch*sc=malloc(sizeof*sc);
  while(now_s()<end){ for(int i=0;i<256;i++) sink^=bsf1_eval(g_seed,g_frame,nonce++,sc); n+=256; }
  a->done=n; a->sink=sink; free(sc); return NULL;
}

typedef struct { unsigned long long limit; } mine_arg;
static void* mine_worker(void*p){
  mine_arg*a=p;
  void*sc=NULL;
#if defined(__AVX512F__)
  if(g_engine==16) sc=aligned_alloc(64,sizeof(bsf1_scratch16));
#endif
#if defined(__AVX2__)
  if(g_engine==8) sc=aligned_alloc(32,sizeof(bsf1_scratch8));
#endif
  if(!sc) sc=malloc(sizeof(bsf1_scratch));
  int batch=g_engine?g_engine:1;
  while(!atomic_load(&g_stop)){
    unsigned long long base=atomic_fetch_add(&g_next,8192);
    if(a->limit && base>=a->limit) break;
    unsigned long long end=base+8192;
    if(a->limit && end>a->limit) end=a->limit;
    for(unsigned long long n=base;n<end;n+=batch){
      uint32_t out[16];
#if defined(__AVX512F__)
      if(g_engine==16) bsf1_eval16(g_seed,g_frame,(uint32_t)n,out,sc);
      else
#endif
#if defined(__AVX2__)
      if(g_engine==8) bsf1_eval8(g_seed,g_frame,(uint32_t)n,out,sc);
      else
#endif
      out[0]=bsf1_eval(g_seed,g_frame,(uint32_t)n,sc);
      for(int l=0;l<batch && n+l<end;l++)
        if(out[l]<=g_threshold){ printf("HIT %llu %u\n",n+l,out[l]); fflush(stdout); }
    }
  }
  free(sc); return NULL;
}

int main(int argc,char**argv){
  if(argc<2){ fprintf(stderr,"see header for usage\n"); return 2; }
  if(!strcmp(argv[1],"selftest")){
    if(bench_ctx()){ puts("ctx error"); return 1; }
    bsf1_scratch*sc=malloc(sizeof*sc);
    uint32_t v=bsf1_eval(g_seed,g_frame,0,sc);
    printf("nonce=0 -> 0x%08x (expected 0x1b9a8c3d) %s\n",v,v==0x1b9a8c3du?"PASS":"FAIL");
    return v==0x1b9a8c3du?0:1;
  }
  if(!strcmp(argv[1],"eval")){
    if(bench_ctx()) return 1;
    bsf1_scratch*sc=malloc(sizeof*sc);
    for(int i=2;i<argc;i++){
      uint32_t n=(uint32_t)strtoull(argv[i],NULL,0);
      printf("%u %u\n",n,bsf1_eval(g_seed,g_frame,n,sc));
    }
    return 0;
  }
  if(!strcmp(argv[1],"bench")){
    double secs=argc>2?atof(argv[2]):5.0;
    int threads=argc>3?atoi(argv[3]):1;
    if(argc>4) g_engine=atoi(argv[4]);
    if(bench_ctx()) return 1;
    pthread_t*th=malloc(threads*sizeof*th); bench_arg*args=calloc(threads,sizeof*args);
    double t0=now_s();
    for(int i=0;i<threads;i++){ args[i].secs=secs; pthread_create(&th[i],NULL,bench_worker,&args[i]); }
    unsigned long long total=0; uint32_t sink=0;
    for(int i=0;i<threads;i++){ pthread_join(th[i],NULL); total+=args[i].done; sink^=args[i].sink; }
    double dt=now_s()-t0;
    printf("engine=%d threads=%d hashes=%llu time=%.2fs total=%.0f/s per-core=%.0f/s sink=%08x\n",
           g_engine,threads,total,dt,total/dt,total/dt/threads,sink);
    return 0;
  }
  if(!strcmp(argv[1],"mine")){
    const char*deployTx=NULL,*deployBlock=NULL,*anchorBlock=NULL,*miner=NULL;
    unsigned long long seq=0,chainId=57073,start=0,count=0;
    long threshold=-1; int threads=1;
    for(int i=2;i+1<argc;i+=2){
      if(!strcmp(argv[i],"--deploy-tx"))deployTx=argv[i+1];
      else if(!strcmp(argv[i],"--deploy-block"))deployBlock=argv[i+1];
      else if(!strcmp(argv[i],"--anchor-block"))anchorBlock=argv[i+1];
      else if(!strcmp(argv[i],"--miner"))miner=argv[i+1];
      else if(!strcmp(argv[i],"--seq"))seq=strtoull(argv[i+1],NULL,0);
      else if(!strcmp(argv[i],"--chain-id"))chainId=strtoull(argv[i+1],NULL,0);
      else if(!strcmp(argv[i],"--threshold"))threshold=strtol(argv[i+1],NULL,0);
      else if(!strcmp(argv[i],"--start"))start=strtoull(argv[i+1],NULL,0);
      else if(!strcmp(argv[i],"--count"))count=strtoull(argv[i+1],NULL,0);
      else if(!strcmp(argv[i],"--threads"))threads=atoi(argv[i+1]);
      else if(!strcmp(argv[i],"--engine"))g_engine=atoi(argv[i+1]);
      else { fprintf(stderr,"unknown arg %s\n",argv[i]); return 2; }
    }
    if(!deployTx||!deployBlock||!anchorBlock||!miner||threshold<0){
      fprintf(stderr,"missing required mine args\n"); return 2; }
    if(bsf1_seed_words(chainId,deployTx,deployBlock,anchorBlock,miner,seq,g_seed)||
       bsf1_build_frame(deployBlock,anchorBlock,g_frame)){
      fprintf(stderr,"bad hex input\n"); return 2; }
    g_threshold=(uint32_t)threshold;
    atomic_store(&g_next,start);
    mine_arg arg={count?start+count:0};
    pthread_t*th=malloc(threads*sizeof*th);
    double t0=now_s();
    for(int i=0;i<threads;i++) pthread_create(&th[i],NULL,mine_worker,&arg);
    for(int i=0;i<threads;i++) pthread_join(th[i],NULL);
    fprintf(stderr,"searched from %llu, %.2fs elapsed\n",start,now_s()-t0);
    return 0;
  }
  fprintf(stderr,"unknown command\n"); return 2;
}
