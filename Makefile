INCDIRS = ./include/
CODEDIRS = src/kernel src/drivers src/fs src/util src/gui

CC = gcc
DEPFLAGS = -MP -MD

# Ejecutar la autocomprobacion del filesystem FAT32 durante el arranque.
# Sobrescribir en la linea de comandos: `make FS_TESTS=0` (o via variable de
# entorno). El montaje del filesystem siempre ocurre; solo cambian las pruebas.
FS_TESTS ?= 1

NOFLAGS = -nostdlib -nostdinc -fno-builtin -fno-stack-protector -nodefaultlibs -ffreestanding -mno-mmx -mno-sse -mno-sse2 -mno-sse3 -mno-3dnow
CFLAGS = -m32 -Wall -Wextra -Werror -Wno-error=unused-variable -g $(foreach D, $(INCDIRS), -I$(D)) $(DEPFLAGS) $(NOFLAGS) -DFS_TESTS_ENABLED=$(FS_TESTS)

LDFLAGS = -T link.ld -melf_i386
AS = nasm
ASFLAGS = -f elf32

BUILDDIR = build

# Disco virtual FAT32 que se adjunta a QEMU y cataloga el filesystem.
DEMOS_IMG = demos.img
DISK_MEGS = 32
DISKDIR = disk

CFILES = $(foreach D, $(CODEDIRS), $(wildcard $(D)/*.c))
SFILES = asm/loader.s asm/interruptstubs.s

OBJECTS = $(addprefix $(BUILDDIR)/, $(CFILES:.c=.o) $(SFILES:.s=.o))
DEPFILES = $(OBJECTS:.o=.d)

$(shell mkdir -p $(BUILDDIR) $(foreach D, $(CODEDIRS), $(BUILDDIR)/$(D)))
$(shell mkdir -p $(BUILDDIR))

-include $(DEPFILES)

.PHONY: all clean runqemu

all: $(BUILDDIR)/kernel.elf $(DEMOS_IMG)
	mkdir -p iso/boot/grub
	cp grub.cfg iso/boot/grub/grub.cfg
	cp $(BUILDDIR)/kernel.elf iso/boot/kernel.elf
	grub-mkrescue -o DemOS.iso iso -d /usr/lib/grub/i386-pc

# Genera un disco virtual FAT32 con los archivos de la carpeta disk/.
$(DEMOS_IMG): $(wildcard $(DISKDIR)/* $(DISKDIR)/*/*)
	dd if=/dev/zero of=$(DEMOS_IMG) bs=1M count=$(DISK_MEGS) status=none
	mkfs.fat -F 32 $(DEMOS_IMG) >/dev/null
	mmd -i $(DEMOS_IMG) ::/docs
	mcopy -i $(DEMOS_IMG) $(DISKDIR)/HELLO.TXT ::/HELLO.TXT
	mcopy -i $(DEMOS_IMG) $(DISKDIR)/FONDO.PNG ::/FONDO.PNG
	mcopy -i $(DEMOS_IMG) $(DISKDIR)/docs/README.TXT ::/docs/README.TXT

$(BUILDDIR)/kernel.elf: $(OBJECTS)
	ld $(LDFLAGS) $(OBJECTS) -o $@

$(BUILDDIR)/%.o: %.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILDDIR)/%.o: %.s
	mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

$(BUILDDIR)/asm/loader.o: asm/loader.s
	mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

$(BUILDDIR)/asm/interruptstubs.o: asm/interruptstubs.s
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: lint format tidy check docs docs-watch

format:
	clang-format -i $(CFILES) $(wildcard include/**/*.h)

tidy:
	clang-tidy $(CFILES) -- $(CFLAGS)

cppcheck:
	cppcheck --enable=all -I ./include/ --suppress=missingIncludeSystem --suppress=unusedFunction --suppress=staticFunction $(CFILES)

lint: format tidy cppcheck

docs: ## Genera la pagina de documentacion desde docs/ en site/dist/
	cd site && npx md2site build

docs-watch: ## Regenera la pagina automaticamente al cambiar docs/
	cd site && npx md2site dev

runqemu: all
	qemu-system-i386 -boot order=dc -cdrom DemOS.iso -drive file=$(DEMOS_IMG),format=raw,if=ide -serial stdio

cleanrunqemu: clean all
	qemu-system-i386 -boot order=dc -cdrom DemOS.iso -drive file=$(DEMOS_IMG),format=raw,if=ide -serial stdio

clean:
	rm -rf $(BUILDDIR) DemOS.iso iso/ $(DEMOS_IMG)
