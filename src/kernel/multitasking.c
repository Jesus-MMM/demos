#include "kernel/multitasking.h"
#include "kernel/gdt.h"

void init_task(global_descriptor_table *gdt, task_t *task, void (*entry)())
{
    task->cpu_state = (cpu_state_t *)(task->stack + TASK_STACK_SIZE - sizeof(cpu_state_t));

    task->cpu_state->eax = 0;
    task->cpu_state->ebx = 0;
    task->cpu_state->ecx = 0;
    task->cpu_state->edx = 0;

    task->cpu_state->esi = 0;
    task->cpu_state->edi = 0;
    task->cpu_state->ebp = 0;
    task->cpu_state->error = 0;

    /*
    task->cpu_state->gs = 0;
    task->cpu_state->fs = 0;
    task->cpu_state->es = 0;
    task->cpu_state->ds = 0;
*/

    // task->cpu_state->esp = ; TODO: need security levels
    task->cpu_state->eip = (uint32_t)entry;
    task->cpu_state->cs = gdt_get_code_selector(gdt);
    // task->cpu_state->ss = ; TODO: need security levels
    task->cpu_state->eflags = 0x202;
}
void init_task_manager(task_manager_t *task_manager)
{
    task_manager->num_tasks = 0;
    task_manager->current_task = -1;
}
cpu_state_t *cpu_state_schedule(task_manager_t *task_manager, cpu_state_t *cpu_state)
{
    if (task_manager->num_tasks == 0) {
        return cpu_state;
    }

    if (task_manager->current_task >= 0) {
        task_manager->tasks[task_manager->current_task]->cpu_state = cpu_state;
    }

    if (++task_manager->current_task >= task_manager->num_tasks) {
        task_manager->current_task %= task_manager->num_tasks;
    }
    return task_manager->tasks[task_manager->current_task]->cpu_state;
}

bool add_task(task_manager_t *task_manager, task_t *task)
{
    if (task_manager->num_tasks >= 256) {
        return false;
    }
    task_manager->tasks[task_manager->num_tasks++] = task;
    return true;
}
