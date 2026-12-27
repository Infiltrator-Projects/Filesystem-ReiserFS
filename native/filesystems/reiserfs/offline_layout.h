/* SPDX-License-Identifier: GPL-3.0-or-later
 * ReiserFS 3.6 with 4 KiB blocks, a 64 KiB superblock, distributed
 * bitmaps, the internal journal and ordinary unformatted data blocks.
 * A bounded B+tree has a single leaf or one internal root plus leaves. */
enum { B=4096, AG=32768, MAX_MAPS=16, FILE_MAX=32, RUN_MAX=128,
       SUPER=16, LOG=18, LOG_SIZE=8192, JH=LOG+LOG_SIZE,
       ROOT=JH+1, LEAVES=160, BASE=ROOT+1+LEAVES };
typedef struct {unsigned key,n;} Span;
typedef struct {
    unsigned node,number,stamp;
    uint64_t size;
    Span runs[RUN_MAX];
    char name[256];
} Regular;
typedef struct {
    const IfsFsHostRuntimeV2 *host;
    unsigned total,free,maps,base,files,pending,leaves,stamp,uid,gid;
    uint8_t sb[B],jh[B],pages[MAX_MAPS][B],root[B],leaf[LEAVES][B];
    Regular file[FILE_MAX];
} Medium;
static void put16(uint8_t*p,uint32_t x){p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8);}
static void put32(uint8_t*p,uint32_t x){put16(p,x);put16(p+2,x>>16);}
static void put64(uint8_t*p,uint64_t x){put32(p,(uint32_t)x);put32(p+4,(uint32_t)(x>>32));}
static void drop(const IfsFsHostRuntimeV2 *h,void *p){if(p)h->release(h->context,p);}
static int cancelled_update(const Medium *m)
{return m->host->cancelled&&m->host->cancelled(m->host->context);}
static unsigned block_count(uint64_t n){return (unsigned)((n+B-1)/B);}
static int shape(Medium *m,const IfsFsHostRuntimeV2 *h)
{
    if(h->logical_sector_bytes>B||h->volume_bytes%(B*AG)||h->volume_bytes<B*AG||
       h->volume_bytes>(UINT64_C(2)<<30))return IFS_FS_UNSUPPORTED;
    m->host=h;m->total=(unsigned)(h->volume_bytes/B);m->maps=m->total/AG;
    m->base=BASE;
    return IFS_FS_OK;
}
static int contains_run(const Medium *m,unsigned start,unsigned n)
{return start>=m->base&&start<=m->total&&n<=m->total-start;}
static unsigned available(const Medium *m,unsigned b)
{return !(m->pages[b/AG][(b%AG)/8]&(1u<<(b%8)));}
static int all_free(const Medium *m,unsigned b,unsigned n)
{
    if(!contains_run(m,b,n))return 0;
    for(unsigned i=0;i<n;i++)if(!available(m,b+i))return 0;
    return 1;
}
static void assign(Medium *m,unsigned b,int clear)
{
    uint8_t *p=m->pages[b/AG]+(b%AG)/8,mask=(uint8_t)(1u<<(b%8));
    if(clear)*p&=(uint8_t)~mask;else *p|=mask;
}
static unsigned now(const Medium *m)
{
    if(!m->host->realtime_ns)return 0;
    return (unsigned)(m->host->realtime_ns(m->host->context)/1000000000u);
}
static unsigned namelen(const char *s){unsigned n=0;while(s[n])n++;return n;}
static int safe_name(const char *path,unsigned *len)
{
    if(!path||*path!='/'||!path[1])return IFS_FS_INVALID;
    unsigned n=0;
    while(path[n+1]){
        uint8_t c=(uint8_t)path[++n];
        if(n>MAX_NAME||c<32||c>126||c=='/'||c==92)return IFS_FS_UNSUPPORTED;
    }
    if((n==1&&path[1]=='.')||(n==2&&same(path+1,"..",2)))return IFS_FS_INVALID;
    if(n==14&&same(path+1,".reiserfs_priv",14))return IFS_FS_ACCESS;
    *len=n;return IFS_FS_OK;
}
static int lookup_regular(const Medium *m,const char *name)
{
    unsigned n=namelen(name);
    for(unsigned i=0;i<m->files;i++)
        if(namelen(m->file[i].name)==n&&same(m->file[i].name,name,n))return (int)i;
    return -1;
}
static int read_block_at(const Medium *m,unsigned b,void *p)
{return ifs_fs_host_read_bytes_v2(m->host,(uint64_t)b*B,p,B);}
static int write_checked(const Medium *m,unsigned b,const void *p)
{
    if(cancelled_update(m))return IFS_FS_BUSY;
    uint8_t check[B];uint64_t off=(uint64_t)b*B;
    int rc=ifs_fs_host_write_bytes_v2(m->host,off,p,B);
    if(!rc)rc=read_block_at(m,b,check);
    return rc?rc:same(check,p,B)?IFS_FS_OK:IFS_FS_IO_ERROR;
}
static int barrier(Medium *m)
{return m->host->flush(m->host->context)?IFS_FS_IO_ERROR:IFS_FS_OK;}
static Medium *allocate_medium(const IfsFsHostRuntimeV2 *h)
{
    Medium *m=h->allocate(h->context,sizeof(*m));
    if(m)zero(m,sizeof(*m));
    return m;
}
static unsigned map_location(unsigned i){return i?i*AG:SUPER+1;}
static void init_params(uint8_t *p,unsigned magic)
{
    put32(p,LOG);put32(p+8,LOG_SIZE);put32(p+12,1024);
    put32(p+16,magic);put32(p+20,900);put32(p+24,30);
}
/* Reconstruct every allocation with no deferred frees. Block zero of
 * each additional 32768-block region stores the region's bitmap. */
static int rebuild_map(Medium *m)
{
    zero(m->pages,sizeof(m->pages));
    unsigned used=ROOT+1+m->leaves;
    for(unsigned i=0;i<used;i++)assign(m,i,0);
    for(unsigned i=1;i<m->maps;i++){assign(m,map_location(i),0);used++;}
    for(unsigned i=0;i<m->files;i++){
        const Regular *f=m->file+i;
        if(f->size>(uint64_t)m->total*B)return IFS_FS_CORRUPT;
        unsigned blocks=0;
        for(unsigned j=0;j<f->number;j++){
            Span r=f->runs[j];
            if(!r.n||!all_free(m,r.key,r.n))return IFS_FS_CORRUPT;
            for(unsigned k=0;k<r.n;k++)assign(m,r.key+k,0);
            blocks+=r.n;
        }
        if(blocks!=block_count(f->size))return IFS_FS_CORRUPT;
        used+=blocks;
    }
    m->free=m->total-used;return IFS_FS_OK;
}
static void super_fields(Medium *m)
{
    uint8_t *s=m->sb;
    put32(s,m->total);put32(s+4,m->free);put32(s+8,ROOT);
    init_params(s+12,u32(s+28));put16(s+44,B);
    put16(s+46,972);put16(s+48,2);put16(s+50,1);
    copy(s+52,"ReIsEr2Fs",9);
    put32(s+64,3);put16(s+68,m->leaves?3:2);
    put16(s+70,m->maps);put16(s+72,2);put32(s+80,1);
    put32(s+204,1);put32(s+208,m->files+3);
}
