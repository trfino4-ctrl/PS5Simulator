CC ?= gcc
OBJCOPY ?= objcopy
CFLAGS ?= -nostdinc -nostdlib -fno-stack-protector -fno-builtin -static -fPIE -ffreestanding -Os -Wall -Wextra -Werror
LDFLAGS ?= -Wl,-gc-sections -Wl,-e,_start -Wl,--build-id=none

.PHONY: all clean
all: which-southbridge.bin

src/start.o: src/start.S
	$(CC) $(CFLAGS) -c -o $@ $<

src/main.o: src/main.c
	$(CC) $(CFLAGS) -c -o $@ $<

which-southbridge.elf: src/start.o src/main.o
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^

which-southbridge.bin: which-southbridge.elf
	$(OBJCOPY) --only-section .text --only-section .data --only-section .bss --only-section .rodata -O binary $< $@
	test -s $@

clean:
	rm -f src/*.o which-southbridge.elf which-southbridge.bin
