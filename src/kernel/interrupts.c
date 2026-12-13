/* interrupts.c - Gestion de interrupciones y excepciones del CPU i386.
   Inicializa la IDT, remapea el PIC 8259A y despacha interrupciones
   a los drivers registrados en el administrador centralizado. */

#include "kernel/interrupts.h"
#include "kernel/multitasking.h"

/* Instancia global del administrador de drivers, compartida con main.c */
driver_manager_t global_driver_manager;

gate_descriptor interrupt_descriptor_table[256];

extern void handle_interrupt_request0x00(void);
extern void handle_interrupt_request0x01(void);
extern void handle_interrupt_request0x0C(void); // NOLINT(readability-identifier-naming)

extern void (*exception_handler_table[])();

typedef struct __attribute__((packed)) {
    uint16_t size;
    uint32_t base;
} idt_pointer;

static task_manager_t *task_manager_ptr;

void set_interrupt_descriptor_table_entry(uint8_t interrupt_number,
                                          uint16_t code_segment_selector_offset, void (*handler)(),
                                          uint8_t descriptor_privilege_level,
                                          uint8_t descriptor_type)
{

    const uint8_t IDT_DESC_PRESENT = 0x80U;

    interrupt_descriptor_table[interrupt_number].handler_address_low_bits =
        ((uint32_t)handler) & 0xFFFFU;

    interrupt_descriptor_table[interrupt_number].handler_address_high_bits =
        ((uint32_t)handler >> 16U) & 0xFFFFU;

    interrupt_descriptor_table[interrupt_number].gdt_code_segment_selector =
        code_segment_selector_offset;

    interrupt_descriptor_table[interrupt_number].access =
        (uint8_t)((uint32_t)IDT_DESC_PRESENT | (uint32_t)descriptor_type |
                  ((uint32_t)(descriptor_privilege_level & 3U) << 5U));

    interrupt_descriptor_table[interrupt_number].reserved = 0;
}

void init_interrupt_manager(global_descriptor_table *gdt, task_manager_t *task_manager)
{
    task_manager_ptr = task_manager;

    uint16_t code_segment = gdt_get_code_selector(gdt);
    const uint8_t IDT_INTERRUPT_GATE = 0xE;

    for (uint16_t i = 0; i < 256; i++) {
        set_interrupt_descriptor_table_entry(i, code_segment, &ignore_interrupt_request, 0,
                                             IDT_INTERRUPT_GATE);
    }

    for (uint16_t i = 0; i < 0x20; i++) {
        set_interrupt_descriptor_table_entry(i, code_segment, exception_handler_table[i], 0,
                                             IDT_INTERRUPT_GATE);
    }

    set_interrupt_descriptor_table_entry(0x20, code_segment, &handle_interrupt_request0x00, 0,
                                         IDT_INTERRUPT_GATE);
    set_interrupt_descriptor_table_entry(0x21, code_segment, &handle_interrupt_request0x01, 0,
                                         IDT_INTERRUPT_GATE);

    set_interrupt_descriptor_table_entry(0x2C, code_segment, &handle_interrupt_request0x0C, 0,
                                         IDT_INTERRUPT_GATE);

    outb(0x20, 0x11);
    outb(0xA0, 0x11);

    outb(0x21, 0x20);
    outb(0xA1, 0x28);

    outb(0x21, 0x04);
    outb(0xA1, 0x02);

    outb(0x21, 0x01);
    outb(0xA1, 0x01);

    outb(0x21, 0xF8);
    outb(0xA1, 0xEF);

    idt_pointer idt;
    idt.size = (256 * sizeof(gate_descriptor)) - 1;
    idt.base = (uint32_t)interrupt_descriptor_table;

    asm volatile("lidt %0" : : "m"(idt));
}

uint32_t handle_interrupt(uint8_t interrupt_number, uint32_t stack_pointer) // NOLINT(bugprone-easily-swappable-parameters)
{

    if (interrupt_number < 0x20) {
        asm volatile("cli; hlt");
    }

    /* Buscar el driver registrado para este IRQ y despachar */
    driver_t *drv = driver_manager_get_driver_for_irq(&global_driver_manager, interrupt_number);
    if (drv && drv->handle_interrupt) {
        stack_pointer = drv->handle_interrupt(drv, stack_pointer);
    }

    /* Tick de reloj (IRQ0, vector 0x20): cambiar de tarea si hay varias */
    if (interrupt_number == 0x20 && task_manager_ptr != NULL) {
        stack_pointer =
            (uint32_t)cpu_state_schedule(task_manager_ptr,
                                         (cpu_state_t *)(uintptr_t)stack_pointer); // NOLINT(performance-no-int-to-ptr)
    }

    outb(0x20, 0x20);
    if (interrupt_number >= 0x28) {
        outb(0xA0, 0x20);
    }

    return stack_pointer;
}
