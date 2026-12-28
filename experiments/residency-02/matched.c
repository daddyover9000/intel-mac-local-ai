#include <libproc.h>
#include <time.h>
#include <pthread.h>
#include <sys/resource.h>
#define main unused_probe
#include "../residency-01/probe_rss.c"
#undef main
enum { W=262144, LEN=16*W, SLOTS=2 };
static int64_t rss(void){
    mach_task_basic_info_data_t t={0};
    mach_msg_type_number_t n=MACH_TASK_BASIC_INFO_COUNT;
    REQUIRE(task_info(mach_task_self(),MACH_TASK_BASIC_INFO,(task_info_t)&t,&n)==KERN_SUCCESS);
    return t.resident_size;
}
static struct rusage_info_v2 io(void){
    struct rusage_info_v2 r={0};
    REQUIRE(proc_pid_rusage(getpid(),RUSAGE_INFO_V2,(rusage_info_t*)&r)==0);
    return r;
}
static void *owned(size_t n){
    void *p=mmap(NULL,n,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
    REQUIRE(p!=MAP_FAILED);
    return p;
}
static const uint8_t *source(int fd,size_t off,size_t len){
    REQUIRE(len&&off<LEN&&len<=LEN-off&&off%page==0);
    void *p=mmap(NULL,len,PROT_READ,MAP_PRIVATE,fd,off);
    REQUIRE(p!=MAP_FAILED);
    return p;
}
typedef struct {
    const uint8_t *tensor;
    uint8_t *upload;
    size_t offset;
    unsigned readers,uploads,aliases;
    pthread_t reader,transfer;
} Slot;
static pthread_mutex_t mu=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv=PTHREAD_COND_INITIALIZER;
static unsigned ready,go,arrived,finish;
static int idle(const Slot *s){return !(s->readers||s->uploads||s->aliases);}
static void lock(void){REQUIRE(!pthread_mutex_lock(&mu));}
static void unlock(void){REQUIRE(!pthread_mutex_unlock(&mu));}
static void signal_all(void){REQUIRE(!pthread_cond_broadcast(&cv));}
static void wait_for(unsigned *n,unsigned target){while(*n<target)REQUIRE(!pthread_cond_wait(&cv,&mu));}
static void barrier(unsigned *count,unsigned *gate){
    lock();(*count)++;signal_all();wait_for(gate,1);unlock();
}
static void exact(const uint8_t *p,size_t off,size_t n){
    for(size_t i=0;i<n;i++)REQUIRE(p[i]==value(off+i));
}
static void *reader(void *arg){
    Slot *s=arg;
    const uint8_t *view=s->tensor+17;
    barrier(&ready,&go);
    exact(s->tensor,s->offset,W);
    barrier(&arrived,&finish);
    exact(view,s->offset+17,W-34);
    lock();s->readers--;s->aliases--;unlock();
    return NULL;
}
static void *transfer(void *arg){
    Slot *s=arg;
    barrier(&ready,&go);
    memcpy(s->upload,s->tensor,W);
    barrier(&arrived,&finish);
    exact(s->upload,s->offset,W);
    lock();s->uploads--;unlock();
    return NULL;
}
static void once(int fd,int run,int arm){
    // 0 direct, 1 full copy, 2 window copy, 3 window copy with retained outputs.
    int64_t base=rss(),peak=base;
    struct rusage_info_v2 before=io();
    uint64_t start=clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    Slot slots[SLOTS]={0};
    uint8_t *dst=arm?owned(arm==3?LEN:SLOTS*W):NULL;
    uint8_t *upload=owned(SLOTS*W);
    const uint8_t *full=arm<2?source(fd,0,LEN):NULL;
    unsigned holds=0;
    for(size_t off=0;off<LEN;off+=SLOTS*W){
        ready=go=arrived=finish=0;
        for(unsigned i=0;i<SLOTS;i++){
            Slot *s=&slots[i];
            REQUIRE(idle(s));
            size_t pos=off+i*W;
            const uint8_t *src=full?full+pos:source(fd,pos,W);
            uint8_t *out=dst?dst+(arm==3?pos:i*W):NULL;
            if(out)memcpy(out,src,W);
            int64_t current=rss(); if(current>peak)peak=current;
            if(!full)REQUIRE(!munmap((void*)src,W));
            s->tensor=out?out:src;
            s->offset=pos;s->upload=upload+i*W;
            s->readers=s->uploads=s->aliases=1;
            REQUIRE(!pthread_create(&s->reader,NULL,reader,s));
            REQUIRE(!pthread_create(&s->transfer,NULL,transfer,s));
        }
        lock();wait_for(&ready,4);
        go=1;signal_all();wait_for(&arrived,4);
        for(unsigned i=0;i<SLOTS;i++){REQUIRE(!idle(&slots[i]));holds++;}
        int64_t current=rss();if(current>peak)peak=current;
        finish=1;signal_all();unlock();
        for(unsigned i=0;i<SLOTS;i++){
            Slot *s=&slots[i];
            REQUIRE(!pthread_join(s->reader,NULL)&&!pthread_join(s->transfer,NULL));
            REQUIRE(idle(s));s->tensor=NULL;s->upload=NULL;
        }
    }
    if(arm==3)exact(dst,0,LEN);
    if(full)REQUIRE(!munmap((void*)full,LEN));
    if(dst)REQUIRE(!munmap(dst,arm==3?LEN:SLOTS*W));
    REQUIRE(!munmap(upload,SLOTS*W));
    uint64_t elapsed=clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW)-start;
    struct rusage_info_v2 after=io();
    printf("%d,%s,%d,%d,%d,%d,%lld,%lld,%llu,%llu,%llu,%u\n",run,
      ((const char*[]){"direct","full_copy","window_copy","retained_copy"})[arm],
      LEN,arm<2?LEN:W,arm==0?0:arm==3?LEN:SLOTS*W,SLOTS*W,
      peak-base,rss()-base,elapsed,after.ri_diskio_bytesread-before.ri_diskio_bytesread,
      after.ri_diskio_byteswritten-before.ri_diskio_byteswritten,holds);
}
int main(int argc,char **argv){
    REQUIRE(argc==2&&!strcmp(argv[1],"--synthetic-only"));
    page=getpagesize();REQUIRE(page==4096);
    int fd=open("../residency-01/fixture-pRlR0t",O_RDONLY|O_NOFOLLOW);
    struct stat st;
    REQUIRE(fd>=0&&!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_size==LEN&&!(st.st_mode&0222));
    Slot test={0};
    test.aliases=1; REQUIRE(!idle(&test));test.aliases=0;
    test.readers=1; REQUIRE(!idle(&test));test.readers=0;
    test.uploads=1; REQUIRE(!idle(&test));test.uploads=0;REQUIRE(idle(&test));
    puts("run,arm,logical_source_bytes,max_source_mapping,destination_bytes,upload_bytes,peak_rss_delta,final_rss_delta,elapsed_ns,disk_read,disk_written,blocked_reuse");
    for(int r=0;r<5;r++)for(int i=0;i<4;i++)once(fd,r,(r+i)%4);
    REQUIRE(!close(fd));
    return 0;
}
