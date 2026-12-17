
EXEPREFIX = 
NAMEPREFIX = arm-none-eabi-

CC      = $(EXEPREFIX)$(NAMEPREFIX)gcc
LD      = $(EXEPREFIX)$(NAMEPREFIX)gcc
OBJCOPY = $(EXEPREFIX)$(NAMEPREFIX)objcopy
SIZE    = $(EXEPREFIX)$(NAMEPREFIX)size

DEFINES = -DSTM32F030x6

# sender library of the ESP32 AY-3-8910 emulator
AY_LINK  = ../../../ay-emul/stm32/ay_link
AY_PROTO = ../../../ay-emul/components/ay_proto
INCLUDES = -I$(AY_LINK) -I$(AY_PROTO)/include
VPATH    = $(AY_LINK):$(AY_PROTO)

NOPIE = -fno-pie -no-pie

# one byte per Cyrillic letter in strings, for text.c
CHARSET = -finput-charset=UTF-8 -fexec-charset=CP1251

CPU = -mcpu=cortex-m0 -mtune=cortex-m0 -mthumb

OPT = -Og
#OPT = -Os -fno-builtin

FLTO = #-flto

LINKRAM = -Tram.ld -Wl,-Map=ram.map
LINKROM = -Trom.ld -Wl,-Map=rom.map


CFLAGS =  $(FLTO) $(NOPIE) $(CPU) $(OPT) $(CHARSET) -std=gnu99 -g3 -ggdb $(DEFINES) $(INCLUDES)
LDFLAGS = $(FLTO) $(NOPIE) $(CPU) $(OPT) -nostartfiles -nodefaultlibs -lc -lgcc

GCC ?= $(CC)

.PHONY: all
all: rom.bin
#all: rom.bin ram.bin

### Source files
targets = startup main board beat text lights tree candles snow comet plasma garland fire fireworks song pt3_player music ay_link ay_proto

# include dependencies for each target
include $(targets:%=%.d)


### Specific rules

#ram.elf: $(targets:%=%.o)
#	$(LD) -o$@ $^ $(LDFLAGS) $(LINKRAM)
#	$(SIZE) $@


rom.elf: $(targets:%=%.o)
	$(LD) -o$@ $^ $(LDFLAGS) $(LINKROM)
	$(SIZE) $@

%.d: %.c Makefile
	$(GCC) -MM $(CFLAGS) $< | \
		sed 's,\($*\)\.o[ :]*,\1.o $@ : ,g' > $@

#%.d: %.s Makefile
#	$(GCC) -MM $(CPPFLAGS) $< | \
#		sed 's,\($*\)\.o[ :]*,\1.o $@ : ,g' > $@


song.o: xmas_song.pt3

%.o: %.c Makefile
	$(CC) $(CFLAGS) -c -o $@ $<

#%.o: %.s Makefile
#	$(CC) $(CFLAGS) -c -o $@ $<


%.bin: %.elf Makefile
	$(OBJCOPY) -O binary $< $@

### PHONY target only below


clean:
	rm -f *.elf *.o *.bin *.d *.map


#ram: all
#	printf "reset halt\nload_image ram.elf\nreset\nexit\n" | nc localhost 4444

flash: all
	printf "reset halt\nflash write_image erase $(CURDIR)/rom.elf\nreset\n" | nc -N localhost 4444

