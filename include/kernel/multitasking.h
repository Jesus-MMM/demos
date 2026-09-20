/* multitasking.h - Multitasking preventivo por time-slicing (round-robin).
   Cada tarea tiene pila propia y un cpu_state_t guardado. En cada tick del
   reloj (IRQ0/PIT) los stubs de interrupcion guardan el estado del CPU en la
   pila de la tarea actual y el scheduler devuelve el de la siguiente, que se
   restaura con un iret (asm/interruptstubs.s). */

#pragma once

#include "kernel/gdt.h"
#include "types.h"

/** cpu_state_t - Estado del CPU de una tarea guardado en su pila.
 *  El ORDEN de los campos es critico: debe coincidir con el frame que arma
 *  asm/interruptstubs.s al entrar en una interrupcion (empuja eax..ebp y el
 *  slot de error; eip/cs/eflags/esp/ss ya los empuja el CPU). Asi el mismo
 *  buffer puede restaurarse directamente con `iret`. */
typedef struct cpu_state {
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;

    uint32_t esi;
    uint32_t edi;
    uint32_t ebp;
    /*
    uint32_t gs;
    uint32_t fs;
    uint32_t es;
    uint32_t ds;
    */
    uint32_t error;
    uint32_t eip;
    uint32_t cs;
    uint32_t eflags;
    uint32_t esp;
    uint32_t ss;
} __attribute__((packed)) cpu_state_t;

/** Tamaño de pila por tarea (64KB). Debe cubrir el peor camino de llamadas:
   la decodificacion PNG usa un buffer temporal de 40KB sobre la pila
   (idat[PNG_FILE_MAX] en png.c), ademas de los buffers de lectura FAT. */
#define TASK_STACK_SIZE 65536

/** task_t - Una tarea del sistema.
 *  Contiene su propia pila y el puntero a su estado de CPU guardado. El
 *  scheduler alterna entre las tareas registradas cargando/guardando
 *  @cpu_state en cada tick. */
typedef struct {
    uint8_t stack[TASK_STACK_SIZE]; // 64KB
    cpu_state_t *cpu_state;
} task_t;

/** task_manager_t - Conjunto de tareas administradas.
 *  Scheduler simple round-robin sin prioridades: todas las tareas tienen el
 *  mismo peso y se recorren en orden circular.
 *  @tasks:        arreglo fijo de punteros a las tareas registradas
 *  @num_tasks:    cantidad de tareas registradas
 *  @current_task: indice de la tarea en ejecucion (-1 si ninguna) */
typedef struct {
    task_t *tasks[256];
    int num_tasks;
    int current_task;
} task_manager_t;

/** init_task - Inicializa una tarea con pila propia y estado inicial.
 *  Prepara el cpu_state_t en el tope de la pila de la tarea con
 *  eip = @entry, cs = selector de codigo del kernel y eflags = 0x202
 *  (interrupciones habilitadas). Nunca crea la tarea en el administrador.
 *  @gdt:   GDT del sistema (para obtener el selector de codigo)
 *  @task:  tarea a inicializar
 *  @entry: punto de entrada de la tarea (bucle sin retorno) */
void init_task(global_descriptor_table *gdt, task_t *task, void (*entry)());

/** init_task_manager - Deja el administrador vacio y sin tarea actual.
 *  @task_manager: administrador a inicializar */
void init_task_manager(task_manager_t *task_manager);

/** cpu_state_schedule - Selecciona la siguiente tarea (round-robin).
 *  Guarda el estado de la tarea actual en su cpu_state_t y devuelve el de la
 *  siguiente tarea, que los stubs de interrupcion cargaran con iret.
 *  @task_manager: administrador de tareas
 *  @cpu_state:    estado de la tarea que acaba de ser interrumpida
 *  Retorna: estado de la tarea a ejecutar (el mismo si no hay tareas) */
cpu_state_t *cpu_state_schedule(task_manager_t *task_manager, cpu_state_t *cpu_state);

/** add_task - Registra una tarea al final de la cola del administrador.
 *  @task_manager: administrador de tareas
 *  @task:         tarea a registrar (debe estar inicializada con init_task)
 *  Retorna: true si se registro, false si el arreglo esta lleno (256) */
bool add_task(task_manager_t *task_manager, task_t *task);
