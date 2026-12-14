/* pmm.c - Implementación del gestor de memoria física (PMM).
   Maneja un bitmap de bits sobre la memoria física: un bit por bloque de
   4 KB (1 = usado/reservado, 0 = libre). Provee asignación y liberación
   de bloques físicos al gránulo de página, sin paginación habilitada. */

#include "kernel/pmm.h"
#include "drivers/serial.h"
#include "types.h"

/* ------------------------------------------------------------------ */
/* Variables globales del gestor de memoria física                    */
/* ------------------------------------------------------------------ */

/* Tamaño total de memoria física en KB */
uint32_t g_pmm_memory_size_kb = 0;

/* Número de bloques actualmente en uso */
uint32_t g_pmm_used_blocks = 0;

/* Número máximo de bloques de memoria disponibles */
uint32_t g_pmm_max_blocks = 0;

/* Puntero al bitmap de memoria (uint32_t, 32 bits por entrada) */
uint32_t *g_pmm_bitmap = 0;

/* ------------------------------------------------------------------ */
/* Utilitario interno: set de memoria (reemplaza a memset de la libc) */
/* ------------------------------------------------------------------ */

static void pmm_memset(void *dst, uint8_t val, uint32_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint8_t *p = (uint8_t *)dst;
    while (count-- > 0) {
        *p++ = val;
    }
}

/* ------------------------------------------------------------------ */
/* Operaciones del bitmap                                             */
/* ------------------------------------------------------------------ */

void pmm_bitmap_set(uint32_t bit)
{
    g_pmm_bitmap[bit / 32U] |= (1U << (bit % 32U));
}

void pmm_bitmap_unset(uint32_t bit)
{
    g_pmm_bitmap[bit / 32U] &= ~(1U << (bit % 32U));
}

uint32_t pmm_bitmap_test(uint32_t bit)
{
    return g_pmm_bitmap[bit / 32U] & (1U << (bit % 32U));
}

int pmm_bitmap_first_free(void)
{
    /* Recorrer el bitmap palabra por palabra (más rápido que bit a bit).
       Una palabra 0xffffffff significa que todos sus bits están usados. */
    for (uint32_t i = 0; i < pmm_get_block_count() / 32U; i++) {
        if (g_pmm_bitmap[i] != 0xFFFFFFFFU) {
            for (uint32_t j = 0; j < 32U; j++) {
                uint32_t bit = 1U << j;
                if (!(g_pmm_bitmap[i] & bit)) {
                    return (int)((i * 4U * 8U) + j);
                }
            }
        }
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* Consultas                                                          */
/* ------------------------------------------------------------------ */

uint32_t pmm_get_block_count(void)
{
    return g_pmm_max_blocks;
}

uint32_t pmm_get_memory_size(void)
{
    return g_pmm_memory_size_kb;
}

uint32_t pmm_get_used_block_count(void)
{
    return g_pmm_used_blocks;
}

uint32_t pmm_get_free_block_count(void)
{
    return g_pmm_max_blocks - g_pmm_used_blocks;
}

/* ------------------------------------------------------------------ */
/* Inicialización del gestor                                          */
/* ------------------------------------------------------------------ */

void pmm_init(uint32_t mem_size_kb, physical_addr bitmap) // NOLINT(bugprone-easily-swappable-parameters)
{
    g_pmm_memory_size_kb = mem_size_kb;
    g_pmm_bitmap = (uint32_t *)(uintptr_t)bitmap; // NOLINT(performance-no-int-to-ptr)
    g_pmm_max_blocks = (pmm_get_memory_size() * 1024U) / PMM_BLOCK_SIZE;
    g_pmm_used_blocks = pmm_get_block_count();

    /* Por defecto, toda la memoria está en uso (bits a 1).
       El bitmap ocupa block_count / 8 bytes. */
    pmm_memset(g_pmm_bitmap, 0xFF,
               pmm_get_block_count() / PMM_BLOCKS_PER_BYTE);

    serial_write_string(COM1_BASE_ADDRESS, "[PMM] Initialized\n", 17);
}

void pmm_init_region(physical_addr base, uint32_t size) // NOLINT(bugprone-easily-swappable-parameters)
{
    int align = (int)(base / PMM_BLOCK_SIZE);
    int blocks = (int)(size / PMM_BLOCK_SIZE);

    for (; blocks > 0; blocks--) {
        pmm_bitmap_unset((uint32_t)align++);
        g_pmm_used_blocks--;
    }

    /* El primer bloque siempre queda marcado: evita que las asignaciones
       retorne nula (0) y protege la IVT y BDA de los primeros 64 KB. */
    pmm_bitmap_set(0);
}

void pmm_deinit_region(physical_addr base, uint32_t size) // NOLINT(bugprone-easily-swappable-parameters)
{
    int align = (int)(base / PMM_BLOCK_SIZE);
    int blocks = (int)(size / PMM_BLOCK_SIZE);

    for (; blocks > 0; blocks--) {
        pmm_bitmap_set((uint32_t)align++);
        g_pmm_used_blocks++;
    }
}

/* ------------------------------------------------------------------ */
/* Asignación y liberación de bloques                                 */
/* ------------------------------------------------------------------ */

void *pmm_alloc_block(void)
{
    if (pmm_get_free_block_count() <= 0) {
        return 0; /* sin memoria disponible */
    }

    int frame = pmm_bitmap_first_free();
    if (frame == -1) {
        return 0; /* sin memoria disponible */
    }

    pmm_bitmap_set((uint32_t)frame);

    physical_addr addr = (physical_addr)frame * PMM_BLOCK_SIZE;
    g_pmm_used_blocks++;

    return (void *)(uintptr_t)addr; // NOLINT(performance-no-int-to-ptr)
}

void pmm_free_block(void *p)
{
    physical_addr addr = (physical_addr)p;
    int frame = (int)(addr / PMM_BLOCK_SIZE);

    pmm_bitmap_unset((uint32_t)frame);
    g_pmm_used_blocks--;
}

void *pmm_alloc_blocks(uint32_t count)
{
    if (count == 0 || pmm_get_free_block_count() < count) {
        return 0;
    }

    uint32_t max_blocks = pmm_get_block_count();
    uint32_t consecutive = 0;
    uint32_t start_frame = 0;

    /* Buscar 'count' bits consecutivos a 0 (libres) en el bitmap. */
    for (uint32_t i = 0; i < max_blocks; i++) {
        if (!pmm_bitmap_test(i)) {
            if (consecutive == 0) {
                start_frame = i;
            }
            consecutive++;
            if (consecutive == count) {
                /* Marcar los bloques como usados. */
                for (uint32_t j = 0; j < count; j++) {
                    pmm_bitmap_set(start_frame + j);
                }
                g_pmm_used_blocks += count;
                physical_addr addr = start_frame * PMM_BLOCK_SIZE;
                return (void *)(uintptr_t)addr; // NOLINT(performance-no-int-to-ptr)
            }
        } else {
            consecutive = 0;
        }
    }

    return 0; /* no hay bloques contiguos libres */
}

void pmm_free_blocks(void *p, uint32_t count)
{
    if (p == 0 || count == 0) {
        return;
    }

    physical_addr addr = (physical_addr)p;
    uint32_t start_frame = (uint32_t)(addr / PMM_BLOCK_SIZE);

    for (uint32_t i = 0; i < count; i++) {
        pmm_bitmap_unset(start_frame + i);
    }

    g_pmm_used_blocks -= count;
}
