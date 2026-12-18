#include "sft/pacer.h"
#include "sysdvr/log.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PACER_CAPACITY 32u
#define PACER_MAX_QUEUED_BYTES (24u * 1024u * 1024u)
#define PACER_LATENCY_WINDOW 128u
#define PACER_DEFAULT_LATENCY_US 40000u
#define PACER_MIN_LATENCY_US 10000u
#define PACER_MAX_LATENCY_US 120000u

typedef struct pacer_frame {
    uint8_t *data;
    size_t size;
    uint64_t presentation_us;
    uint64_t due_us;
    uint64_t pts_us;
} pacer_frame;

typedef struct pacer_stats {
    uint64_t frames;
    uint64_t intervals[7];
    uint64_t max_interval_us;
    uint64_t underflows;
    uint64_t catch_ups;
    unsigned max_depth;
    size_t max_bytes;
} pacer_stats;

struct sft_pacer {
    sft_pacer_feed_fn feed;
    void *ctx;
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t changed;
    pacer_frame queue[PACER_CAPACITY];
    unsigned head;
    unsigned count;
    size_t queued_bytes;
    bool feeding;
    bool stop;
    atomic_bool failed;
    uint64_t latency_samples[PACER_LATENCY_WINDOW];
    unsigned latency_count;
    unsigned latency_next;
    uint64_t target_latency_us;
    uint64_t last_due_us;
    uint64_t last_feed_us;
    pacer_stats stats;
};

static uint64_t monotonic_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint64_t)ts.tv_sec*1000000ULL+(uint64_t)ts.tv_nsec/1000ULL;
}

static struct timespec realtime_deadline_after(uint64_t delay_us)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME,&ts);
    ts.tv_sec+=(time_t)(delay_us/1000000ULL);
    ts.tv_nsec+=(long)(delay_us%1000000ULL)*1000L;
    if(ts.tv_nsec>=1000000000L){++ts.tv_sec;ts.tv_nsec-=1000000000L;}
    return ts;
}

static void stats_add_interval(pacer_stats *s,uint64_t us)
{
    static const uint64_t edges[6]={5000,12000,20000,25000,33000,50000};
    unsigned b=0;
    while(b<6&&us>=edges[b])++b;
    ++s->intervals[b];
    if(us>s->max_interval_us)s->max_interval_us=us;
}

static uint64_t percentile95_locked(const sft_pacer *p)
{
    if(p->latency_count<8u)return PACER_DEFAULT_LATENCY_US;
    uint64_t values[PACER_LATENCY_WINDOW];
    memcpy(values,p->latency_samples,p->latency_count*sizeof(values[0]));
    for(unsigned i=1;i<p->latency_count;++i){
        uint64_t v=values[i];unsigned j=i;
        while(j>0&&values[j-1]>v){values[j]=values[j-1];--j;}
        values[j]=v;
    }
    unsigned index=(p->latency_count*95u)/100u;
    if(index>=p->latency_count)index=p->latency_count-1u;
    uint64_t value=values[index];
    if(value<PACER_MIN_LATENCY_US)value=PACER_MIN_LATENCY_US;
    if(value>PACER_MAX_LATENCY_US)value=PACER_MAX_LATENCY_US;
    return value;
}

static void remember_latency_locked(sft_pacer *p,uint64_t latency_us)
{
    if(latency_us<PACER_MIN_LATENCY_US)latency_us=PACER_MIN_LATENCY_US;
    if(latency_us>PACER_MAX_LATENCY_US)latency_us=PACER_MAX_LATENCY_US;
    p->latency_samples[p->latency_next]=latency_us;
    p->latency_next=(p->latency_next+1u)%PACER_LATENCY_WINDOW;
    if(p->latency_count<PACER_LATENCY_WINDOW)++p->latency_count;
    p->target_latency_us=percentile95_locked(p);
}

