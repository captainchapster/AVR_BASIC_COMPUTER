// Compiles the real sketch for the PC. The Arduino builder generates function
// prototypes automatically; g++ does not, so the ones the sketch relies on are
// listed here. If a new one is missing, the compiler names it: add it below.
#include "Arduino.h"

static void print_welcome_setup();
static void refresh_ecard();
static uint8_t ee_read(long addr);
static void ee_write(long addr, uint8_t v);
static int ee_data_area();
static uint8_t ee_slot_count();
static int ee_slot_size(uint8_t sc);
static int ee_slot_used(int slot, int ss);
static int count_save_bytes();
static void kq_drain(void);
static int kq_pop(void);
static void ee_write_block(long addr, const unsigned char *src, uint16_t n);
static unsigned char *data_item(uint16_t *len);
static void tv_print_pgm_upper(const char *p);
static bool app_wordpro(void);
static bool app_sheet(void);

#include "../../AVR_BASIC_COMPUTER.ino"
#include "../../apps.ino"   // the Arduino tools join the other .ino files on after the main one
