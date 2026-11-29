/* Full-page normal HAL/ARC text output. No execution sampling or error hooks. */
#include "pmon-console.h"
#include "../probe/handoff/sm712_board.h"
enum { TEXT_COLS=128, TEXT_ROWS=64, CELL_W=6, CELL_H=8,
       ORIGIN_X=32, ORIGIN_Y=32, STRIDE=2048 };
_Static_assert(ORIGIN_X+TEXT_COLS*CELL_W<=1024,"text width");
_Static_assert(ORIGIN_Y+TEXT_ROWS*CELL_H<=600,"text height");
static const uint8_t glyphs[95][7] = {
    ['!' - 32] = {4, 4, 4, 4, 4, 0, 4}, ['"' - 32] = {10, 10, 10},
    ['#' - 32] = {10, 31, 10, 10, 31, 10}, ['$' - 32] = {4, 15, 20, 14, 5, 30, 4},
    ['%' - 32] = {25, 25, 2, 4, 8, 19, 19}, ['&' - 32] = {12, 18, 20, 8, 21, 18, 13},
    ['\'' - 32] = {4, 4, 8}, ['(' - 32] = {2, 4, 8, 8, 8, 4, 2},
    [')' - 32] = {8, 4, 2, 2, 2, 4, 8}, ['*' - 32] = {0, 21, 14, 31, 14, 21},
    ['+' - 32] = {0, 4, 4, 31, 4, 4}, [',' - 32] = {0, 0, 0, 0, 0, 4, 8},
    ['-' - 32] = {0, 0, 0, 31}, ['.' - 32] = {0, 0, 0, 0, 0, 0, 4},
    ['/' - 32] = {1, 2, 2, 4, 8, 8, 16},
    ['0' - 32] = {14, 17, 19, 21, 25, 17, 14}, ['1' - 32] = {4, 12, 4, 4, 4, 4, 14},
    ['2' - 32] = {14, 17, 1, 2, 4, 8, 31}, ['3' - 32] = {30, 1, 1, 14, 1, 1, 30},
    ['4' - 32] = {2, 6, 10, 18, 31, 2, 2}, ['5' - 32] = {31, 16, 16, 30, 1, 1, 30},
    ['6' - 32] = {14, 16, 16, 30, 17, 17, 14}, ['7' - 32] = {31, 1, 2, 4, 8, 8, 8},
    ['8' - 32] = {14, 17, 17, 14, 17, 17, 14}, ['9' - 32] = {14, 17, 17, 15, 1, 1, 14},
    [':' - 32] = {0, 4, 4, 0, 4, 4}, [';' - 32] = {0, 4, 4, 0, 0, 4, 8},
    ['<' - 32] = {2, 4, 8, 16, 8, 4, 2}, ['=' - 32] = {0, 0, 31, 0, 31},
    ['>' - 32] = {8, 4, 2, 1, 2, 4, 8}, ['?' - 32] = {14, 17, 1, 2, 4, 0, 4},
    ['@' - 32] = {14, 17, 23, 21, 23, 16, 14},
    ['A' - 32] = {14, 17, 17, 31, 17, 17, 17}, ['B' - 32] = {30, 17, 17, 30, 17, 17, 30},
    ['C' - 32] = {14, 17, 16, 16, 16, 17, 14}, ['D' - 32] = {30, 17, 17, 17, 17, 17, 30},
    ['E' - 32] = {31, 16, 16, 30, 16, 16, 31}, ['F' - 32] = {31, 16, 16, 30, 16, 16, 16},
    ['G' - 32] = {14, 17, 16, 23, 17, 17, 15}, ['H' - 32] = {17, 17, 17, 31, 17, 17, 17},
    ['I' - 32] = {14, 4, 4, 4, 4, 4, 14}, ['J' - 32] = {7, 2, 2, 2, 2, 18, 12},
    ['K' - 32] = {17, 18, 20, 24, 20, 18, 17}, ['L' - 32] = {16, 16, 16, 16, 16, 16, 31},
    ['M' - 32] = {17, 27, 21, 21, 17, 17, 17}, ['N' - 32] = {17, 25, 21, 19, 17, 17, 17},
    ['O' - 32] = {14, 17, 17, 17, 17, 17, 14}, ['P' - 32] = {30, 17, 17, 30, 16, 16, 16},
    ['Q' - 32] = {14, 17, 17, 17, 21, 18, 13}, ['R' - 32] = {30, 17, 17, 30, 20, 18, 17},
    ['S' - 32] = {15, 16, 16, 14, 1, 1, 30}, ['T' - 32] = {31, 4, 4, 4, 4, 4, 4},
    ['U' - 32] = {17, 17, 17, 17, 17, 17, 14}, ['V' - 32] = {17, 17, 17, 17, 17, 10, 4},
    ['W' - 32] = {17, 17, 17, 21, 21, 27, 17}, ['X' - 32] = {17, 17, 10, 4, 10, 17, 17},
    ['Y' - 32] = {17, 17, 10, 4, 4, 4, 4}, ['Z' - 32] = {31, 1, 2, 4, 8, 16, 31},
    ['[' - 32] = {14, 8, 8, 8, 8, 8, 14}, ['\\' - 32] = {16, 8, 8, 4, 2, 2, 1},
    [']' - 32] = {14, 2, 2, 2, 2, 2, 14}, ['^' - 32] = {4, 10, 17},
    ['_' - 32] = {0, 0, 0, 0, 0, 0, 31}, ['`' - 32] = {8, 4, 2},
    ['{' - 32] = {6, 8, 8, 16, 8, 8, 6}, ['|' - 32] = {4, 4, 4, 4, 4, 4, 4},
    ['}' - 32] = {12, 2, 2, 1, 2, 2, 12}, ['~' - 32] = {0, 0, 0, 9, 22},
};