static void *pacer_main(void *arg)
{
    sft_pacer *p=arg;
    pthread_mutex_lock(&p->lock);
    while(!p->stop){
        if(p->count==0){pthread_cond_wait(&p->changed,&p->lock);continue;}
        uint64_t due=p->queue[p->head].due_us;
        uint64_t now=monotonic_us();
        if(due>now){
            struct timespec deadline=realtime_deadline_after(due-now);
            (void)pthread_cond_timedwait(&p->changed,&p->lock,&deadline);
            continue;
        }
        pacer_frame frame=p->queue[p->head];
        p->queued_bytes-=frame.size;
        p->head=(p->head+1u)%PACER_CAPACITY;
        --p->count;
        p->feeding=true;
        pthread_cond_broadcast(&p->changed);
        pthread_mutex_unlock(&p->lock);

        uint64_t feed_start=monotonic_us();
        bool ok=!atomic_load(&p->failed)&&p->feed(p->ctx,frame.data,frame.size,frame.pts_us);
        uint64_t feed_end=monotonic_us();
        free(frame.data);

        pthread_mutex_lock(&p->lock);
        if(ok){
            uint64_t latency=feed_start>=frame.presentation_us
                ?feed_start-frame.presentation_us:PACER_MIN_LATENCY_US;
            remember_latency_locked(p,latency);
            if(p->last_feed_us&&feed_end>=p->last_feed_us)
                stats_add_interval(&p->stats,feed_end-p->last_feed_us);
            p->last_feed_us=feed_end;
            ++p->stats.frames;
        }else{
            LOGF("[pacer] feed callback failed size=%zu pts=%llu presentation=%llu due=%llu\\n",
                 frame.size, (unsigned long long)frame.pts_us,
                 (unsigned long long)frame.presentation_us,
                 (unsigned long long)frame.due_us);
            atomic_store(&p->failed,true);
            while(p->count>0){
                free(p->queue[p->head].data);
                p->queued_bytes-=p->queue[p->head].size;
                p->head=(p->head+1u)%PACER_CAPACITY;
                --p->count;
            }
            p->queued_bytes=0;
        }
        p->feeding=false;
        pthread_cond_broadcast(&p->changed);
    }
    pthread_mutex_unlock(&p->lock);
    return NULL;
}

sft_pacer *sft_pacer_create(sft_pacer_feed_fn feed,void *ctx)
{
    if(feed==NULL)return NULL;
    sft_pacer *p=calloc(1,sizeof(*p));
    if(p==NULL)return NULL;
    p->feed=feed;p->ctx=ctx;p->target_latency_us=PACER_DEFAULT_LATENCY_US;
    atomic_init(&p->failed,false);
    if(pthread_mutex_init(&p->lock,NULL)!=0){free(p);return NULL;}
    if(pthread_cond_init(&p->changed,NULL)!=0){
        pthread_mutex_destroy(&p->lock);free(p);return NULL;
    }
    if(pthread_create(&p->thread,NULL,pacer_main,p)!=0){
        pthread_cond_destroy(&p->changed);pthread_mutex_destroy(&p->lock);free(p);return NULL;
    }
    return p;
}

