/* SM712 fixed PMON 1024x600 RGB565 miniport for 8089B NT 3.51/MIPS (M1).
 * Fixes DISPLAY.CPL "invalid display settings" warning by reporting standard
 * 60 Hz refresh rate (Frequency=60) and 8.9" LCD metrics (222x130 mm) for the
 * 1024x600 16-bpp (65,536-color) RGB565 mode.
 */
#include "sm712-nt351.h"
typedef struct { volatile U32 *vpr; volatile U8 *seq; volatile uint16_t *frame;
    U8 saved17, saved18, has_seq, resources, ready; } DEVICE;
static const MODE mode={80,0,1024,600,2048,1,16,60,222,130,5,6,5,
    0xf800,0x07e0,0x001f,3,1024,600,0};
static void copy(void *dst,const void *src,U32 n)
{ U8 *d=dst; const U8 *s=src; while(n--) *d++=*s++; }
static U32 word(const U8 *p)
{ return (U32)p[0]|((U32)p[1]<<8)|((U32)p[2]<<16)|((U32)p[3]<<24); }
static U8 seq_read(DEVICE *d,U8 index)
{ VideoPortWriteRegisterUchar(d->seq,index); return VideoPortReadRegisterUchar(d->seq+1); }
static void seq_write(DEVICE *d,U8 index,U8 value)
{ VideoPortWriteRegisterUchar(d->seq,index); VideoPortWriteRegisterUchar(d->seq+1,value); }
static BOOLEAN valid_mode(DEVICE *d)
{
    return VideoPortReadRegisterUlong(d->vpr)==0x00020000 &&
        VideoPortReadRegisterUlong(d->vpr+3)==0 &&
        VideoPortReadRegisterUlong(d->vpr+4)==0x01020100 &&
        VideoPortReadRegisterUlong(d->vpr+16)==0;
}
VP_STATUS Sm712Resources(void *extension,void *context,U32 type,void *identifier,
    U32 idlen,void *configuration,U32 length,void *component,U32 component_length)
{
    DEVICE *d=extension; const U8 *id=identifier,*p=configuration;
    (void)context; (void)component; (void)component_length;
    if(type!=3 || !id || idlen<10 || !p) return DEV_NOT_EXIST;
    const char *name="SM712";
    for(U32 i=0;i<5;i++) if(id[i*2]!=(U8)name[i] || id[i*2+1]) return DEV_NOT_EXIST;
    if(idlen>10 && (id[10] || (idlen>11 && id[11]))) return DEV_NOT_EXIST;
    if(length!=64 || word(p)!=0 || word(p+4)!=0) return INVALID_PARAMETER;
    p+=8;
    if(p[0]!=1 || p[1] || p[2]!=2 || p[3] || word(p+4)!=3) return INVALID_PARAMETER;
    const U32 starts[3]={FRAME_PHYS,VPR_PHYS,SEQ_PHYS};
    const U32 lengths[3]={FRAME_BYTES,VPR_BYTES,2};
    for(U32 i=0;i<3;i++) {
        const U8 *r=p+8+i*16;
        if(r[0]!=3 || r[1]!=1 || r[2] || r[3] || word(r+4)!=starts[i] ||
           word(r+8)!=0 || word(r+12)!=lengths[i]) return INVALID_PARAMETER;
    }
    d->resources=1; return OK;
}
VP_STATUS Sm712FindAdapter(void *extension,void *context,void *arguments,CONFIG *c,U8 *again)
{
    DEVICE *d=extension; (void)context; (void)arguments; *again=0;
    d->has_seq=0; d->ready=0;
    if(c->Length<72 || c->Interface!=0 || c->Bus!=0) return INVALID_PARAMETER;
    if(VideoPortGetDeviceData(d,3,Sm712Resources,0)!=OK || !d->resources) return DEV_NOT_EXIST;
    RANGE ranges[3]={{FRAME_PHYS,FRAME_BYTES,0,1,0},{VPR_PHYS,VPR_BYTES,0,1,0},{SEQ_PHYS,2,0,1,0}};
    VP_STATUS status=VideoPortVerifyAccessRanges(d,3,ranges);
    if(status) return status;
    d->seq=VideoPortGetDeviceBase(d,(PHYS)SEQ_PHYS,2,0);
    if(!d->seq) return NOT_ENOUGH_MEMORY;
    U8 index=VideoPortReadRegisterUchar(d->seq);
    U8 s17=seq_read(d,0x17), s18=seq_read(d,0x18);
    if(index!=0xff || s17!=0xff || s18!=0xff) {
        d->saved17=s17; d->saved18=s18;
        VideoPortWriteRegisterUchar(d->seq,index);
        d->has_seq=1;
    }
    d->vpr=VideoPortGetDeviceBase(d,(PHYS)VPR_PHYS,VPR_BYTES,0);
    if(!d->vpr) { status=NOT_ENOUGH_MEMORY; goto fail; }
    if(!valid_mode(d)) { status=DEV_NOT_EXIST; goto fail; }
    d->frame=VideoPortGetDeviceBase(d,(PHYS)FRAME_PHYS,FRAME_BYTES,0);
    if(!d->frame) { status=NOT_ENOUGH_MEMORY; goto fail; }
    c->NumEmulatorAccessEntries=0; c->EmulatorAccessEntries=0;
    c->EmulatorContext=0; c->VdmAddress=0; c->VdmLength=0; c->HardwareStateSize=0;
    d->ready=1; return OK;
fail:
    if(d->vpr) VideoPortFreeDeviceBase(d,(void *)d->vpr);
    VideoPortFreeDeviceBase(d,(void *)d->seq); d->vpr=0; d->seq=0; d->has_seq=0;
    return status;
}
BOOLEAN Sm712Initialize(void *extension)
{ DEVICE *d=extension; return d->ready && valid_mode(d); }
BOOLEAN Sm712Reset(void *extension,U32 columns,U32 rows)
{
    DEVICE *d=extension; (void)columns; (void)rows;
    if(!d->ready) return 0;
    if(d->has_seq) {
        U8 index=VideoPortReadRegisterUchar(d->seq);
        seq_write(d,0x17,d->saved17); seq_write(d,0x18,d->saved18);
        VideoPortWriteRegisterUchar(d->seq,index);
    }
    VideoPortWriteRegisterUlong(d->vpr,0x00020000);
    VideoPortWriteRegisterUlong(d->vpr+3,0);
    VideoPortWriteRegisterUlong(d->vpr+4,0x01020100);
    VideoPortWriteRegisterUlong(d->vpr+16,0);
    return valid_mode(d);
}
BOOLEAN Sm712StartIO(void *extension,VRP *r)
{
    DEVICE *d=extension; U32 status=INVALID_FUNCTION,info=0;
    switch(r->IoControlCode) {
    case 0x230404:
        if(!r->OutputBuffer || r->OutputBufferLength<8) { status=INSUFFICIENT_BUFFER; break; }
        ((U32 *)r->OutputBuffer)[0]=1; ((U32 *)r->OutputBuffer)[1]=80;
        status=OK; info=8; break;
    case 0x230400: case 0x230408:
        if(!r->OutputBuffer || r->OutputBufferLength<80) { status=INSUFFICIENT_BUFFER; break; }
        copy(r->OutputBuffer,&mode,80); status=OK; info=80; break;
    case 0x23040c:
        if(!r->InputBuffer || r->InputBufferLength<4) { status=INSUFFICIENT_BUFFER; break; }
        if((*(U32 *)r->InputBuffer&~0x80000000u)!=0) { status=INVALID_PARAMETER; break; }
        if(!Sm712Reset(d,0,0)) { status=DEV_NOT_EXIST; break; }
        if(!(*(U32 *)r->InputBuffer&0x80000000u))
            for(U32 i=0;i<FRAME_BYTES/2;i++) d->frame[i]=0;
        status=OK; break;
    case 0x230458: {
        if(!r->InputBuffer || r->InputBufferLength<sizeof(void *) ||
           !r->OutputBuffer || r->OutputBufferLength<sizeof(MEMORY_INFO)) { status=INSUFFICIENT_BUFFER; break; }
        void *address=*(void **)r->InputBuffer; U32 length=FRAME_BYTES,io=0;
        status=VideoPortMapMemory(d,(PHYS)FRAME_PHYS,&length,&io,&address);
        if(status) break;
        if(!address || length<FRAME_BYTES || io) {
            if(address) VideoPortUnmapMemory(d,address,0);
            status=NOT_ENOUGH_MEMORY; break;
        }
        MEMORY_INFO *out=r->OutputBuffer;
        out->VideoRamBase=out->FrameBufferBase=address;
        out->VideoRamLength=out->FrameBufferLength=FRAME_BYTES;
        info=sizeof(*out); break;
    }
    case 0x23045c:
        if(!r->InputBuffer || r->InputBufferLength<sizeof(void *)) { status=INSUFFICIENT_BUFFER; break; }
        if(!*(void **)r->InputBuffer) { status=INVALID_PARAMETER; break; }
        status=VideoPortUnmapMemory(d,*(void **)r->InputBuffer,0); break;
    case 0x230410: status=Sm712Reset(d,0,0)?OK:DEV_NOT_EXIST; break;
    }
    r->StatusBlock->Status=status; r->StatusBlock->Information=info; return 1;
}
U32 DriverEntry(void *driver,void *path)
{
    INIT init={40,0,Sm712FindAdapter,Sm712Initialize,0,Sm712StartIO,
        sizeof(DEVICE),0,Sm712Reset,0};
    return VideoPortInitialize(driver,path,&init,0);
}
