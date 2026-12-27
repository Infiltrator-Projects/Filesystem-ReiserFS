/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ReiserFS uses the old directory key format even on 3.6 media. */
static unsigned name_offset(const char *name)
{
    unsigned h=0;
    for(unsigned i=0;name[i];i++){
        unsigned c=(uint8_t)name[i];
        h=11u*(h+c*16u+c/16u);
    }
    return (h&0x7fffff80u)?h&0x7fffff80u:128;
}
static unsigned padded(unsigned n){return (n+7)&~7u;}
typedef struct {const char *s;unsigned id,key,n;} DirKey;
static int pack_directory(Medium *m,uint8_t *p,unsigned *bytes)
{
    DirKey items[FILE_MAX+2]={{".",2,1,1},{"..",1,2,2}};
    unsigned total=48;
    for(unsigned i=0;i<m->files;i++){
        Regular *f=m->file+i;
        unsigned n=namelen(f->name),off=name_offset(f->name);
        total+=16+padded(n);
        if(total>B-HEADER-2*IH-44)return IFS_FS_NO_SPACE;
        unsigned j=2;
        while(j<i+2&&items[j].key<=off){
            if(items[j].key==off){
                if(items[j].n==n&&same(items[j].s,f->name,n))return IFS_FS_CORRUPT;
                if((off&127)==127)return IFS_FS_NO_SPACE;
                off++;
            }
            j++;
        }
        for(unsigned k=i+2;k>j;k--)items[k]=items[k-1];
        items[j]=(DirKey){f->name,i+3,off,n};
    }
    unsigned end=total;
    zero(p,total);
    for(unsigned i=0;i<m->files+2;i++){
        DirKey d=items[i];uint8_t *h=p+16*i;
        end-=padded(d.n);
        put32(h,d.key);put32(h+4,i==0?1:i==1?0:2);put32(h+8,d.id);
        put16(h+12,end);put16(h+14,4);copy(p+end,d.s,d.n);
    }
    *bytes=total;return IFS_FS_OK;
}
static uint8_t *new_leaf(Medium *m)
{
    if(m->leaves==LEAVES)return NULL;
    uint8_t *p=m->leaf[m->leaves++];
    zero(p,B);put16(p,1);put16(p+4,B-HEADER);return p;
}
/* The caller reserves length + IH before packing each item. */
static uint8_t *put_item(uint8_t *p,unsigned dir,unsigned id,unsigned off,
                         unsigned kind,unsigned length,unsigned aux)
{
    unsigned count=u16(p+2),free=u16(p+4);
    uint8_t *head=p+HEADER+count*IH;
    unsigned loc=HEADER+count*IH+free-length;
    put32(head,dir);put32(head+4,id);put32(head+8,off);
    put32(head+12,kind==3?500:kind<<28);
    put16(head+16,aux);put16(head+18,length);put16(head+20,loc);put16(head+22,kind==3?0:1);
    put16(p+2,count+1);put16(p+4,free-IH-length);
    return p+loc;
}
static void put_stat(uint8_t *p,unsigned id,uint64_t size,unsigned stamp)
{
    int root=id==2;
    uint8_t *s=put_item(p,root?1:2,id,0,0,44,0);
    put16(s,root?0040755:0100644);put32(s+4,root?3:1);put64(s+8,size);
    put32(s+24,stamp);put32(s+28,stamp);put32(s+32,stamp);
    put32(s+36,root?(unsigned)((size+511)/512):block_count(size)*8);
}
static int put_regular(Medium *m,unsigned i)
{
    Regular *f=m->file+i;
    uint8_t *leaf=m->leaf[m->leaves-1];
    if(u16(leaf+4)<IH+44+(f->size?IH+4:0)){
        leaf=new_leaf(m);if(!leaf)return IFS_FS_NO_SPACE;
    }
    put_stat(leaf,i+3,f->size,f->stamp);
    unsigned count=block_count(f->size),run=0,rpos=0;
    for(unsigned done=0;done<count;){
        unsigned n=(u16(leaf+4)-IH)/4;
        if(n>count-done)n=count-done;
        uint8_t *q=put_item(leaf,2,i+3,done*B+1,1,4*n,0);
        for(unsigned j=0;j<n;j++){
            if(run>=f->number)return IFS_FS_CORRUPT;
            Span x=f->runs[run];
            put32(q+4*j,x.key+rpos);
            if(++rpos==x.n){run++;rpos=0;}
        }
        done+=n;
        if(done<count){leaf=new_leaf(m);if(!leaf)return IFS_FS_NO_SPACE;}
    }
    return IFS_FS_OK;
}
static int rebuild(Medium *m)
{
    uint8_t directory[B];unsigned bytes;
    int rc=pack_directory(m,directory,&bytes);if(rc)return rc;
    m->leaves=0;
    uint8_t *p=new_leaf(m);
    put_stat(p,2,bytes,m->stamp);
    put32(p+B-44+16,m->uid);put32(p+B-44+20,m->gid);
    copy(put_item(p,1,2,1,3,bytes,m->files+2),directory,bytes);
    for(unsigned i=0;i<m->files;i++){
        rc=put_regular(m,i);if(rc)return rc;
    }
    if(m->leaves==1){copy(m->root,p,B);m->leaves=0;}
    else{
        unsigned n=m->leaves-1;
        p=m->root;zero(p,B);put16(p,2);put16(p+2,n);
        put16(p+4,B-HEADER-16*n-8*m->leaves);
        for(unsigned i=0;i<m->leaves;i++){
            uint8_t *child=p+HEADER+16*n+8*i;
            if(i)copy(p+HEADER+16*(i-1),m->leaf[i]+HEADER,16);
            put32(child,ROOT+1+i);put16(child+4,B-HEADER-u16(m->leaf[i]+4));
        }
    }
    rc=rebuild_map(m);if(!rc)super_fields(m);
    return rc;
}
