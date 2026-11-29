/* Preserve normal ARC text; add VideoPort/HAL display ownership and reset. */
#define pmon_text_acquire pmon_text_acquire_before_sm712
#define pmon_console_write pmon_console_write_before_sm712
#include "pmon-text-console.c"
#undef pmon_text_acquire
#undef pmon_console_write
typedef uint8_t (*sm712_reset_callback)(uint32_t,uint32_t);
static sm712_reset_callback display_reset;
static enum { DISPLAY_FIRMWARE, DISPLAY_MINIPORT, DISPLAY_RECLAIMING } display_owner;

/* NT's BOOLEAN ResetDisplay(Columns,Rows), not void Reset(void). */
void pmon_text_acquire(sm712_reset_callback reset)
{
    display_reset=reset;
    display_owner=DISPLAY_MINIPORT;
    /* Acquisition must neither clear Setup nor touch the adapter. */
    __asm__ volatile("sync":::"memory");
}
int32_t pmon_console_write(uint32_t fd,const void *buffer,uint32_t length,uint32_t *written)
{
    if(fd==1 && buffer && length && display_owner!=DISPLAY_FIRMWARE) {
        if(display_owner==DISPLAY_RECLAIMING) { if(written) *written=0; return 8; }
        display_owner=DISPLAY_RECLAIMING;
        if(!display_reset || !display_reset(TEXT_COLS,TEXT_ROWS)) {
            display_owner=DISPLAY_MINIPORT;
            if(written) *written=0;
            return 8;
        }
        escape_state=parameter_count=0;
        if(viewport_address==0xb4010040u) {
            volatile uint16_t *frame=(volatile uint16_t *)(uintptr_t)0xb4000000u;
            for(unsigned i=0;i<1024*600;i++) frame[i]=0x0010;
        }
        pmon_console_begin(viewport_address);
        display_owner=DISPLAY_FIRMWARE;
    }
    return pmon_console_write_before_sm712(fd,buffer,length,written);
}
