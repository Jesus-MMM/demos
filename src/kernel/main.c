/* main.c - Punto de entrada principal del kernel.
   Llamado desde el archivo de arranque en ensamblador (asm/loader.s).
   Inicializa el sistema, registra los drivers y crea las tareas del
   multitasking (escritorio + carga de fondo). Tras habilitar las
   interrupciones, el código de arranque queda como tarea idle y el
   scheduler del PIT toma el control. */

#include "drivers/driver.h"
#include "drivers/keyboard.h"
#include "drivers/mouse.h"
#include "drivers/serial.h"
#include "drivers/vga.h"
#include "fs/fstest.h"
#include "fs/vfs.h"
#include "graphic_context.h"
#include "gui/desktop.h"
#include "gui/window.h"
#include "kernel/gdt.h"
#include "kernel/interrupts.h"
#include "kernel/multitasking.h"
#include "kernel/pci.h"
#include "kernel/pmm.h"
#include "types.h"
#include "util/png.h"
#include "util/splash.h"
#include "util/util_lib.h"

/* Drivers estáticos - se registran en el administrador */
static keyboard_driver_t kb_driver;
static mouse_driver_t ms_driver;

static graphic_context_t gc;
static desktop_t desktop;
static window_t win1;
static window_t win2;

/* Píxeles del fondo del escritorio (320x200, índices de la paleta VGA por
   defecto). Se compone en el back buffer en cada frame por desktop_draw, por
   lo que no se sobrescribe. Asignados dinámicamente por el PMM (16 bloques de
   4 KB = 64 KB). */
static uint8_t *background_pixels;

/* Paleta VGA activa (256 entradas de 3 bytes = 768 bytes). Asignada
   dinámicamente por el PMM (1 bloque de 4 KB). */
static uint8_t (*vga_palette)[3];

/* Lee /FONDO.PNG del disco (nombre FAT 8.3), lo decodifica con la herramienta
   PNG del kernel y lo deja listo como fondo persistente del escritorio.
   La conversión a índices usa la paleta VGA activa (la del modo 320x200x8).
   Lo ejecuta la tarea task_background: su I/O de disco ATA (PIO bloqueante)
   queda intercalada por el scheduler con la tarea GUI. Requiere el filesystem
   montado (fs_init). */
static void background_load_from_disk(void)
{
    /* Buffer para el archivo PNG leído de disco. Asignado por el PMM
       (10 bloques de 4 KB = 40 KB, cubre PNG_FILE_MAX = 40000). */
    uint8_t *file_data = (uint8_t *)pmm_alloc_blocks(10);
    if (file_data == 0) {
        serial_write_string(COM1_BASE_ADDRESS, "[BG ] No hay memoria para PNG\n", 30);
        return;
    }
    int fd = vfs_open("/FONDO.PNG", 1);
    if (fd < 0) {
        pmm_free_blocks(file_data, 10);
        return;
    }

    uint32_t total = 0;
    for (;;) {
        int n = vfs_read(fd, file_data + total, PNG_FILE_MAX - total);
        if (n <= 0) {
            break;
        }
        total += (uint32_t)n;
    }
    vfs_close(fd);
    if (total < 8) {
        pmm_free_blocks(file_data, 10);
        return;
    }

    vga_read_palette(vga_palette);

    uint32_t w = 0;
    uint32_t h = 0;
    bool r = png_decode_indexed(file_data, total, vga_palette, background_pixels,
                                (uint32_t)PNG_PIXELS_MAX, &w, &h);
    pmm_free_blocks(file_data, 10);
    if (r != false) {
        return;
    }

    desktop_set_background(&desktop, background_pixels, w, h);
}

/* Tarea GUI: redibuja el escritorio y vacía el back buffer a pantalla.
   Es la tarea que antes hacía el bucle principal de kernel_main. */
void task_desktop()
{
    while (1) {
        desktop_draw(&desktop, &gc);
        graphic_context_flush(&gc);
    }
}

/* Tarea de fondo: lee y decodifica /FONDO.PNG (I/O de disco ATA bloqueante)
   sin congelar el escritorio, y luego pasa a idle hasta el próximo tick. */
void task_background()
{
    background_load_from_disk();

    char ok[] = "[BG ] Fondo PNG cargado como tarea\n";
    serial_write_string(COM1_BASE_ADDRESS, ok, (uint32_t)(sizeof(ok) - 1));

    /* Trabajo terminado: idle. HLT duerme al CPU hasta el próximo tick del
       PIT, que despierta y devuelve el turno a las demás tareas. */
    for (;;) {
        asm volatile("hlt");
    }
}

/* Estructura Multiboot (solo los campos que usamos, en el mismo orden que
   define la especificación). GRUB la rellena y pasa su dirección en EBX. */
