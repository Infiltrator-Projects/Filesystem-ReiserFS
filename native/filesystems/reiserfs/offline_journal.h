/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Single-transaction ReiserFS journal. Descriptors list the superblock,
 * bitmaps and all formatted tree nodes. No unformatted data is overwritten
 * in place. A matching descriptor and commit are both required for replay. */
static unsigned count_pages(const Medium *m){return 2+m->maps+m->leaves;}
static unsigned location(const Medium *m,unsigned i)
{
    if(!i)return SUPER;
    if(i<=m->maps)return map_location(i-1);
    return ROOT+(i-1-m->maps);
}
static uint8_t *page_at(Medium *m,unsigned i)
{
    if(!i)return m->sb;
    if(i<=m->maps)return m->pages[i-1];
    if(i==1+m->maps)return m->root;
    return m->leaf[i-2-m->maps];
}
static unsigned journal_at(const Medium *m,unsigned off)
{return LOG+(u32(m->jh+4)+off)%LOG_SIZE;}
static unsigned next_tid(const Medium *m)
{return u32(m->jh)?u32(m->jh)+1:10;}
static unsigned mount_id(const Medium *m)
{return u32(m->jh+8)?u32(m->jh+8):10;}
static void descriptor(Medium *m,uint8_t *p,unsigned n)
{
    zero(p,B);put32(p,next_tid(m));put32(p+4,n);put32(p+8,mount_id(m));
    for(unsigned i=0;i<n;i++)put32(p+12+4*i,location(m,i));
    copy(p+B-12,"ReIsErLB",8);
}
static void commit_record(Medium *m,uint8_t *p,unsigned n)
{zero(p,B);put32(p,next_tid(m));put32(p+4,n);}
static int sync_home(Medium *m)
{
    for(unsigned i=1;i<count_pages(m);i++){
        int rc=write_checked(m,location(m,i),page_at(m,i));if(rc)return rc;
    }
    int rc=write_checked(m,SUPER,m->sb);return rc?rc:barrier(m);
}
static int finish_transaction(Medium *m)
{
    int rc=sync_home(m);if(rc)return rc;
    put32(m->jh,next_tid(m));
    put32(m->jh+4,journal_at(m,count_pages(m)+2)-LOG);
    put32(m->jh+8,mount_id(m));
    rc=write_checked(m,JH,m->jh);return rc?rc:barrier(m);
}
static int commit_tree(Medium *m)
{
    int rc=rebuild(m);if(rc)return rc;
    if(u32(m->jh)>=UINT32_MAX-1)return IFS_FS_UNSUPPORTED;
    unsigned n=count_pages(m);
    uint8_t p[B];zero(p,B);
    /* Invalidate old ring contents at both transaction boundaries. */
    rc=write_checked(m,journal_at(m,0),p);if(rc)return rc;
    rc=write_checked(m,journal_at(m,n+2),p);if(rc)return rc;
    for(unsigned i=0;i<n;i++){
        rc=write_checked(m,journal_at(m,i+1),page_at(m,i));if(rc)return rc;
    }
    rc=barrier(m);if(rc)return rc;
    commit_record(m,p,n);
    rc=write_checked(m,journal_at(m,n+1),p);if(rc)return rc;
    descriptor(m,p,n);
    rc=write_checked(m,journal_at(m,0),p);if(rc)return rc;
    rc=barrier(m);return rc?rc:finish_transaction(m);
}
/* Decode bounded items into runs, then regenerate and compare every
 * byte before trusting either a live tree or a pending transaction. */
