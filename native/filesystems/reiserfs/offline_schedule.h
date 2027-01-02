/* SPDX-License-Identifier: GPL-3.0-or-later */
static int plan_item(Medium *m,unsigned file,unsigned policy,Schedule *p)
{
    const Regular *f=m->file+file;
    if(!f->number)return IFS_FS_OK;
    unsigned count=block_count(f->size),gap=policy?(count+9)/10:0;
    unsigned start=f->runs[0].key;
    int moving=f->number!=1||!all_free(m,start+count,gap);
    if(moving){
        unsigned run=0;start=0;
        for(unsigned b=m->base;b<m->total;b++){
            if(!(b%AG))run=0;
            if(!available(m,b))run=0;
            else if(++run==count+gap){start=b+1-run;break;}
        }
        if(!start)return IFS_FS_NO_SPACE;
        for(unsigned j=0;j<f->number;j++){
            Span r=f->runs[j];
            for(unsigned k=0;k<r.n;k++)assign(m,r.key+k,1);
        }
    }
    for(unsigned k=0;k<count+gap;k++)assign(m,start+k,0);
    p->files[p->count++]=(Placement){f->node,start,count,gap,(unsigned)moving,f->size};
    return IFS_FS_OK;
}
static int placement_plan(void *handle,const char *path,uint32_t policy,void **out)
{
    if(!out)return IFS_FS_INVALID;
    /* Analysis computes a plan without writing. Execution requires
     * a new plan on an exclusive writer mount. */
    *out=NULL;if(!path||*path!='/'||(policy!=0&&policy!=10))return IFS_FS_INVALID;
    Volume *s;int rc=pin(handle,0,0,&s);if(rc)return rc;
    const IfsFsHostRuntimeV2 *h=&s->host;
    Medium *m=NULL;rc=s->schedule||plan_serial==UINTPTR_MAX?IFS_FS_BUSY:open_medium(h,0,&m);
    if(rc)return unpin(s,m,rc);
    Schedule *p=h->allocate(h->context,sizeof(*p));
    if(!p)return unpin(s,m,IFS_FS_NO_MEMORY);
    zero(p,sizeof(*p));p->token=++plan_serial;
    if(path[1]){
        unsigned length;rc=safe_name(path,&length);
        if(!rc){
            int file=lookup_regular(m,path+1);
            rc=file<0?IFS_FS_NOT_FOUND:plan_item(m,(unsigned)file,policy,p);
        }
    }else for(unsigned i=0;!rc&&i<m->files;i++)rc=plan_item(m,i,policy,p);
    if(rc)drop(h,p);
    else{s->schedule=p;*out=(void *)p->token;}
    return unpin(s,m,rc);
}
static int placement_run(void *handle,void *token,uint64_t *moved)
{
    Volume *s;int rc=pin(handle,1,0,&s);if(rc)return rc;
    Schedule *p=s->schedule;
    if(!p||p->token!=(uintptr_t)token)return unpin(s,NULL,IFS_FS_INVALID);
    if(!moved&&p->done!=p->count)return unpin(s,NULL,IFS_FS_BUSY);
    Medium *m=NULL;rc=open_medium(&s->host,0,&m);
    if(rc)return unpin(s,NULL,rc);
    for(unsigned i=0;i<p->count;i++){
        const Placement *x=p->files+i;
        unsigned file=x->node-3;
        if(file>=m->files||m->file[file].size!=x->size){rc=IFS_FS_BUSY;break;}
        if(moved&&p->done==i){
            if(x->move){
                if(!all_free(m,x->start,x->blocks+x->gap)){rc=IFS_FS_BUSY;break;}
                rc=change_file(s,m,file,0,NULL,0,x->start);if(rc)break;
                *moved+=x->size;
            }
            p->done++;
        }
        Regular *f=m->file+file;
        if(f->number!=1||f->runs[0].key!=x->start||
           !all_free(m,x->start+x->blocks,x->gap)){rc=IFS_FS_CORRUPT;break;}
    }
    return unpin(s,m,rc);
}
static int placement_execute(void *handle,void *token,uint64_t *moved)
{
    if(!moved)return IFS_FS_INVALID;
    *moved=0;return placement_run(handle,token,moved);
}
static int placement_verify(void *handle,void *token){return placement_run(handle,token,NULL);}
static void placement_release(void *handle,void *token)
{
    Volume *s;if(pin(handle,0,1,&s))return;
    Schedule *p=s->schedule;
    if(p&&p->token==(uintptr_t)token){s->schedule=NULL;drop(&s->host,p);}
    (void)unpin(s,NULL,IFS_FS_OK);
}
