#include "sft/pacer.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static int failures=0;
static void check(int ok,const char *name){if(!ok){fprintf(stderr,"FAIL: %s\n",name);++failures;}}
static uint64_t now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000ULL+(uint64_t)t.tv_nsec/1000ULL;}
static void sleep_ms(long ms){struct timespec t={.tv_sec=ms/1000,.tv_nsec=(ms%1000)*1000000L};nanosleep(&t,NULL);}

typedef struct sink {
    unsigned count,last;
    int in_order,fail_at;
    uint64_t times[128],pts[128];
} sink;

static bool feed(void *ctx,const uint8_t *data,size_t size,uint64_t pts)
{
    sink *s=ctx;unsigned id=0;
    if(size!=sizeof(id)||s->count>=128){
        fprintf(stderr,"test sink rejected frame size=%zu count=%u\\n",size,s->count);
        return false;
    }
    memcpy(&id,data,sizeof(id));
    if(s->count&&id!=s->last+1u)s->in_order=0;
    s->last=id;s->times[s->count]=now_us();s->pts[s->count]=pts;++s->count;
    if(s->fail_at>=0&&(int)id==s->fail_at){
        fprintf(stderr,"test sink injected failure id=%u\\n",id);
        return false;
    }
    return true;
}

static void push_jittered(sft_pacer *p,unsigned first,unsigned n,uint64_t base,uint64_t frame_us)
{
    static const long waits[]={9,24,11,22,10,24,9,24};
    for(unsigned i=0;i<n;++i){
        sleep_ms(waits[i%(sizeof(waits)/sizeof(waits[0]))]);
        uint64_t arrival=now_us(),presentation=base+(uint64_t)i*frame_us;
        uint64_t age=arrival>presentation?arrival-presentation:0;
        unsigned id=first+i;
        bool accepted=sft_pacer_push(p,(const uint8_t*)&id,sizeof(id),arrival,(uint32_t)age,
                                     (uint64_t)i*frame_us);
        if(!accepted)fprintf(stderr,"test push rejected id=%u i=%u age=%llu failed=%d\\n",
                             id,i,(unsigned long long)age,sft_pacer_failed(p)?1:0);
        check(accepted,"jittered frame accepted");
    }
}

static double mean_interval_ms(const sink *s,unsigned first,unsigned end)
{
    if(end<=first+1u)return 0.0;
    return (double)(s->times[end-1u]-s->times[first])/(double)(end-first-1u)/1000.0;
}

typedef struct latency_sink {
    unsigned count;
    uint64_t late_sum_us;
} latency_sink;

static bool latency_feed(void *ctx,const uint8_t *data,size_t size,uint64_t pts)
{
    (void)pts;
    latency_sink *s=ctx;uint64_t presentation=0;
    if(size!=sizeof(presentation))return false;
    memcpy(&presentation,data,sizeof(presentation));
    if(++s->count>180)s->late_sum_us+=now_us()-presentation;
    return true;
}

/* Console age 12-24 ms, as measured on an LG TV over Wi-Fi. The target
 * must settle near its 95th percentile and must not keep growing. */
static double steady_latency_ms(void)
{
    static const uint32_t ages[]={12000,18000,24000,15000,21000,13000,23000,17000};
    latency_sink s={0};
    sft_pacer *p=sft_pacer_create(latency_feed,&s);
    if(!p)return 1e9;
    uint64_t base=now_us()+30000;
    for(unsigned i=0;i<240;++i){
        uint64_t presentation=base+(uint64_t)i*16667u;
        uint32_t age=ages[i%(sizeof(ages)/sizeof(ages[0]))];
        uint64_t arrival=presentation+age,now=now_us();
        if(arrival>now)sleep_ms((long)((arrival-now)/1000u));
        (void)sft_pacer_push(p,(const uint8_t*)&presentation,sizeof(presentation),
                             now_us(),age,(uint64_t)i*16667u);
    }
    sleep_ms(150);sft_pacer_destroy(p);
    return s.count>180?(double)s.late_sum_us/(double)(s.count-180u)/1000.0:1e9;
}

int main(void)
{
    sink s={.in_order=1,.fail_at=-1};
    sft_pacer *p=sft_pacer_create(feed,&s);
    check(p!=NULL,"pacer created");if(!p)return 1;
    unsigned invalid=0;uint64_t now=now_us();
    check(!sft_pacer_push(p,NULL,sizeof(invalid),now,0,0),"null frame rejected");
    check(!sft_pacer_push(p,(const uint8_t*)&invalid,0,now,0,0),"empty frame rejected");

    uint64_t base=now_us();
    push_jittered(p,0,48,base,16667);
    sleep_ms(250);sft_pacer_flush(p);
    double mean60=mean_interval_ms(&s,0,48);
    check(s.count==48,"all frames fed once");
    check(s.in_order,"source frame order preserved");
    check(s.pts[0]==0&&s.pts[47]==47u*16667u,"presentation PTS preserved");
    check(mean60>=14.0&&mean60<=20.0,"60fps cadence follows console timestamps");

    unsigned before=s.count;uint64_t future=now_us();
    for(unsigned i=0;i<10;++i){
        unsigned id=1000u+i;
        check(sft_pacer_push(p,(const uint8_t*)&id,sizeof(id),future+i*1000u,0,1000000u+i*1000u),
              "flush frame accepted");
    }
    sft_pacer_flush(p);unsigned after=s.count;sleep_ms(80);sft_pacer_flush(p);
    check(after==before&&s.count==before,"flush discards queued frames");

    sft_pacer_destroy(p);
    sink f={.in_order=1,.fail_at=2};p=sft_pacer_create(feed,&f);
    check(p!=NULL,"failure pacer created");if(!p)return 1;
    uint64_t failure_base=now_us();
    for(unsigned i=0;i<3;++i){
        unsigned id=i;
        uint64_t arrival=now_us();
        uint64_t presentation=failure_base+(uint64_t)i*16667u;
        uint64_t age=arrival>presentation?arrival-presentation:0;
        check(sft_pacer_push(p,(const uint8_t*)&id,sizeof(id),arrival,(uint32_t)age,
                             (uint64_t)i*16667u),"failure-test frame queued");
    }
    sleep_ms(200);
    check(f.count==3 && f.last==2u,"failing frame reached feed callback");
    check(sft_pacer_failed(p),"feed failure propagated");
    unsigned id=99;
    check(!sft_pacer_push(p,(const uint8_t*)&id,sizeof(id),now_us(),0,0),"push refused after failure");
    sft_pacer_destroy(p);
    double steady=steady_latency_ms();
    check(steady<35.0,"steady console jitter keeps presentation latency low");
    printf("Frame Tap presentation pacer: %s (60fps mean %.2fms, steady latency %.1fms)\n",
           failures?"FAILED":"PASS",mean60,steady);
    return failures?1:0;
}
