/* interrupts.h - Gestion de interrupciones y excepciones del CPU i386.
   Define la Tabla de Descriptores de Interrupcion (IDT), la inicializacion
   del PIC 8259A y los manejadores de interrupciones y excepciones. */

#pragma once

#include "asm.h"
#include "drivers/driver.h"
#include "drivers/serial.h"
#include "kernel/gdt.h"
#include "kernel/multitasking.h"
#include "types.h"

/** gate_descriptor - Entrada de la IDT de 8 bytes (formato Intel).
 * Describe un manejador de interrupcion o excepcion: direccion del handler,
 * selector de segmento de codigo y atributos de acceso. */
typedef struct __attribute__((packed)) {
    uint16_t handler_address_low_bits;
    uint16_t gdt_code_segment_selector;
    uint8_t reserved;
    uint8_t access;
    uint16_t handler_address_high_bits;
} gate_descriptor;

/** Instancia global del administrador de drivers.
   Compartida entre main.c y interrupts.c para el despacho de IRQs. */
extern driver_manager_t global_driver_manager;

/** Tabla global de descriptores de interrupcion (256 entradas). */
extern gate_descriptor interrupt_descriptor_table[256];

/** init_interrupt_manager - Inicializa la IDT (establece manejadores para
 *  excepciones 0x00-0x1F y los IRQs de timer, teclado y raton), remapea el
 *  PIC 8259A maestro/esclavo y carga la IDTR con LIDT.
 *  @gdt:           puntero a la GDT (para el selector de codigo de los handlers)
 *  @task_manager:  administrador de tareas del multitasking; se guarda y lo
 *                  usa handle_interrupt en cada tick del reloj para el schedule */
void init_interrupt_manager(global_descriptor_table *gdt, task_manager_t *task_manager);

/** handle_interrupt - Manejador comun en C para interrupciones y excepciones.
 *  Para excepciones (num < 0x20) detiene la CPU (HLT). Despacha los IRQs a
 *  los drivers registrados y, en el tick del reloj (vector 0x20), invoca al
 *  scheduler de tareas: guarda el estado de la tarea actual y devuelve el de
 *  la siguiente, que los stubs cargan con iret.
 *  @interrupt_number: numero del vector de interrupcion
 *  @stack_pointer:    puntero al cpu_state_t armado sobre la pila de la
 *                     interrupcion (ver cpu_state_t en multitasking.h)
 *  Retorna: puntero al cpu_state_t a restaurar; es el mismo excepto cuando el
 *  scheduler cambia de tarea en el tick del reloj */
uint32_t handle_interrupt(uint8_t interrupt_number, uint32_t stack_pointer);

/** ignore_interrupt_request - Manejador minimo que solo envia EOI al PIC
 * maestro y retorna. Usado como fallback para vectores sin manejador real. */
void ignore_interrupt_request();

/** set_interrupt_descriptor_table_entry - Configura una entrada individual
 * de la IDT con la direccion del handler, selector y atributos indicados.
 * @interrupt_number:           vector a configurar (0-255)
 * @code_segment_selector_offset: selector GDT de codigo
 * @handler:                    funcion manejadora
 * @descriptor_privilege_level: nivel de privilegio (0-3)
 * @descriptor_type:            tipo de compuerta (0xE = interrupt gate) */
void set_interrupt_descriptor_table_entry(uint8_t interrupt_number,
                                          uint16_t code_segment_selector_offset, void (*handler)(),
                                          uint8_t descriptor_privilege_level,
                                          uint8_t descriptor_type);
