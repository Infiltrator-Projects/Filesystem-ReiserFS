/* SPDX-License-Identifier: GPL-3.0-or-later */
static int load_generation(Medium *m)
{
    uint8_t expected[B],block[B];
    int rc=read_block_at(m,JH,m->jh);if(rc)return rc;
    zero(expected,B);copy(expected,m->jh,12);init_params(expected+12,u32(m->jh+28));
    if(!same(expected,m->jh,B)||u32(m->jh+4)>=LOG_SIZE||u32(m->jh)==UINT32_MAX)
        return IFS_FS_UNSUPPORTED;
    unsigned n=2+m->maps;
    rc=read_block_at(m,journal_at(m,0),block);if(rc)return rc;
    zero(expected,B);
    if(!same(block,expected,B)){
        n=u32(block+4);
        if(n<2+m->maps||n>2+m->maps+LEAVES)return IFS_FS_CORRUPT;
        descriptor(m,expected,n);
        if(!same(expected,block,B))return IFS_FS_CORRUPT;
        commit_record(m,expected,n);
        rc=read_block_at(m,journal_at(m,n+1),block);if(rc)return rc;
        if(!same(expected,block,B))return IFS_FS_CORRUPT;
        m->pending=1;
    }
    for(unsigned i=0;i<n;i++){
        unsigned b=m->pending?journal_at(m,i+1):location(m,i);
        rc=read_block_at(m,b,page_at(m,i));if(rc)return rc;
        if(i==1+m->maps){
            unsigned level=u16(m->root);
            if(level==2){
                m->leaves=u16(m->root+2)+1;
                if(m->leaves<2||m->leaves>LEAVES)return IFS_FS_UNSUPPORTED;
            }else if(level!=1)return IFS_FS_UNSUPPORTED;
            if(m->pending&&n!=count_pages(m))return IFS_FS_CORRUPT;
            n=count_pages(m);
        }
    }
    if(!same(m->sb+52,"ReIsEr2Fs",9))return IFS_FS_UNSUPPORTED;
    if(m->pending){
        /* Reject foreign journal contents even if the logged tree is
         * internally usable. Immutable geometry and UUID must match. */
        rc=read_block_at(m,SUPER,block);if(rc)return rc;
        if(!same(block,m->sb,4)||!same(block+8,m->sb+8,60)||
           !same(block+70,m->sb+70,138)||!same(block+212,m->sb+212,B-212))
            return IFS_FS_CORRUPT;
    }
    return validate_tree(m);
}
static int open_medium(const IfsFsHostRuntimeV2 *h,int replay,Medium **out)
{
    *out=NULL;
    Medium *m=allocate_medium(h);if(!m)return IFS_FS_NO_MEMORY;
    int rc=shape(m,h);
    if(!rc)rc=load_generation(m);
    if(!rc&&m->pending){
        if(!replay)rc=IFS_FS_BUSY;
        else if(replay==2)rc=(h->capabilities&IFS_FS_HOST_READ_ONLY)?IFS_FS_ACCESS:finish_transaction(m);
    }
    if(rc)drop(h,m);else *out=m;
    return rc;
}
static int format_impl(const IfsFsHostRuntimeV2 *h,uint32_t variant,const char *label,uint32_t flags)
{
    if(!ifs_fs_host_v2_valid(h))return IFS_FS_INVALID;
    if(h->capabilities&IFS_FS_HOST_READ_ONLY)return IFS_FS_ACCESS;
    if(variant!=2||flags)return IFS_FS_UNSUPPORTED;
    for(unsigned i=0;i<SLOTS;i++)if(slots[i].token)return IFS_FS_BUSY;
    if(!label)label="";
    for(unsigned i=0;label[i];i++)if(i>=16||label[i]<32||label[i]>126||label[i]=='/')
        return IFS_FS_INVALID;
    Medium *m=allocate_medium(h);if(!m)return IFS_FS_NO_MEMORY;
    int rc=shape(m,h);if(rc)goto done;
    uint8_t rng[20];rc=ifs_fs_host_random_bytes_v2(h,rng,20);if(rc)goto done;
    rng[6]=(rng[6]&15u)|64u;rng[8]=(rng[8]&63u)|128u;
    m->stamp=now(m);copy(m->sb+84,rng,16);copy(m->sb+100,label,namelen(label));
    copy(m->sb+28,rng+16,4);init_params(m->jh+12,u32(rng+16));
    put16(m->sb+116,1);put16(m->sb+118,30);put32(m->sb+120,m->stamp);
    put32(m->sb+124,180*86400u);
    rc=rebuild(m);if(rc)goto done;
    uint8_t blank[B];zero(blank,B);
    rc=write_checked(m,SUPER,blank);if(rc)goto done;
    rc=barrier(m);if(rc)goto done;
    for(unsigned i=0;i<LOG_SIZE;i++){
        rc=write_checked(m,LOG+i,blank);if(rc)goto done;
    }
    rc=write_checked(m,JH,m->jh);if(rc)goto done;
    for(unsigned i=1;i<count_pages(m);i++){
        rc=write_checked(m,location(m,i),page_at(m,i));if(rc)goto done;
    }
    rc=barrier(m);if(rc)goto done;
    rc=write_checked(m,SUPER,m->sb);if(rc)goto done;
    rc=barrier(m);if(rc)goto done;
    Volume v={0};rc=discover(h,&v);dispose(&v);
done:
    drop(h,m);return rc;
}
static int profile(IfsFsFormatProfileV2 *p)
{
    if(!p||p->structure_bytes<sizeof(*p))return IFS_FS_INVALID;
    *p=(IfsFsFormatProfileV2){.structure_bytes=sizeof(*p),
        .flags=IFS_FS_FORMAT_ACCEPTS_LABEL|IFS_FS_FORMAT_REQUIRE_CHECK,
        .format_variant=2,.probe_variant=2,.exact_block_bytes=B,.layout=IFS_FS_LAYOUT_MULTI_EXTENT,
        .minimum_bytes=B*AG,.recommended_bytes=B*AG,.maximum_bytes=UINT64_C(2)<<30};
    return IFS_FS_OK;
}
static const IfsFsFormatProfileOpsV2 format_ops={
    .header={2,sizeof(format_ops),IFS_FS_GROUP_FORMAT_PROFILE,0,IFS_FS_FORMAT_PROFILE_DEFAULT},
    .get_default=profile};
