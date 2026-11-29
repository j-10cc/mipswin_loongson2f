/* Exact NT 3.51/MIPS video miniport ABI. No later DDK extensions. */
#ifndef SM712_NT351_H
#define SM712_NT351_H
#include <stdint.h>
#include <stddef.h>
typedef uint32_t U32;
typedef uint8_t U8;
typedef uint64_t PHYS;
typedef U32 VP_STATUS;
typedef U8 BOOLEAN;
enum { OK=0, INVALID_FUNCTION=1, INVALID_PARAMETER=87,
       INSUFFICIENT_BUFFER=122, DEV_NOT_EXIST=55, NOT_ENOUGH_MEMORY=8 };
enum { FRAME_PHYS=0x14000000, FRAME_BYTES=1024*600*2,
       VPR_PHYS=0x1440c000, VPR_BYTES=0x44, SEQ_PHYS=0x1fd003c4 };
typedef struct { U32 Status, Information; } STATUS_BLOCK;
typedef struct { U32 IoControlCode; STATUS_BLOCK *StatusBlock;
    void *InputBuffer; U32 InputBufferLength; void *OutputBuffer; U32 OutputBufferLength;
} VRP;
typedef struct { U32 Length, Bus, Interface, InterruptLevel, InterruptVector,
    InterruptMode, NumEmulatorAccessEntries; void *EmulatorAccessEntries;
    U32 EmulatorContext; PHYS VdmAddress; U32 VdmLength, HardwareStateSize,
    DmaChannel, DmaPort; U8 DmaShareable, InterruptShareable;
} CONFIG;
typedef struct { U32 Length, ModeIndex, Width, Height, Stride, Planes, Bits,
    Frequency, XMillimeter, YMillimeter, RedBits, GreenBits, BlueBits,
    RedMask, GreenMask, BlueMask, Attributes, BitmapWidth, BitmapHeight, DriverFlags;
} MODE;
typedef struct { void *VideoRamBase; U32 VideoRamLength;
    void *FrameBufferBase; U32 FrameBufferLength; } MEMORY_INFO;
typedef struct { PHYS Start; U32 Length; U8 InIoSpace, Visible, Shareable; } RANGE;
typedef VP_STATUS (*QUERY)(void *,void *,U32,void *,U32,void *,U32,void *,U32);
typedef struct { U32 Size, Interface;
    VP_STATUS (*Find)(void *,void *,void *,CONFIG *,U8 *);
    BOOLEAN (*Initialize)(void *); void *Interrupt;
    BOOLEAN (*StartIO)(void *,VRP *); U32 ExtensionSize, StartingDevice;
    BOOLEAN (*Reset)(void *,U32,U32); void *Timer;
} INIT;
#ifndef SM712_HOST_TEST
_Static_assert(sizeof(void *)==4 && sizeof(PHYS)==8,"MIPS o32 ABI");
_Static_assert(sizeof(INIT)==40 && sizeof(CONFIG)==72,"NT 3.51 initialization ABI");
_Static_assert(sizeof(VRP)==24 && sizeof(MEMORY_INFO)==16,"NT 3.51 request ABI");
#endif
_Static_assert(sizeof(MODE)==80 && sizeof(RANGE)==16,"NT 3.51 mode/resource ABI");
extern U32 VideoPortInitialize(void *,void *,INIT *,void *);
extern VP_STATUS VideoPortGetDeviceData(void *,U32,QUERY,void *);
extern VP_STATUS VideoPortVerifyAccessRanges(void *,U32,RANGE *);
extern void *VideoPortGetDeviceBase(void *,PHYS,U32,U8);
extern void VideoPortFreeDeviceBase(void *,void *);
extern VP_STATUS VideoPortMapMemory(void *,PHYS,U32 *,U32 *,void **);
extern VP_STATUS VideoPortUnmapMemory(void *,void *,void *);
extern U8 VideoPortReadRegisterUchar(volatile U8 *);
extern void VideoPortWriteRegisterUchar(volatile U8 *,U8);
extern U32 VideoPortReadRegisterUlong(volatile U32 *);
extern void VideoPortWriteRegisterUlong(volatile U32 *,U32);
#endif
