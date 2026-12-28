/* SPDX-License-Identifier: GPL-3.0-or-later */
typedef struct {unsigned node,start,blocks,gap,move;uint64_t size;} Placement;
typedef struct {unsigned count,done;uintptr_t token;Placement files[FILE_MAX];} Schedule;
static uintptr_t plan_serial;
static int pin(void *handle,int writing,int dirty,Volume **out)
{
    Volume *v=by_token(handle);if(!v)return IFS_FS_INVALID;
    if(writing&&(v->host.capabilities&IFS_FS_HOST_READ_ONLY))return IFS_FS_ACCESS;
    if(v->dirty&&!dirty)return IFS_FS_BUSY;
    *out=v;return IFS_FS_OK;
}
static int unpin(Volume *v,Medium *m,int rc)
{drop(&v->host,m);return rc;}
static void refresh(Volume *v,const Medium *m)
{
    copy(v->bitmap,m->pages,m->maps*B);v->height=m->leaves?2:1;v->free_blocks=m->free;
}
static int offline_mount(const IfsFsHostRuntimeV2 *h,void **out,IfsFsVolumeInfoV2 *o)
{
    if(!out||!o||o->structure_bytes<sizeof(*o))return IFS_FS_INVALID;
    *out=NULL;if(!ifs_fs_host_v2_valid(h))return IFS_FS_INVALID;
    int writer=!(h->capabilities&IFS_FS_HOST_READ_ONLY);
    for(unsigned i=0;i<SLOTS;i++)
        if(slots[i].token&&(writer||!(slots[i].host.capabilities&IFS_FS_HOST_READ_ONLY)))return IFS_FS_BUSY;
    if(!writer)return mount_impl(h,out,o);
    if(generation==UINTPTR_MAX)return IFS_FS_BUSY;
    Medium *m=NULL;int rc=open_medium(h,1,&m);if(rc)return rc;
    Volume v={0};size_t n=h->structure_bytes<sizeof(*h)?h->structure_bytes:sizeof(*h);
    copy(&v.host,h,n);v.host.structure_bytes=(uint32_t)n;
    v.blocks=m->total;v.block=B;v.root=ROOT;v.journal=LOG;v.jlen=LOG_SIZE;
    v.super=SUPER;v.variant=2;
    copy(v.label,m->sb+100,16);v.dirty=m->pending;
    v.bitmap=h->allocate(h->context,m->maps*B);
    if(!v.bitmap){drop(h,m);return IFS_FS_NO_MEMORY;}
    refresh(&v,m);drop(h,m);v.token=++generation;slots[0]=v;
    *out=(void*)v.token;info(&v,o);return IFS_FS_OK;
}
static Medium *duplicate(const Medium *m)
{
    Medium *q=m->host->allocate(m->host->context,sizeof(*m));
    if(q)copy(q,m,sizeof(*m));
    return q;
}
static int submit(Volume *s,Medium *m,Medium *next)
{
    int rc=commit_tree(next);
    if(!rc){copy(m,next,sizeof(*m));refresh(s,m);}
    else s->dirty=1;
    drop(m->host,next);return rc;
}
static int check_impl(void *handle,uint32_t flags,uint64_t *errors)
{
    if(!errors||flags)return IFS_FS_INVALID;
    *errors=0;Volume *s;int rc=pin(handle,0,0,&s);if(rc)return rc;
    Medium *m=NULL;rc=open_medium(&s->host,0,&m);
    if(rc==IFS_FS_CORRUPT)*errors=1;
    return unpin(s,m,rc);
}
static int recover_impl(void *handle,uint32_t flags,uint64_t *count)
{
    if(!count||flags)return IFS_FS_INVALID;
    *count=0;Volume *s;int rc=pin(handle,1,1,&s);if(rc)return rc;
    Medium *m=NULL;rc=s->schedule?IFS_FS_BUSY:open_medium(&s->host,2,&m);
    if(!rc){*count=m->pending;s->dirty=0;refresh(s,m);}
    return unpin(s,m,rc);
}
static int sync_impl(void *handle)
{
    Volume *s;int rc=pin(handle,1,0,&s);if(rc)return rc;
    return s->host.flush(s->host.context)?IFS_FS_IO_ERROR:IFS_FS_OK;
}
static int create_impl(void *handle,const char *path,uint32_t type)
{
    if(type!=IFS_FS_ENTRY_FILE)return IFS_FS_UNSUPPORTED;
    unsigned n;int rc=safe_name(path,&n);if(rc)return rc;
    Volume *s;rc=pin(handle,1,0,&s);if(rc)return rc;
    Medium *m=NULL;rc=s->schedule?IFS_FS_BUSY:open_medium(&s->host,0,&m);
    if(rc)return unpin(s,m,rc);
    if(lookup_regular(m,path+1)>=0)return unpin(s,m,IFS_FS_EXISTS);
    if(m->files==FILE_MAX||!m->free)return unpin(s,m,IFS_FS_NO_SPACE);
    unsigned i=m->files++;
    Regular *f=m->file+i;f->node=3+i;copy(f->name,path+1,n);
    m->stamp=f->stamp=now(m);
    rc=commit_tree(m);
    if(rc)s->dirty=1;
    else refresh(s,m);
    return unpin(s,m,rc);
}
static int copy_ranges(Medium *m,Medium *next,unsigned file,uint64_t at,
                       const uint8_t *src,unsigned bytes,unsigned dest)
{
    Regular *f=m->file+file;uint64_t size=!bytes&&!dest?at:(f->size>at+bytes?f->size:at+bytes);
    if(size>UINT32_MAX)return IFS_FS_UNSUPPORTED;
    unsigned count=block_count(size),old=block_count(f->size);
    if(count>old&&count-old>m->free)return IFS_FS_NO_SPACE;
    unsigned run=0,offset=0,search=m->base,nr=0;
    Span replacement[RUN_MAX];uint8_t buffer[B];
    for(unsigned i=0;i<count;i++){
        if(cancelled_update(m))return IFS_FS_BUSY;
        unsigned block=0;
        if(i<old){
            const Span *x=f->runs+run;
            block=x->key+offset;
            if(++offset==x->n){run++;offset=0;}
        }
        uint64_t a=(uint64_t)i*B,z=a+B;
        if(dest||!block||(a<at+bytes&&z>at)||(f->size>a&&f->size<z&&size>f->size)){
            if(block){
                int rc=read_block_at(m,block,buffer);if(rc)return rc;
                assign(next,block,1);
                if(z>f->size)zero(buffer+(f->size-a),(size_t)(z-f->size));
            }else zero(buffer,B);
            if(dest)block=dest+i;
            else{
                while(search<m->total&&!available(m,search))search++;
                if(search>=m->total)return IFS_FS_NO_SPACE;
                block=search++;
            }
            if(!contains_run(m,block,1)||!available(m,block))return IFS_FS_CORRUPT;
            if(bytes&&a<at+bytes&&z>at){
                uint64_t begin=a>at?a:at,end=z<at+bytes?z:at+bytes;
                copy(buffer+(begin-a),src+(begin-at),(size_t)(end-begin));
            }
            int rc=write_checked(m,block,buffer);if(rc)return rc;
            assign(next,block,0);
        }
        if(nr&&block%AG&&replacement[nr-1].key+replacement[nr-1].n==block)replacement[nr-1].n++;
        else{
            if(nr==RUN_MAX)return IFS_FS_NO_SPACE;
            replacement[nr++]=(Span){block,1};
        }
    }
    /* Reclaim the old suffix only in the journalled after-image. */
    for(;run<f->number;run++,offset=0)
        for(unsigned j=offset;j<f->runs[run].n;j++)assign(next,f->runs[run].key+j,1);
    next->free=next->free+old-count;
    Regular *result=next->file+file;
    result->size=size;result->number=nr;copy(result->runs,replacement,nr*sizeof(Span));
    if(!dest)result->stamp=now(next);
    return IFS_FS_OK;
}
static int change_file(Volume *s,Medium *m,unsigned file,uint64_t at,
                       const void *src,unsigned bytes,unsigned dest)
{
    Medium *next=duplicate(m);if(!next)return IFS_FS_NO_MEMORY;
    int rc=copy_ranges(m,next,file,at,src,bytes,dest);
    if(rc){drop(m->host,next);return rc;}
    return submit(s,m,next);
}
static int write_impl(void *handle,const char *path,uint64_t at,const void *src,uint32_t n)
{
    unsigned length;int rc=safe_name(path,&length);if(rc)return rc;
    if(!src&&n)return IFS_FS_INVALID;
    Volume *s;rc=pin(handle,1,0,&s);if(rc)return rc;
    const IfsFsHostRuntimeV2 *h=&s->host;
    if(at>h->volume_bytes||n>h->volume_bytes-at)return unpin(s,NULL,IFS_FS_INVALID);
    Medium *m=NULL;rc=s->schedule?IFS_FS_BUSY:open_medium(h,0,&m);
    if(rc)return unpin(s,m,rc);
    int file=lookup_regular(m,path+1);
    if(file<0)rc=IFS_FS_NOT_FOUND;
    else if(n)rc=change_file(s,m,(unsigned)file,at,src,n,0);
    return unpin(s,m,rc);
}