static uint32_t viewport_address;
static unsigned column,row;
static bool wrap_pending;
static volatile uint16_t *pixel(unsigned x,unsigned y)
{ return (volatile uint16_t *)(uintptr_t)(viewport_address+y*STRIDE+x*2); }
static void clear_row(unsigned r)
{
 for(unsigned y=0;y<CELL_H;y++)
  for(unsigned x=0;x<TEXT_COLS*CELL_W;x++) *pixel(x,r*CELL_H+y)=0x0010;
}
static __attribute__((noipa)) void pmon_console_begin(uint32_t address)
{
 viewport_address=address; column=row=0; wrap_pending=false;
 for(unsigned r=0;r<TEXT_ROWS;r++) clear_row(r);
 __asm__ volatile("sync":::"memory");
}
uint32_t pmon_console_open(uint32_t vector,uint32_t *viewport)
{
 uint32_t prid; __asm__ volatile("mfc0 %0,$15\n\tnop\n\tnop":"=r"(prid));
 if(prid!=0x6303 || vector!=0x800a6f28) return 1;
 struct sm712_mode mode; uint32_t status=sm712_read_mode(&mode);
 if(status) return status;
 if(!sm712_matches_pmon_mode(&mode)) return 7;
 *viewport=mode.base+ORIGIN_Y*STRIDE+ORIGIN_X*2;
 pmon_console_begin(*viewport); return 0;
}
static void newline(void)
{
 wrap_pending=false;
 if(row+1<TEXT_ROWS) {++row;return;}
 for(unsigned y=0;y<(TEXT_ROWS-1)*CELL_H;y++)
  for(unsigned x=0;x<TEXT_COLS*CELL_W;x++) *pixel(x,y)=*pixel(x,y+CELL_H);
 clear_row(TEXT_ROWS-1);
}
static void character(unsigned c)
{
 if(wrap_pending) {column=0;newline();}
 if(c>='a' && c<='z') c-='a'-'A';
 const uint8_t *g=glyphs[c-32];
 for(unsigned y=0;y<CELL_H;y++)
  for(unsigned x=0;x<CELL_W;x++)
   *pixel(column*CELL_W+x,row*CELL_H+y)=y<7 && x<5 && (g[y]&(16u>>x)) ? 0xffff : 0x0010;
 if(column+1==TEXT_COLS) wrap_pending=true; else ++column;
}
/* SETUPLDR uses both CSI (0x9b) and ESC [ sequences across Write calls. */
static unsigned escape_state,parameter_count,parameters[8];
static void erase_line(unsigned first,unsigned last)
{
 for(unsigned y=0;y<CELL_H;y++)
  for(unsigned x=first*CELL_W;x<(last+1)*CELL_W;x++) *pixel(x,row*CELL_H+y)=0x0010;
}
static void csi(unsigned final)
{
 unsigned first=parameters[0],second=parameters[1];
 if(final=='H' || final=='f') {
  row=first?first-1:0;column=second?second-1:0;
  if(row>=TEXT_ROWS) row=TEXT_ROWS-1;
  if(column>=TEXT_COLS) column=TEXT_COLS-1;
  wrap_pending=false;
 } else if(final=='K') {
  erase_line(first==0?column:0,first==1?column:TEXT_COLS-1);
 } else if(final=='J') {
  if(first==2) {for(unsigned r=0;r<TEXT_ROWS;r++) clear_row(r);}
  else if(first==0) {erase_line(column,TEXT_COLS-1);for(unsigned r=row+1;r<TEXT_ROWS;r++) clear_row(r);}
  else if(first==1) {for(unsigned r=0;r<row;r++) clear_row(r);erase_line(0,column);}
 }
 /* SGR is accepted with fixed white-on-blue colors; it is never printed. */
}
static uint32_t sink(const void *buffer,uint32_t length)
{
 const uint8_t *p=buffer;
 for(uint32_t i=0;i<length;i++) {
  unsigned c=p[i];
  if(c==0x9b || (escape_state==1 && c=='[')) {
   escape_state=2;parameter_count=0;for(unsigned n=0;n<8;n++) parameters[n]=0;continue;
  }
  if(c==0x1b) {escape_state=1;continue;}
  if(escape_state==1) {escape_state=0;continue;}
  if(escape_state==2) {
   if(c>='0' && c<='9') {unsigned *v=&parameters[parameter_count];if(*v<1000) *v=*v*10+c-'0';}
   else if(c==';') {if(parameter_count<7) ++parameter_count;}
   else if(c>=0x40 && c<=0x7e) {csi(c);escape_state=0;}
   continue;
  }
  if(c=='\r') {column=0;wrap_pending=false;}
  else if(c=='\n') {column=0;newline();}
  else if(c=='\f') pmon_console_begin(viewport_address);
  else if(c=='\t') {unsigned n=8-column%8;while(n--) character(' ');}
  else if(c=='\b') {wrap_pending=false;if(column) --column;}
  else if(c>=32 && c<=126) character(c);
 }
 __asm__ volatile("sync":::"memory");return length;
}
int32_t pmon_console_write(uint32_t fd,const void *buffer,uint32_t length,uint32_t *written)
{ return arc_console_write(sink,fd,buffer,length,written); }
const struct arc_display_status *pmon_console_status(uint32_t fd)
{
 static struct arc_display_status status;
 if(fd!=1) return 0;
 status=(struct arc_display_status){column+1,row+1,TEXT_COLS,TEXT_ROWS,7,1,0,0,0};return &status;
}
void pmon_text_query(uint32_t *cols,uint32_t *rows,uint32_t *x,uint32_t *y)
{ *cols=TEXT_COLS;*rows=TEXT_ROWS;*x=column;*y=row; }
void pmon_text_set(uint32_t x,uint32_t y)
{ column=x<TEXT_COLS?x:TEXT_COLS-1;row=y<TEXT_ROWS?y:TEXT_ROWS-1;wrap_pending=false; }

void pmon_text_acquire(void (*reset)(void))
{
 (void)reset;
 /* Same firmware framebuffer; this does not reprogram or claim SM712 miniport support. */
 escape_state=0;
 if(viewport_address) pmon_console_begin(viewport_address);
}
