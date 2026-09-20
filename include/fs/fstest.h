/* fstest.h - Pruebas de autocomprobacion del filesystem FAT32 + VFS.
   Monta el disco FAT32 (leido via el driver ATA/IDE) y ejecuta una serie
   de verificaciones de montaje, listado de directorios y lectura de
   archivos, imprimiendo el resultado por el puerto serie. */

#pragma once

/** fs_init - Inicializa el VFS y monta la particion FAT32 del disco ATA.
    Es independiente de las pruebas: el resto del kernel (p.ej. carga de
    archivos desde tareas) necesita el filesystem montado aunque las
    pruebas esten desactivadas.
    Return: 0 si el montaje fue exitoso, negativo en error. */
int fs_init(void);

/** fs_test_run - Ejecuta las pruebas del filesystem sobre el disco ATA.
    Asume que fs_init() ya se llamo.
    Return: 0 si todas las pruebas pasan, otro valor en caso contrario. */
int fs_test_run(void);