static int read_names(Medium *m,const uint8_t *p,unsigned n,unsigned entries)
{
    if(entries!=2+m->files||n<16*entries)return IFS_FS_CORRUPT;
    for(unsigned i=0;i<entries;i++){
        unsigned id=u32(p+i*16+8),at=u16(p+i*16+12);
        if(at>=n||at<16*entries)return IFS_FS_CORRUPT;
        unsigned size=n-at;n=at;
        if(i<2)continue;
        if(id<3||id>=3+m->files)return IFS_FS_CORRUPT;
        while(size&&!p[at+size-1])size--;
        Regular *f=m->file+id-3;
        if(f->name[0]||!size||size>MAX_NAME)return IFS_FS_CORRUPT;
        char path[258]="/";copy(path+1,p+at,size);path[size+1]=0;
        unsigned len;
        if(safe_name(path,&len)||len!=size)return IFS_FS_UNSUPPORTED;
        copy(f->name,path+1,size);f->node=id;
    }
    return IFS_FS_OK;
}
static int parse_leaf(Medium *m,const uint8_t *p,unsigned *cursor)
{
    unsigned n=u16(p+2);
    if(u16(p)!=1||!n||n>(B-HEADER)/IH)return IFS_FS_CORRUPT;
    for(unsigned i=0;i<n;i++,(*cursor)++){
        const uint8_t *h=p+HEADER+IH*i;
        unsigned at=u16(h+20),len=u16(h+18),id=u32(h+4);
        if(at<HEADER+n*IH||at>=B||!len||len>B-at)return IFS_FS_CORRUPT;
        const uint8_t *q=p+at;
        if(!*cursor){
            if(len!=44||id!=2)return IFS_FS_UNSUPPORTED;
            m->stamp=u32(q+24);m->uid=u32(q+16);m->gid=u32(q+20);
        }else if(*cursor==1){
            int rc=read_names(m,q,len,u16(h+16));if(rc)return rc;
        }else{
            if(id<3||id>=3+m->files)return IFS_FS_UNSUPPORTED;
            Regular *f=m->file+id-3;
            if(!u64(h+8)){
                if(len!=44)return IFS_FS_UNSUPPORTED;
                f->size=u64(q+8);f->stamp=u32(q+24);
                if(f->size>(uint64_t)m->total*B)return IFS_FS_CORRUPT;
            }else{
                if(len%4||u32(h+12)!=0x10000000)return IFS_FS_UNSUPPORTED;
                for(unsigned j=0;j<len;j+=4){
                    unsigned key=u32(q+j);
                    if(!contains_run(m,key,1))return IFS_FS_CORRUPT;
                    Span *end=f->runs+f->number;
                    if(f->number&&end[-1].key+end[-1].n==key)end[-1].n++;
                    else{
                        if(f->number>=RUN_MAX)return IFS_FS_UNSUPPORTED;
                        *end=(Span){key,1};f->number++;
                    }
                }
            }
        }
    }
    return IFS_FS_OK;
}
static int validate_tree(Medium *m)
{
    if(u32(m->sb+208)<3||u32(m->sb+208)>3+FILE_MAX)return IFS_FS_UNSUPPORTED;
    m->files=u32(m->sb+208)-3;
    unsigned cursor=0;
    for(unsigned i=0;i<(m->leaves?m->leaves:1u);i++){
        int rc=parse_leaf(m,m->leaves?m->leaf[i]:m->root,&cursor);if(rc)return rc;
    }
    if(cursor<2+m->files)return IFS_FS_CORRUPT;
    Medium *q=allocate_medium(m->host);if(!q)return IFS_FS_NO_MEMORY;
    q->host=m->host;q->base=m->base;q->maps=m->maps;q->total=m->total;
    q->stamp=m->stamp;q->uid=m->uid;q->gid=m->gid;q->files=m->files;
    copy(q->file,m->file,sizeof(m->file));
    copy(q->sb+28,m->jh+28,4);copy(q->sb+84,m->sb+84,44);
    int rc=rebuild(q);
    if(!rc&&q->leaves!=m->leaves)rc=IFS_FS_UNSUPPORTED;
    for(unsigned i=0;!rc&&i<count_pages(m);i++)
        if(!same(page_at(q,i),page_at(m,i),B))rc=IFS_FS_CORRUPT;
    if(!rc)m->free=q->free;
    drop(m->host,q);return rc;
}