bool sft_pacer_push(sft_pacer *p,const uint8_t *data,size_t size,
                    uint64_t arrival_us,uint32_t console_age_us,uint64_t pts_us)
{
    if(p==NULL||data==NULL||size==0||size>PACER_MAX_QUEUED_BYTES||atomic_load(&p->failed))
        return false;
    uint8_t *copy=malloc(size);
    if(copy==NULL)return false;
    memcpy(copy,data,size);

    uint64_t presentation=arrival_us>=(uint64_t)console_age_us
        ?arrival_us-(uint64_t)console_age_us:arrival_us;

    pthread_mutex_lock(&p->lock);
    while((p->count==PACER_CAPACITY||size>PACER_MAX_QUEUED_BYTES-p->queued_bytes)&&
          !p->stop&&!atomic_load(&p->failed))
        pthread_cond_wait(&p->changed,&p->lock);
    if(p->stop||atomic_load(&p->failed)){
        pthread_mutex_unlock(&p->lock);free(copy);return false;
    }

    uint64_t due=presentation+p->target_latency_us;
    if(p->last_due_us&&due<p->last_due_us){
        due=p->last_due_us;
        ++p->stats.catch_ups;
    }
    if(p->count==0&&!p->feeding&&due<arrival_us)++p->stats.underflows;
    p->last_due_us=due;

    unsigned tail=(p->head+p->count)%PACER_CAPACITY;
    p->queue[tail]=(pacer_frame){.data=copy,.size=size,
        .presentation_us=presentation,.due_us=due,.pts_us=pts_us};
    ++p->count;p->queued_bytes+=size;
    if(p->count>p->stats.max_depth)p->stats.max_depth=p->count;
    if(p->queued_bytes>p->stats.max_bytes)p->stats.max_bytes=p->queued_bytes;
    pthread_cond_broadcast(&p->changed);
    pthread_mutex_unlock(&p->lock);
    return true;
}

void sft_pacer_flush(sft_pacer *p)
{
    if(p==NULL)return;
    pthread_mutex_lock(&p->lock);
    while(p->count>0){
        free(p->queue[p->head].data);
        p->queued_bytes-=p->queue[p->head].size;
        p->head=(p->head+1u)%PACER_CAPACITY;--p->count;
    }
    p->queued_bytes=0;
    pthread_cond_broadcast(&p->changed);
    while(p->feeding)pthread_cond_wait(&p->changed,&p->lock);
    memset(p->latency_samples,0,sizeof(p->latency_samples));
    p->latency_count=0;p->latency_next=0;
    p->target_latency_us=PACER_DEFAULT_LATENCY_US;
    p->last_due_us=0;p->last_feed_us=0;
    pthread_mutex_unlock(&p->lock);
}

bool sft_pacer_failed(const sft_pacer *p){return p!=NULL&&atomic_load(&p->failed);}

void sft_pacer_log_stats(sft_pacer *p)
{
    if(p==NULL)return;
    pthread_mutex_lock(&p->lock);
    pacer_stats s=p->stats;unsigned depth=p->count;size_t bytes=p->queued_bytes;
    uint64_t target=p->target_latency_us;memset(&p->stats,0,sizeof(p->stats));
    pthread_mutex_unlock(&p->lock);
    LOGF("[pacer] out=%llu target_latency=%.1fms max_interval=%.1fms "
         "<5=%llu 5-12=%llu 12-20=%llu 20-25=%llu 25-33=%llu 33-50=%llu >=50=%llu "
         "depth=%u max_depth=%u queued=%.2fMiB peak=%.2fMiB underflows=%llu catch_ups=%llu\n",
         (unsigned long long)s.frames,(double)target/1000.0,(double)s.max_interval_us/1000.0,
         (unsigned long long)s.intervals[0],(unsigned long long)s.intervals[1],
         (unsigned long long)s.intervals[2],(unsigned long long)s.intervals[3],
         (unsigned long long)s.intervals[4],(unsigned long long)s.intervals[5],
         (unsigned long long)s.intervals[6],depth,s.max_depth,
         (double)bytes/(1024.0*1024.0),(double)s.max_bytes/(1024.0*1024.0),
         (unsigned long long)s.underflows,(unsigned long long)s.catch_ups);
}

void sft_pacer_destroy(sft_pacer *p)
{
    if(p==NULL)return;
    pthread_mutex_lock(&p->lock);p->stop=true;
    pthread_cond_broadcast(&p->changed);pthread_mutex_unlock(&p->lock);
    pthread_join(p->thread,NULL);
    while(p->count>0){
        free(p->queue[p->head].data);
        p->head=(p->head+1u)%PACER_CAPACITY;--p->count;
    }
    pthread_cond_destroy(&p->changed);pthread_mutex_destroy(&p->lock);free(p);
}
