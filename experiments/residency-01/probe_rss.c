// Darwin only. No caller-supplied paths, pointers, weights, or live buffers.
#include <sys/mman.h>
#include <sys/stat.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#define REQUIRE(x) do { if(!(x)){fprintf(stderr,"HELD line %d: %s (%d)\n",__LINE__,#x,errno);exit(1);} }while(0)
enum { N=1024 };
static size_t page;
static uint8_t value(size_t i){return (uint8_t)((i*131u)^(i>>9)^(i>>17));}
static void verify(const volatile uint8_t *p,size_t n){
    for(size_t i=0;i<n;i++) REQUIRE(p[i]==value(i));
}
static void sample(const char *arm,const char *phase,const uint8_t *base){
    char flags[N];
    REQUIRE(mincore((void*)base,N*page,flags)==0);
    unsigned resident=0,dirty=0,private_copy=0;
    for(size_t i=1;i<N-1;i++){
        unsigned f=(unsigned char)flags[i];
        resident+=!!(f&MINCORE_INCORE);
        dirty+=!!(f&(MINCORE_MODIFIED|MINCORE_MODIFIED_OTHER));
        private_copy+=!!(f&(MINCORE_COPIED|MINCORE_ANONYMOUS));
    }
    mach_vm_address_t at=(uintptr_t)base,end=at+N*page;
    unsigned mapped=0;
    while(at<end){
        mach_vm_address_t start=at;
        mach_vm_size_t size=0;
        vm_region_extended_info_data_t info={0};
        mach_msg_type_number_t count=VM_REGION_EXTENDED_INFO_COUNT;
        mach_port_t object=MACH_PORT_NULL;
        REQUIRE(mach_vm_region(mach_task_self(),&at,&size,VM_REGION_EXTENDED_INFO,
                    (vm_region_info_t)&info,&count,&object)==KERN_SUCCESS);
        if(MACH_PORT_VALID(object))mach_port_deallocate(mach_task_self(),object);
        REQUIRE(at==start&&size>0&&size<=end-at&&info.protection==VM_PROT_READ);
        mapped+=info.pages_resident;
        at+=size;
    }
    mach_task_basic_info_data_t task={0};
    mach_msg_type_number_t tc=MACH_TASK_BASIC_INFO_COUNT;
    REQUIRE(task_info(mach_task_self(),MACH_TASK_BASIC_INFO,(task_info_t)&task,&tc)==KERN_SUCCESS);
    printf("%s,%s,%u,%u,%u,%u,%llu\n",arm,phase,resident,mapped,dirty,private_copy,(unsigned long long)task.resident_size);
    REQUIRE(!private_copy);
}
int main(int argc,char **argv){
    REQUIRE(argc==2&&!strcmp(argv[1],"--synthetic-only"));
    page=(size_t)getpagesize();
    REQUIRE(page==4096||page==16384);
    const size_t len=N*page;
    char name[]="fixture-XXXXXX";
    int writer=mkstemp(name);
    REQUIRE(writer>=0);
    uint8_t bytes[16384];
    for(size_t i=0;i<len;i+=page){
        for(size_t j=0;j<page;j++)bytes[j]=value(i+j);
        REQUIRE(write(writer,bytes,page)==(ssize_t)page);
    }
    REQUIRE(fsync(writer)==0&&fchmod(writer,0400)==0&&close(writer)==0);
    int fd=open(name,O_RDONLY|O_NOFOLLOW);
    REQUIRE(fd>=0);
    struct stat st;
    REQUIRE(fstat(fd,&st)==0&&st.st_size==(off_t)len&&S_ISREG(st.st_mode)&&st.st_nlink==1);
    fprintf(stderr,"fixture=%s page=%zu length=%zu\n",name,page,len);
    puts("arm,phase,incore_interior,region_resident,modified_flags,private_copies,task_rss");
    const char *names[]={"control","retire","random","random_retire"};
    for(unsigned a=0;a<4;a++){
        uint8_t *base=mmap(NULL,len,PROT_READ,MAP_PRIVATE,fd,0);
        REQUIRE(base!=MAP_FAILED);
        if(a&2)REQUIRE(madvise(base,len,MADV_RANDOM)==0);
        sample(names[a],"before",base);
        for(size_t i=0;i<N;i+=32)REQUIRE(((volatile uint8_t*)base)[i*page]==value(i*page));
        sample(names[a],"sparse",base);
        verify(base,len);
        sample(names[a],"read",base);
        // Single synchronous reader has returned. No other aliases or uploads.
        // Only full interior pages of our sealed, fsynced, read-only fixture.
        if(a&1){
            char f[N];
            REQUIRE(mincore(base,len,f)==0);
            for(size_t i=1;i<N-1;i++)REQUIRE(!(f[i]&(MINCORE_MODIFIED|MINCORE_MODIFIED_OTHER|MINCORE_COPIED|MINCORE_ANONYMOUS)));
            REQUIRE(madvise(base+page,len-2*page,MADV_DONTNEED)==0);
        }
        sample(names[a],"immediate",base);
        usleep(100000);
        sample(names[a],"settled",base);
        verify(base,len);
        sample(names[a],"reread",base);
        REQUIRE(munmap(base,len)==0);
    }
    REQUIRE(close(fd)==0);
    return 0;
}
