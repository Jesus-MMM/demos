---
title: "Gestor de memoria física (PMM)"
order: 5
---

# Gestor de memoria física (PMM) (`include/kernel/pmm.h` / `src/kernel/pmm.c`)

## Propósito

El **gestor de memoria física (PMM)** es el módulo responsable de llevar el control de qué bloques de memoria física están libres y cuáles están en uso. DemOS no usa paginación (está deshabilitada en esta etapa), por lo que las **direcciones virtuales son iguales a las físicas**.

El PMM divide el espacio de direcciones físicas en **bloques de 4 KB** (el mismo tamaño que una página de memoria cuando se habilite paginación en el futuro) y usa un **bitmap de bits** para saber si cada bloque está libre (bit 0) o reservado (bit 1).

## Por qué DemOS necesita un PMM

Sin un gestor de memoria:

1. No hay forma de saber qué áreas de RAM están ocupadas por el kernel, el bitmap, los drivers o los buffers de video
2. Cualquier asignación podría sobrescribir datos críticos (IVT, BDA, código del kernel)
3. No hay forma de liberar memoria después de usarla
4. Los buffers grandes (fondo de pantalla, back buffer, raw de PNG) no tienen un lugar seguro donde residir

## Diseño del PMM

### Bloques de memoria

Cada bloque tiene un tamaño fijo de **4 KB** (4096 bytes), igual al tamaño de una página x86. Esto simplifica la asignación y prepara el terreno para la paginación futura.

```c
#define PMM_BLOCK_SIZE 4096      // 4 KB por bloque
#define PMM_BLOCKS_PER_BYTE 8    // 8 bloques representados por un byte del bitmap
#define PMM_BLOCK_ALIGN PMM_BLOCK_SIZE
```

### Bitmap de bits

Un bit por bloque: `0 = libre`, `1 = usado/reservado`. El bitmap se almacena como un arreglo de `uint32_t`, donde cada entero representa 32 bloques.

```
Bitmap: [ uint32_t[0] | uint32_t[1] | uint32_t[2] | ... ]
         |__32 bits__|__32 bits__|__32 bits__|

Bloque 0: bit 0 de uint32_t[0]
Bloque 1: bit 1 de uint32_t[0]
...
Bloque 31: bit 31 de uint32_t[0]
Bloque 32: bit 0 de uint32_t[1]
```

### Variables globales

| Variable | Tipo | Propósito |
|----------|------|-----------|
| `g_pmm_memory_size_kb` | `uint32_t` | Tamaño total de RAM en KB (desde la BIOS/bootloader) |
| `g_pmm_used_blocks` | `uint32_t` | Número de bloques actualmente en uso |
| `g_pmm_max_blocks` | `uint32_t` | Número máximo de bloques disponibles (total de RAM / 4 KB) |
| `g_pmm_bitmap` | `uint32_t *` | Puntero al bitmap de memoria |

### Constantes

| Constante | Valor | Significado |
|-----------|-------|-------------|
| `PMM_BLOCK_SIZE` | `4096` | Tamaño de cada bloque (4 KB) |
| `PMM_BLOCKS_PER_BYTE` | `8` | Bloques por byte del bitmap |
| `PMM_BLOCK_ALIGN` | `4096` | Alineación de bloques |

## Flujo de inicialización

```mermaid
flowchart TD
    A["GRUB pasa puntero Multiboot en EBX"] --> B["loader.s: push ebx → kernel_main"]
    B --> C["kernel_main lee memoryHi del bootinfo"]
    C --> D["pmm_init(mem_size_kb, bitmap_addr)"]
    D --> E["Toda la memoria marcada como usada<br/>(bitmap a 0xFF)"]
    E --> F["pmm_init_region(2 MB, RAM_total - 2 MB)"]
    F --> G["Liberar memoria usable desde 2 MB en adelante"]
    G --> H["Asignar buffers grandes por PMM:<br/>background_pixels, vga_palette, back_buffer, raw_scratch"]
```

### `pmm_init()` — Inicialización del gestor

```c
void pmm_init(uint32_t mem_size_kb, physical_addr bitmap)
```

1. Guarda el tamaño de memoria en KB (`g_pmm_memory_size_kb`)
2. Guarda el puntero al bitmap (`g_pmm_bitmap`)
3. Calcula el número máximo de bloques: `mem_size_kb * 1024 / 4096`
4. Marca **toda la memoria como usada** (llena el bitmap con `0xFF`)
5. Esto es intencional: por defecto nada es confiable hasta que el kernel libere regiones válidas

### `pmm_init_region()` — Liberar una región de memoria

```c
void pmm_init_region(physical_addr base, uint32_t size)
```

Marca como libres los bloques que cubren el rango `[base, base + size)`. El kernel lo usa para decirle al PMM qué regiones de la RAM son seguras para usar, según el mapa de memoria de la BIOS.

> **Nota**: El bloque 0 (primeros 4 KB, direcciones `0x00000000`–`0x00000FFF`) **siempre queda marcado como usado**. Esto evita que `pmm_alloc_block()` retorne `NULL` (0) como dirección válida, y protege la **IVT** (Interrupt Vector Table) y la **BDA** (BIOS Data Area) de los primeros 64 KB.