typedef struct multiboot_info {
    uint32_t flags;        /* bit 0: memoryLo/memoryHi válidos; bit 6: mmap válido */
    uint32_t memoryLo;     /* KB de memoria convencional (menos de 1 MB) */
    uint32_t memoryHi;     /* KB de memoria extendida (desde 1 MB) */
    uint32_t bootDevice;
    uint32_t cmdLine;
    uint32_t mods_count;
    uint32_t mods_addr;
    uint32_t syms0;
    uint32_t syms1;
    uint32_t syms2;
    uint32_t mmap_length;  /* bytes del mapa de memoria */
    uint32_t mmap_addr;    /* dirección del mapa de memoria */
} multiboot_info_t;

/* Bitmap estático de bloques de memoria física (64 KB = hasta ~2 GB de RAM
   gestionables, suficiente para esta etapa sin paginación). Como no hay
   paginación habilitada, dirección virtual == dirección física. */
static uint8_t pmm_bitmap[65536];

int kernel_main(void *bootinfo)
{
    static global_descriptor_table gdt;
    static task_manager_t task_manager;
    static task_t task_gui;
    static task_t task_bg;

    serial_init(COM1_BASE_ADDRESS);

    /* --- Inicializar el gestor de memoria física (PMM) ------------------ */
    {
        uint32_t mem_size_kb = 0;
        multiboot_info_t *mbi = (multiboot_info_t *)bootinfo;

        if (mbi != 0 && (mbi->flags & 0x1U)) {
            mem_size_kb = mbi->memoryHi;
        }

        if (mem_size_kb == 0) {
            serial_write_string(COM1_BASE_ADDRESS,
                                "[PMM] No memory info from bootloader\n", 37);
        } else {
            pmm_init(mem_size_kb, (physical_addr)pmm_bitmap);

            /* Liberar como usable la memoria desde 2 MB hasta el final de la
               RAM. El kernel y el bitmap (que viven alrededor de 1 MB) quedan
               reservados por defecto. */
            uint32_t usable_end = mem_size_kb * 1024U;
            if (usable_end > 0x00200000U) {
                pmm_init_region(0x00200000, usable_end - 0x00200000U);
            }

            /* Asignar los buffers grandes de vídeo mediante el PMM. */
            background_pixels = (uint8_t *)pmm_alloc_blocks(16);  /* 64 KB */
            vga_palette       = (uint8_t (*)[3])pmm_alloc_blocks(1); /* 4 KB */

            if (background_pixels == 0 || vga_palette == 0) {
                serial_write_string(COM1_BASE_ADDRESS,
                                    "[PMM] No hay memoria para buffers de vídeo\n", 47);
            }
        }
    }

    init_gdt(&gdt);
    init_task(&gdt, &task_gui, task_desktop);
    init_task(&gdt, &task_bg, task_background);
    init_task_manager(&task_manager);
    add_task(&task_manager, &task_gui);
    add_task(&task_manager, &task_bg);
    init_interrupt_manager(&gdt, &task_manager);

    serial_write_string(COM1_BASE_ADDRESS, "[KERNEL] Initializing hardware, Stage 1\n", 39);

    /* Inicializar el administrador de drivers */
    driver_manager_init(&global_driver_manager);

    /* Modo gráfico: el escritorio recibe los eventos de teclado y ratón */
    graphic_context_init(&gc);
    desktop_init(&desktop, &gc);

    keyboard_driver_init(&kb_driver, desktop_on_key_down, &desktop);
    kb_driver.on_key_up = desktop_on_key_up;
    driver_manager_add(&global_driver_manager, &kb_driver.base);

    mouse_driver_init(&ms_driver, desktop_on_mouse_move, &desktop);
    ms_driver.on_mouse_button = desktop_on_mouse_button;
    driver_manager_add(&global_driver_manager, &ms_driver.base);

    select_drivers(&global_driver_manager);

    serial_write_string(COM1_BASE_ADDRESS, "[KERNEL] Initializing hardware, Stage 2\n", 39);

    /* Activar todos los drivers registrados (PS/2 keyboard + mouse) */
    driver_manager_activate_all(&global_driver_manager);

    /* Montar el filesystem (necesario para que las tareas lean archivos) */
    fs_init();

#if FS_TESTS_ENABLED
    /* Autocomprobación FAT32/VFS. Desactivable con `make FS_TESTS=0`. */
    fs_test_run();
#endif

    vga_set_mode(320, 200, 8);
    vga_fill_rectangle(0, 0, 320, 200, 0x09);

    /* Ventanas de ejemplo sobre el escritorio */
    window_init(&win1, &desktop.base.base, 10, 10, 20, 20, 0x04, NULL);
    composite_widget_add_child(&desktop.base, &win1.base.base);
    window_init(&win2, &desktop.base.base, 40, 15, 30, 30, 0x02, NULL);
    composite_widget_add_child(&desktop.base, &win2.base.base);

    serial_write_string(COM1_BASE_ADDRESS, "[KERNEL] Initializing hardware, Stage 3\n", 39);

    /* Habilitar interrupciones - los drivers ya están listos */
    asm volatile("sti");

    /* El escritorio se dibuja en la tarea GUI. El código de arranque queda
       como tarea idle: el primer tick del PIT cambia a la tarea GUI. */
    for (;;) {
        asm volatile("hlt");
    }

    return 0;
}
