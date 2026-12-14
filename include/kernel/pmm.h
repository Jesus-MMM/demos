/* pmm.h - Gestor de memoria física (PMM) para i386.
   Divide el espacio de direcciones físicas en bloques de 4 KB y lleva un
   bitmap de bits (1 = bloque en uso/reservado, 0 = bloque libre) para
   asignar y liberar memoria en gránulos de página, sin paginación habilitada.
   Diseñado para inicializarse desde el mapa de memoria que provee la BIOS
   a través de la estructura Multiboot pasada por el cargador de arranque. */

#pragma once

#include "types.h"

/* Dirección física (32 bits, modo protegido sin paginación) */
typedef uint32_t physical_addr;

/* Constantes del gestor de bloques de memoria física */

/* Cantidad de bloques representados por un byte del bitmap (8 bits/byte) */
#define PMM_BLOCKS_PER_BYTE 8

/* Tamaño de cada bloque de memoria (4 KB, igual a una página al habilitar paginación) */
#define PMM_BLOCK_SIZE 4096

/* Alineación de bloques */
#define PMM_BLOCK_ALIGN PMM_BLOCK_SIZE

/* Variables globales del gestor de memoria física (definidas en pmm.c) */

/* Tamaño total de memoria física en KB (obtenido de la BIOS/bootloader) */
extern uint32_t g_pmm_memory_size_kb;

/* Número de bloques actualmente en uso */
extern uint32_t g_pmm_used_blocks;

/* Número máximo de bloques de memoria disponibles */
extern uint32_t g_pmm_max_blocks;

/* Puntero al bitmap de memoria. Cada bit representa un bloque de 4 KB:
   0 = libre, 1 = usado/reservado */
extern uint32_t *g_pmm_bitmap;

/* pmm_init - Inicializa el gestor de memoria física.
   Se llama una vez desde el kernel al arranque. Por defecto toda la memoria
   queda marcada como en uso; el kernel debe liberar las regiones válidas con
   pmm_init_region() usando el mapa de memoria de la BIOS.
   @mem_size_kb: tamaño total de RAM en KB (proveniente del bootloader)
   @bitmap: dirección física donde se ubicará el bitmap de bloques */
void pmm_init(uint32_t mem_size_kb, physical_addr bitmap);

/* pmm_init_region - Marca una región de memoria como disponible (libre).
   @base: dirección base de la región (debe estar alineada a 4 KB)
   @size: tamaño de la región en bytes (debe ser múltiplo de 4 KB) */
void pmm_init_region(physical_addr base, uint32_t size);

/* pmm_deinit_region - Marca una región de memoria como reservada (en uso).
   @base: dirección base de la región
   @size: tamaño de la región en bytes */
void pmm_deinit_region(physical_addr base, uint32_t size);

/* pmm_alloc_block - Asigna un bloque libre de 4 KB de memoria física.
   Retorna: puntero al bloque asignado, o NULL si no hay bloques libres */
void *pmm_alloc_block(void);

/* pmm_alloc_blocks - Asigna una secuencia de @count bloques consecutivos
   de 4 KB de memoria física.
   @count: cantidad de bloques consecutivos a asignar
   Retorna: puntero al primer bloque asignado, o NULL si no hay suficiente
   memoria contigua libre */
void *pmm_alloc_blocks(uint32_t count);

/* pmm_free_block - Libera un bloque de 4 KB previamente asignado.
   @p: puntero al bloque a liberar (debe ser múltiplo de 4 KB) */
void pmm_free_block(void *p);

/* pmm_free_blocks - Libera una secuencia de @count bloques consecutivos
   previamente asignada con pmm_alloc_blocks.
   @p:   puntero al primer bloque a liberar
   @count: cantidad de bloques consecutivos a liberar */
void pmm_free_blocks(void *p, uint32_t count);

/* pmm_get_block_count - Retorna la cantidad máxima de bloques de memoria.
   Retorna: número total de bloques (g_pmm_max_blocks) */
uint32_t pmm_get_block_count(void);

/* pmm_get_memory_size - Retorna el tamaño de memoria física en KB.
   Retorna: tamaño de memoria en KB (g_pmm_memory_size_kb) */
uint32_t pmm_get_memory_size(void);

/* pmm_get_used_block_count - Retorna la cantidad de bloques en uso.
   Retorna: bloques actualmente asignados (g_pmm_used_blocks) */
uint32_t pmm_get_used_block_count(void);

/* pmm_get_free_block_count - Retorna la cantidad de bloques libres.
   Retorna: bloques disponibles (g_pmm_max_blocks - g_pmm_used_blocks) */
uint32_t pmm_get_free_block_count(void);

/* Operaciones internas del bitmap (expuestas para uso avanzado/depuración) */

/* pmm_bitmap_set - Marca un bit como usado (1) en el bitmap.
   @bit: índice del bit (0 .. max_blocks-1) */
void pmm_bitmap_set(uint32_t bit);

/* pmm_bitmap_unset - Marca un bit como libre (0) en el bitmap.
   @bit: índice del bit (0 .. max_blocks-1) */
void pmm_bitmap_unset(uint32_t bit);

/* pmm_bitmap_test - Prueba si un bit está usado (1) o libre (0).
   @bit: índice del bit
   Retorna: distinto de cero si el bit está usado, cero si está libre */
uint32_t pmm_bitmap_test(uint32_t bit);

/* pmm_bitmap_first_free - Retorna el índice del primer bit libre del bitmap.
   Retorna: índice del primer bit libre, o -1 si no hay ninguno */
int pmm_bitmap_first_free(void);