static int edit_file(void *handle,const char *path,const char *to,uint64_t size,unsigned op)
{
    unsigned n;int rc=safe_name(path,&n);if(rc)return rc;
    if(op==IFS_FS_CORE_RENAME){rc=safe_name(to,&n);if(rc)return rc;}
    Volume *s;rc=pin(handle,1,0,&s);if(rc)return rc;
    Medium *m=NULL;rc=s->schedule?IFS_FS_BUSY:open_medium(&s->host,0,&m);
    if(rc)return unpin(s,m,rc);
    int index=lookup_regular(m,path+1);
    if(index<0)return unpin(s,m,IFS_FS_NOT_FOUND);
    unsigned i=(unsigned)index;
    if(op==IFS_FS_CORE_TRUNCATE){
        if(size>s->host.volume_bytes)return unpin(s,m,IFS_FS_NO_SPACE);
        rc=size==m->file[i].size?IFS_FS_OK:change_file(s,m,i,size,NULL,0,0);
        return unpin(s,m,rc);
    }
    Regular *f=m->file+i;
    if(op==IFS_FS_CORE_RENAME){
        int other=lookup_regular(m,to+1);
        if(other>=0)return unpin(s,m,other==index?IFS_FS_OK:IFS_FS_EXISTS);
        zero(f->name,sizeof f->name);copy(f->name,to+1,n);
    }else{
        /* Rebuild the compact object ID map and leaf keys together. */
        for(unsigned r=0;r<f->number;r++)
            for(unsigned b=0;b<f->runs[r].n;b++)assign(m,f->runs[r].key+b,1);
        m->free+=block_count(f->size);
        unsigned last=--m->files;
        if(i!=last){*f=m->file[last];f->node=3+i;}
    }
    m->stamp=now(m);rc=commit_tree(m);
    if(rc)s->dirty=1;else refresh(s,m);
    return unpin(s,m,rc);
}