## Funciones públicas

### Asignación

| Función | Propósito |
|---------|-----------|
| `pmm_alloc_block()` | Asigna **un** bloque libre de 4 KB. Retorna la dirección física o `NULL` |
| `pmm_alloc_blocks(count)` | Asigna **count** bloques **consecutivos**. Retorna la primera dirección o `NULL` |

### Liberación

| Función | Propósito |
|---------|-----------|
| `pmm_free_block(p)` | Libera un bloque previamente asignado |
| `pmm_free_blocks(p, count)` | Libera una secuencia de bloques consecutivos |

### Consultas

| Función | Propósito |
|---------|-----------|
| `pmm_get_block_count()` | Retorna `g_pmm_max_blocks` |
| `pmm_get_memory_size()` | Retorna `g_pmm_memory_size_kb` |
| `pmm_get_used_block_count()` | Retorna `g_pmm_used_blocks` |
| `pmm_get_free_block_count()` | Retorna bloques libres (`max - used`) |

### Operaciones del bitmap (avanzado/depuración)

| Función | Propósito |
|---------|-----------|
| `pmm_bitmap_set(bit)` | Marca el bit como usado (1) |
| `pmm_bitmap_unset(bit)` | Marca el bit como libre (0) |
| `pmm_bitmap_test(bit)` | Retorna distinto de 0 si el bit está usado |
| `pmm_bitmap_first_free()` | Retorna el índice del primer bit libre, o -1 |

## Integración en el kernel

El PMM se usa para asignar los buffers grandes del sistema, evitando variables estáticas masivas en `.bss`:

| Componente | Buffer | Tamaño | Bloques PMM |
|------------|--------|--------|-------------|
| `src/kernel/main.c` | `background_pixels` | 64 KB | 16 |
| `src/kernel/main.c` | `vga_palette` | 4 KB | 1 |
| `src/kernel/main.c` | `file_data` (temporal PNG) | 40 KB | 10 |
| `src/gui/graphic_context.c` | `back_buffer` | 64 KB | 16 |
| `src/util/png.c` | `raw_scratch` | 256 KB | 64 |

### Ejemplo: asignación de `background_pixels`

```c
background_pixels = (uint8_t *)pmm_alloc_blocks(16); /* 64 KB */
vga_palette       = (uint8_t (*)[3])pmm_alloc_blocks(1); /* 4 KB */
```

### Ejemplo: asignación de `back_buffer` (gráfico)

```c
if (back_buffer == NULL) {
    back_buffer = (uint8_t *)pmm_alloc_blocks(16); /* 64 KB */
}
```

### Ejemplo: asignación de `raw_scratch` (PNG)

```c
if (raw_scratch == NULL) {
    raw_scratch = (uint8_t *)pmm_alloc_blocks(64); /* 256 KB */
}
```

## Diagrama del flujo de asignación

```mermaid
flowchart TD
    A["pmm_alloc_block"] --> B["¿Hay bloques libres?"]
    B -->|No| C["Retorna NULL"]
    B -->|Sí| D["pmm_bitmap_first_free()"]
    D --> E["Buscar bit a 0 en bitmap"]
    E --> F["pmm_bitmap_set(frame)"]
    F --> G["Marcar bloque como usado"]
    G --> H["g_pmm_used_blocks++"]
    H --> I["Retornar frame * 4096"]

    J["pmm_alloc_blocks(count)"] --> K["Buscar count bits consecutivos a 0"]
    K --> L["¿Encontrados?"]
    L -->|No| M["Retorna NULL"]
    L -->|Sí| N["Marcar todos como usados"]
    N --> O["Retornar start_frame * 4096"]
```

## Paso de información de memoria desde GRUB

`asm/loader.s` recibe el puntero a la estructura Multiboot en el registro **EBX** (proporcionado por GRUB) y lo pasa como primer argumento a `kernel_main()`:

```nasm
loader:
    mov esp, kernel_stack + KERNEL_STACK_SIZE
    push ebx          ; puntero a multiboot_info
    call kernel_main
    add esp, 4
```

En `kernel_main(void *bootinfo)` se lee el campo `memoryHi` (KB de memoria extendida desde 1 MB) y se inicializa el PMM:

```c
if (mbi != 0 && (mbi->flags & 0x1U)) {
    mem_size_kb = mbi->memoryHi;
}
pmm_init(mem_size_kb, (physical_addr)pmm_bitmap);
```

## Limitaciones actuales

1. **Sin paginación**: las direcciones son físicas directas. Cuando se añada paginación, el PMM seguirá gestionando marcos físicos, pero se necesitará un gestor de memoria virtual encima.
2. **Bitmap estático**: `pmm_bitmap` tiene 64 KB, suficiente para gestionar hasta ~2 GB de RAM. Para más memoria haría falta un bitmap más grande o multinivel.
3. **Sin desfragmentación**: `pmm_alloc_blocks` busca bloques consecutivos libres; si la memoria está fragmentada, puede fallar aunque haya bloques sueltos libres.
