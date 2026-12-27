/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include <infiltratr/filesystem_module_v2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <dlfcn.h>
#include <sys/random.h>
#include <sys/wait.h>
#include <time.h>
typedef struct {int fd;uint32_t sector;uint64_t bytes;unsigned writes,fail_flush;} Media;
static int rd(void *ctx,uint64_t at,void *p,uint32_t n)
{
    Media *m=ctx;
    if(at%m->sector || n%m->sector || n>m->sector || at>m->bytes || n>m->bytes-at)return -1;
    return pread(m->fd,p,n,(off_t)at)==(ssize_t)n?0:-1;
}
static int wr(void *ctx,uint64_t at,const void *p,uint32_t n)
{
    Media *m=ctx;
    if(at%m->sector || n%m->sector || n>m->sector || at>m->bytes || n>m->bytes-at)return -1;
    ++m->writes;
    return pwrite(m->fd,p,n,(off_t)at)==(ssize_t)n?0:-1;
}
static int flush(void *ctx){
    Media *m=ctx;
    if(fsync(m->fd))return -1;
    return m->fail_flush&&!--m->fail_flush?-1:0;
}
static void *allocate(void *ctx,size_t n){(void)ctx;return malloc(n);}
static void release(void *ctx,void *p){(void)ctx;free(p);}
static int entropy(void *ctx,void *p,uint32_t n)
{(void)ctx;return getrandom(p,n,0)==(ssize_t)n?0:-1;}
static uint32_t word(const unsigned char *p)
{return p[0]+((uint32_t)p[1]<<8)+((uint32_t)p[2]<<16)+((uint32_t)p[3]<<24);}
static uint64_t clock_ns(clockid_t id)
{
    struct timespec ts;
    if(clock_gettime(id,&ts)!=0)return 0u;
    return (uint64_t)ts.tv_sec*1000000000ull+(uint64_t)ts.tv_nsec;
}
static uint64_t real_ns(void *ctx){(void)ctx;return clock_ns(CLOCK_REALTIME);}
static uint64_t mono_ns(void *ctx){(void)ctx;return clock_ns(CLOCK_MONOTONIC);}
static int cancelled(void *ctx){(void)ctx;return 0;}
#define CHECK(x) do {if(!(x)){fprintf(stderr,"ReiserFS format line %d: %s\n",__LINE__,#x);goto done;}}while(0)
int main(int argc,char **argv)
{
    if(argc!=4&&argc!=5)return 2;
    int external=argc==5 && !strcmp(argv[4],"mkfs");
    int interrupted=argc==5 && !strcmp(argv[4],"interrupted");
    if(argc==5&&!external&&!interrupted)return 2;
    void *lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);
    if(!lib){fprintf(stderr,"%s\n",dlerror());return 2;}
    IfsFsModuleApiEntryV2 get=NULL;
    void *symbol=dlsym(lib,IFS_FS_COMMON_EXPORT_V2);
    if(!symbol || sizeof(get)!=sizeof(symbol))return 2;
    memcpy(&get,&symbol,sizeof(get));
    const IfsFsModuleApiV2 *api=get();
    if(!ifs_fs_api_v2_valid(api,"reiserfs"))return 2;
    const IfsFsCoreOpsV2 *core=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_CORE);
    const IfsFsVolumeOpsV2 *vol=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_VOLUME);
    if(!core || !vol || !vol->format)return 2;
    Media m={.sector=(uint32_t)strtoul(argv[3],NULL,10),.bytes=128ull*1024u*1024u};
    uint32_t variant=2;
    m.fd=open(argv[2],O_CREAT|O_EXCL|O_NOFOLLOW|O_RDWR,0600);
    if(m.fd<0)return 2;
    int result=1;
    CHECK(ftruncate(m.fd,(off_t)m.bytes)==0);
    IfsFsHostRuntimeV2 h={
        .abi_version=IFS_FS_HOST_ABI_V2,.structure_bytes=sizeof(h),
        .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE|
                      IFS_FS_HOST_CLOCK|IFS_FS_HOST_CANCEL,
        .volume_bytes=m.bytes,.logical_sector_bytes=m.sector,
        .physical_sector_bytes=m.sector,.maximum_transfer_bytes=m.sector,
        .context=&m,.read_at=rd,.write_at=wr,.flush=flush,
        .allocate=allocate,.release=release,.random_bytes=entropy,
        .monotonic_ns=mono_ns,.realtime_ns=real_ns,.cancelled=cancelled
    },ro=h;
    ro.capabilities=IFS_FS_HOST_READ_ONLY|IFS_FS_HOST_CLOCK|IFS_FS_HOST_CANCEL;
    ro.write_at=NULL;ro.flush=NULL;
    CHECK(ifs_fs_host_v2_valid(&h) && ifs_fs_host_v2_valid(&ro));
    const IfsFsDefragOpsV2 *d=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_DEFRAG);
    CHECK(d && d->recover);
    CHECK(vol->format(&ro,variant,"NativeRFS",0)==IFS_FS_ACCESS);
    CHECK(vol->format(&h,1,"NativeRFS",0)==IFS_FS_UNSUPPORTED);
    CHECK(vol->format(&h,variant,"Bad/Name",0)==IFS_FS_INVALID);
    CHECK(!m.writes);
    if(external){
        char path[64];
        snprintf(path,sizeof(path),"/proc/self/fd/%d",m.fd);
        pid_t child=fork();
        CHECK(child>=0);
        if(!child){
            execlp("mkreiserfs","mkreiserfs","-q","-f","-f","--format","3.6",path,(char*)NULL);
            _exit(127);
        }
        int status;
        CHECK(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    }else CHECK(vol->format(&h,variant,"NativeRFS",0)==IFS_FS_OK);
    IfsFsVolumeInfoV2 info={.structure_bytes=sizeof(info)};
    void *mount=NULL;
    static unsigned char expected[8388609],got[8388609];
    unsigned char page[4096];
    for(unsigned j=0;j<sizeof(expected);j++)expected[j]=(unsigned char)(j*7+5);
    CHECK(!core->mount(&h,&mount,&info) && mount);
    CHECK(vol->format(&h,2,"Repeat",0)==IFS_FS_BUSY);
    CHECK(!core->create(mount,"/PROOF",IFS_FS_ENTRY_FILE));
    CHECK(!core->create(mount,"/BLOCKER",IFS_FS_ENTRY_FILE));
    CHECK(!core->write(mount,"/PROOF",0,expected,4096));
    CHECK(!core->write(mount,"/BLOCKER",0,"KEEP",4));
    CHECK(!core->write(mount,"/PROOF",4096,expected+4096,sizeof(expected)-4096));
    CHECK(!core->unmount(mount));
    for(unsigned i=1;i<=4;i++){
        uint64_t count=UINT64_MAX;
        unsigned char c=(unsigned char)(0xc0+i);
        CHECK(!core->mount(&h,&mount,&info));
        m.fail_flush=i;
        CHECK(core->write(mount,"/PROOF",4096,&c,1)!=IFS_FS_OK && !m.fail_flush);
        CHECK(!core->unmount(mount));
        CHECK(pread(m.fd,page,512,8210*4096)==512);
        off_t start=(off_t)(18+word(page+4))*4096;
        CHECK(pread(m.fd,page,4096,start)==4096);
        int pending=i==2||i==3;
        CHECK((memcmp(page+4096-12,"ReIsErLB",8)==0)==pending);
        if(interrupted&&i==2){
            /* Leave the committed transaction uninstalled so an independent
             * journal reader must replay it to find byte 194. */
            CHECK(pending && !fsync(m.fd));
            result=0;goto done;
        }
        if(pending){
            unsigned before=m.writes;
            CHECK(core->mount(&ro,&mount,&info)!=IFS_FS_OK && !mount);
            off_t pos=start+12;
            unsigned char x;
            CHECK(pread(m.fd,&x,1,pos)==1);
            x^=1;CHECK(pwrite(m.fd,&x,1,pos)==1);
            CHECK(core->mount(&h,&mount,&info)!=IFS_FS_OK && !mount && before==m.writes);
            x^=1;CHECK(pwrite(m.fd,&x,1,pos)==1);
        }
        CHECK(!core->mount(&h,&mount,&info));
        CHECK(!d->recover(mount,0,&count) && count==(unsigned)pending);
        CHECK(!d->recover(mount,0,&count) && !count);
        CHECK(!vol->check(mount,0,&count) && !count);
        CHECK(!core->unmount(mount));
        if(i!=1)expected[4096]=c;
        CHECK(!core->mount(&ro,&mount,&info));
        CHECK(core->write(mount,"/PROOF",0,"X",1)==IFS_FS_ACCESS);
        CHECK(!core->read(mount,"/PROOF",0,got,sizeof(got)) && !memcmp(got,expected,sizeof(got)));
        CHECK(!core->read(mount,"/BLOCKER",0,got,4) && !memcmp(got,"KEEP",4));
        CHECK(!core->unmount(mount));
    }
    /* Validate the allocated-block counter independently and reject a
     * free-space contradiction before touching any media. */
    CHECK(pread(m.fd,page,512,65536)==512);
    CHECK(!memcmp(page+52,"ReIsEr2Fs",9) && page[68]==3);
    unsigned allocated=word(page)-word(page+4),bits=0,before=m.writes;
    CHECK(pread(m.fd,page,4096,17*4096)==4096);
    for(unsigned i=0;i<4096;i++)bits+=__builtin_popcount(page[i]);
    CHECK(bits==allocated);
    page[4095]^=128;
    CHECK(pwrite(m.fd,page,4096,17*4096)==4096);
    CHECK(core->mount(&h,&mount,&info)!=IFS_FS_OK && !mount && m.writes==before);
    page[4095]^=128;
    CHECK(pwrite(m.fd,page,4096,17*4096)==4096 && !fsync(m.fd));
    printf("ReiserFS 4 flush faults, 2 replays, corrupted journal and bitmap rejected, %u-byte sectors PASS\n",m.sector);
    result=0;
done:
    close(m.fd);
    dlclose(lib);
    return result;
}
