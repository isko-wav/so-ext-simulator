//GAB

/*
 * simul_ext.c - simplified ext file system simulator (Operating Systems 2026-2027)
 *
 * Part 2 (branch-p2): save_partition(), cmd_dir(), cmd_imprimir(), cmd_copy().
 *
 * Layout of particion.bin (100 blocks of 512 bytes, no boot block):
 *   block 0       superblock
 *   block 1       bytemaps (24 bytes for inodes, 100 bytes for blocks)
 *   block 2       inode list (24 inodes; 0 and 1 reserved, 2 = root directory)
 *   block 3       directory (20 entries; entry 0 is "." -> inode 2)
 *   blocks 4-99   data blocks (96)
 * In a bytemap, 1 = occupied and 0 = free. Unused block pointers of an inode
 * are NULL_BLOQUE (FFFFH) and unused directory entries have NULL_INODO (FFFFH).
 */

#include <stdio.h>
#include <string.h>
#include "headers.h"

#define LONGITUD_COMANDO 100

/*
 * save_partition: writes the whole in-memory partition back to particion.bin
 * (superblock, bytemaps, inodes, directory and the 96 data blocks).
 */
void save_partition(EXT_SIMPLE_SUPERBLOCK *ext_superblock,
                    EXT_BYTE_MAPS *ext_bytemaps,
                    EXT_BLQ_INODOS *inodos, EXT_ENTRADA_DIR *directorio,
                    EXT_DATOS *memdatos, FILE *fich)
{
    rewind(fich);
    /* blocks 0-3: metadata, in layout order */
    fwrite(ext_superblock, SIZE_BLOQUE, 1, fich);
    fwrite(ext_bytemaps, SIZE_BLOQUE, 1, fich);
    fwrite(inodos, SIZE_BLOQUE, 1, fich);
    fwrite(directorio, sizeof(EXT_ENTRADA_DIR), MAX_FICHEROS, fich);
    /* the directory is smaller than a block: jump to the first data block */
    fseek(fich, PRIM_BLOQUE_DATOS * SIZE_BLOQUE, SEEK_SET);
    fwrite(memdatos, SIZE_BLOQUE, MAX_BLOQUES_DATOS, fich);
    fflush(fich);
}

/*
 * cmd_dir: lists all files except the root entry ".". For each file it
 * shows its name, size, inode and the blocks it occupies.
 */
void cmd_dir(EXT_ENTRADA_DIR *directorio, EXT_BLQ_INODOS *inodos)
{
    int i, j;
    unsigned short ninodo;

    printf("%-16s %10s %6s  %s\n", "Name", "Size", "Inode", "Blocks");
    for (i = 1; i < MAX_FICHEROS; i++) {      /* entry 0 is "." */
        if (directorio[i].dir_inodo == NULL_INODO)   /* empty entry */
            continue;
        ninodo = directorio[i].dir_inodo;
        printf("%-16s %10u %6hu  ", directorio[i].dir_nfich,
               inodos->blq_inodos[ninodo].size_fichero, ninodo);
        for (j = 0; j < MAX_NUMS_BLOQUE_INODO; j++) {
            if (inodos->blq_inodos[ninodo].i_nbloque[j] != NULL_BLOQUE)
                printf("%hu ", inodos->blq_inodos[ninodo].i_nbloque[j]);
        }
        printf("\n");
    }
}

/*
 * find_file: returns the index of the directory entry with that name
 * (case sensitive), or -1 if it does not exist. "inodos" is unused; it is
 * kept so the signature stays the same for the whole team.
 */
int find_file(EXT_ENTRADA_DIR *directorio, EXT_BLQ_INODOS *inodos,
              char *nombre)
{
    int i;

    for (i = 0; i < MAX_FICHEROS; i++) {
        if (directorio[i].dir_inodo != NULL_INODO &&
            strcmp(directorio[i].dir_nfich, nombre) == 0)
            return i;
    }
    return -1;
}

/*
 * cmd_imprimir: prints the contents of a file as text, joining its blocks in
 * the order of the inode's block list. Returns 0, or -1 if the file does
 * not exist.
 */
int cmd_imprimir(EXT_ENTRADA_DIR *directorio, EXT_BLQ_INODOS *inodos,
                 EXT_DATOS *memdatos, char *nombre)
{
    char texto[MAX_NUMS_BLOQUE_INODO * SIZE_BLOQUE + 1];
    EXT_SIMPLE_INODE *inodo;
    int entrada, i, nbytes;

    entrada = find_file(directorio, inodos, nombre);
    if (entrada < 0) {
        printf("ERROR: the file %s does not exist\n", nombre);
        return -1;
    }
    inodo = &inodos->blq_inodos[directorio[entrada].dir_inodo];

    nbytes = 0;
    for (i = 0; i < MAX_NUMS_BLOQUE_INODO; i++) {
        if (inodo->i_nbloque[i] == NULL_BLOQUE)   /* no more blocks */
            break;
        /* block numbers are absolute; memdatos starts at block 4 */
        memcpy(&texto[nbytes],
               memdatos[inodo->i_nbloque[i] - PRIM_BLOQUE_DATOS].dato,
               SIZE_BLOQUE);
        nbytes = nbytes + SIZE_BLOQUE;
    }
    /* the last block is only partly used: cut the text at the file size */
    if (inodo->size_fichero < (unsigned int)nbytes)
        texto[inodo->size_fichero] = '\0';
    else
        texto[nbytes] = '\0';
    puts(texto);
    return 0;
}

/*
 * cmd_copy: copies a file. The destination must NOT already exist.
 *   1. take the first free inode, copy the size and mark it busy;
 *   2. for each source block, take the first free block, copy the data with
 *      memcpy() and mark it busy;
 *   3. create the directory entry in the first free slot;
 *   4. save the partition to particion.bin.
 * Returns 0 on success, or -1 on error (the partition is left unchanged).
 */
int cmd_copy(EXT_ENTRADA_DIR *directorio, EXT_BLQ_INODOS *inodos,
             EXT_BYTE_MAPS *ext_bytemaps,
             EXT_SIMPLE_SUPERBLOCK *ext_superblock,
             EXT_DATOS *memdatos, char *nombreorigen, char *nombredestino,
             FILE *fich)
{
    EXT_SIMPLE_INODE *inodoorigen, *inododestino;
    int entrada, i, j, ninodo, nbloque, nbloques, libres, entdir;

    entrada = find_file(directorio, inodos, nombreorigen);
    if (entrada < 0) {
        printf("ERROR: the file %s does not exist\n", nombreorigen);
        return -1;
    }
    if (find_file(directorio, inodos, nombredestino) >= 0) {
        printf("ERROR: the file %s already exists\n", nombredestino);
        return -1;
    }
    if (strlen(nombredestino) >= LEN_NFICH) {
        printf("ERROR: the name %s is too long\n", nombredestino);
        return -1;
    }
    /* first free inode */
    ninodo = -1;
    for (i = 0; i < MAX_INODOS; i++) {
        if (ext_bytemaps->bmap_inodos[i] == 0) {
            ninodo = i;
            break;
        }
    }
    if (ninodo < 0) {
        printf("ERROR: there are no free inodes\n");
        return -1;
    }
    inodoorigen = &inodos->blq_inodos[directorio[entrada].dir_inodo];
    inododestino = &inodos->blq_inodos[ninodo];

    /* Check everything BEFORE modifying anything, so a failure leaves
       the partition untouched: enough free blocks and a free directory slot. */
    nbloques = 0;
    for (i = 0; i < MAX_NUMS_BLOQUE_INODO; i++) {
        if (inodoorigen->i_nbloque[i] == NULL_BLOQUE)
            break;
        nbloques++;
    }
    libres = 0;
    for (j = PRIM_BLOQUE_DATOS; j < MAX_BLOQUES_PARTICION; j++) {
        if (ext_bytemaps->bmap_bloques[j] == 0)
            libres++;
    }
    if (libres < nbloques) {
        printf("ERROR: there are no free blocks\n");
        return -1;
    }
    entdir = -1;
    for (i = 0; i < MAX_FICHEROS; i++) {
        if (directorio[i].dir_inodo == NULL_INODO) {
            entdir = i;
            break;
        }
    }
    if (entdir < 0) {
        printf("ERROR: the directory is full\n");
        return -1;
    }

    /* new inode: same size, marked busy */
    inododestino->size_fichero = inodoorigen->size_fichero;
    ext_bytemaps->bmap_inodos[ninodo] = 1;
    ext_superblock->s_free_inodes_count--;

    for (i = 0; i < MAX_NUMS_BLOQUE_INODO; i++)   /* no blocks yet */
        inododestino->i_nbloque[i] = NULL_BLOQUE;

    /* copy block by block, in order, into the first free blocks */
    for (i = 0; i < MAX_NUMS_BLOQUE_INODO; i++) {
        if (inodoorigen->i_nbloque[i] == NULL_BLOQUE)
            break;
        nbloque = -1;
        for (j = PRIM_BLOQUE_DATOS; j < MAX_BLOQUES_PARTICION; j++) {
            if (ext_bytemaps->bmap_bloques[j] == 0) {
                nbloque = j;
                break;
            }
        }
        inododestino->i_nbloque[i] = nbloque; /* nbloque >= 0: checked above */
        memcpy(memdatos[nbloque - PRIM_BLOQUE_DATOS].dato,
               memdatos[inodoorigen->i_nbloque[i] - PRIM_BLOQUE_DATOS].dato,
               SIZE_BLOQUE);
        ext_bytemaps->bmap_bloques[nbloque] = 1;
        ext_superblock->s_free_blocks_count--;
    }

    /* directory entry: name and inode number */
    strcpy(directorio[entdir].dir_nfich, nombredestino);
    directorio[entdir].dir_inodo = ninodo;

    save_partition(ext_superblock, ext_bytemaps, inodos, directorio,
                   memdatos, fich);
    return 0;
}

/*
 * Temporary test harness for Person 2 (build with: gcc -DTEST_P2 simul_ext.c).
 * It loads particion.bin directly and checks dir, imprimir and copy with
 * 1-block and multi-block files. The expected values assume the initial
 * partition, and the tests modify it: restore particion.bin before each run.
 */
#ifdef TEST_P2

static void check(char *texto, int ok)
{
    if (ok)
        printf("   [OK]   %s\n", texto);
    else
        printf("   [FAIL] %s\n", texto);
}

int main(void)
{
    EXT_SIMPLE_SUPERBLOCK ext_superblock;
    EXT_BYTE_MAPS ext_bytemaps;
    EXT_BLQ_INODOS ext_blq_inodos;
    EXT_ENTRADA_DIR directorio[MAX_FICHEROS];
    EXT_DATOS memdatos[MAX_BLOQUES_DATOS];
    EXT_DATOS datosfich[MAX_BLOQUES_PARTICION];
    FILE *fent;
    int i, entrada;

    printf("Loading particion.bin...\n");
    fent = fopen("particion.bin", "r+b");
    if (fent == NULL) {
        printf("ERROR: cannot open particion.bin\n");
        return 1;
    }
    fread(datosfich, SIZE_BLOQUE, MAX_BLOQUES_PARTICION, fent);
    memcpy(&ext_superblock, &datosfich[0], SIZE_BLOQUE);
    memcpy(&ext_bytemaps,   &datosfich[1], SIZE_BLOQUE);
    memcpy(&ext_blq_inodos, &datosfich[2], SIZE_BLOQUE);
    memcpy(directorio, &datosfich[3], MAX_FICHEROS * sizeof(EXT_ENTRADA_DIR));
    memcpy(memdatos, &datosfich[PRIM_BLOQUE_DATOS],
           MAX_BLOQUES_DATOS * SIZE_BLOQUE);

    printf("\n========== TEST 1: dir ==========\n");
    printf("(expected: 3 files, BelloGal.txt / HOLA.txt / CHISTE.txt)\n");
    cmd_dir(directorio, &ext_blq_inodos);
    check("find_file finds the 3 files of the partition",
          find_file(directorio, &ext_blq_inodos, "BelloGal.txt") >= 0 &&
          find_file(directorio, &ext_blq_inodos, "HOLA.txt") >= 0 &&
          find_file(directorio, &ext_blq_inodos, "CHISTE.txt") >= 0);
    check("the root entry '.' is entry 0 (cmd_dir must not show it)",
          find_file(directorio, &ext_blq_inodos, ".") == 0);

    printf("\n========== TEST 2: imprimir HOLA.txt (1 block) ==========\n");
    printf("(expected text: OLA KE ASE?)\n");
    check("cmd_imprimir returns 0",
          cmd_imprimir(directorio, &ext_blq_inodos, memdatos,
                        "HOLA.txt") == 0);

    printf("\n========== TEST 3: imprimir BelloGal.txt (3 blocks: 6, 9, 8) ==========\n");
    printf("(the 3 blocks must be joined in inode order 6 -> 9 -> 8)\n");
    check("cmd_imprimir returns 0",
          cmd_imprimir(directorio, &ext_blq_inodos, memdatos,
                       "BelloGal.txt") == 0);
    printf("\n--- error case: a file that does not exist ---\n");
    check("cmd_imprimir returns -1 for NOEXISTE.txt",
          cmd_imprimir(directorio, &ext_blq_inodos, memdatos,
                       "NOEXISTE.txt") == -1);

    printf("\n========== TEST 4: copy HOLA.txt -> HOLA2.txt (1 block) ==========\n");
    printf("(expected: first free inode = 4, first free block = 5)\n");
    check("cmd_copy returns 0",
          cmd_copy(directorio, &ext_blq_inodos, &ext_bytemaps,
                   &ext_superblock, memdatos, "HOLA.txt", "HOLA2.txt",
                   fent) == 0);
    check("inode 4 (the first free inode) is now busy",
          ext_bytemaps.bmap_inodos[4] == 1);
    check("block 5 (the first free block) is now busy",
          ext_bytemaps.bmap_bloques[5] == 1);
    check("the new inode 4 has size 11 (same as HOLA.txt)",
          ext_blq_inodos.blq_inodos[4].size_fichero == 11);
    check("the new inode 4 points to block 5 and the rest are NULL",
          ext_blq_inodos.blq_inodos[4].i_nbloque[0] == 5 &&
          ext_blq_inodos.blq_inodos[4].i_nbloque[1] == NULL_BLOQUE);
    entrada = find_file(directorio, &ext_blq_inodos, "HOLA2.txt");
    check("new directory entry HOLA2.txt created pointing to inode 4",
          entrada >= 0 && directorio[entrada].dir_inodo == 4);
    check("superblock updated: free inodes 18 -> 17",
          ext_superblock.s_free_inodes_count == 17);
    check("superblock updated: free blocks 91 -> 90",
          ext_superblock.s_free_blocks_count == 90);
    check("data copied with memcpy(): block 5 == block 4",
          memcmp(memdatos[5 - PRIM_BLOQUE_DATOS].dato,
                 memdatos[4 - PRIM_BLOQUE_DATOS].dato, SIZE_BLOQUE) == 0);
    printf("--- content of the new file (imprimir HOLA2.txt) ---\n");
    cmd_imprimir(directorio, &ext_blq_inodos, memdatos, "HOLA2.txt");
    printf("--- error case: destination already exists ---\n");
    check("cmd_copy returns -1 because HOLA2.txt already exists",
          cmd_copy(directorio, &ext_blq_inodos, &ext_bytemaps,
                   &ext_superblock, memdatos, "HOLA.txt", "HOLA2.txt",
                   fent) == -1);

    printf("\n========== TEST 5: copy BelloGal.txt -> BelloGal2.txt (3 blocks) ==========\n");
    printf("(expected: next free inode = 6, next free blocks = 10, 11, 12)\n");
    check("cmd_copy returns 0",
          cmd_copy(directorio, &ext_blq_inodos, &ext_bytemaps,
                   &ext_superblock, memdatos, "BelloGal.txt",
                   "BelloGal2.txt", fent) == 0);
    check("inode 6 (the next free inode) is now busy",
          ext_bytemaps.bmap_inodos[6] == 1);
    check("blocks 10, 11 and 12 are now busy",
          ext_bytemaps.bmap_bloques[10] == 1 &&
          ext_bytemaps.bmap_bloques[11] == 1 &&
          ext_bytemaps.bmap_bloques[12] == 1);
    check("the new inode 6 points to blocks 10, 11, 12 in order",
          ext_blq_inodos.blq_inodos[6].i_nbloque[0] == 10 &&
          ext_blq_inodos.blq_inodos[6].i_nbloque[1] == 11 &&
          ext_blq_inodos.blq_inodos[6].i_nbloque[2] == 12 &&
          ext_blq_inodos.blq_inodos[6].i_nbloque[3] == NULL_BLOQUE);
    check("the new inode 6 has size 1289 (same as BelloGal.txt)",
          ext_blq_inodos.blq_inodos[6].size_fichero == 1289);
    entrada = find_file(directorio, &ext_blq_inodos, "BelloGal2.txt");
    check("new directory entry BelloGal2.txt created pointing to inode 6",
          entrada >= 0 && directorio[entrada].dir_inodo == 6);
    check("superblock updated: free inodes 17 -> 16",
          ext_superblock.s_free_inodes_count == 16);
    check("superblock updated: free blocks 90 -> 87",
          ext_superblock.s_free_blocks_count == 87);
    check("data copied with memcpy(): block 10 == block 6",
          memcmp(memdatos[10 - PRIM_BLOQUE_DATOS].dato,
                 memdatos[6 - PRIM_BLOQUE_DATOS].dato, SIZE_BLOQUE) == 0);
    check("data copied with memcpy(): block 11 == block 9",
          memcmp(memdatos[11 - PRIM_BLOQUE_DATOS].dato,
                 memdatos[9 - PRIM_BLOQUE_DATOS].dato, SIZE_BLOQUE) == 0);
    check("data copied with memcpy(): block 12 == block 8",
          memcmp(memdatos[12 - PRIM_BLOQUE_DATOS].dato,
                 memdatos[8 - PRIM_BLOQUE_DATOS].dato, SIZE_BLOQUE) == 0);
    printf("--- content of the new file (imprimir BelloGal2.txt) ---\n");
    cmd_imprimir(directorio, &ext_blq_inodos, memdatos, "BelloGal2.txt");
    printf("--- error case: source does not exist ---\n");
    check("cmd_copy returns -1 because NOEXISTE.txt does not exist",
          cmd_copy(directorio, &ext_blq_inodos, &ext_bytemaps,
                   &ext_superblock, memdatos, "NOEXISTE.txt", "X.txt",
                   fent) == -1);

    printf("\n========== TEST 5b: copy failures leave everything untouched ==========\n");
    {
        EXT_BYTE_MAPS bm_lleno, bm_antes;
        EXT_ENTRADA_DIR dir_lleno[MAX_FICHEROS];
        unsigned int libres_i = ext_superblock.s_free_inodes_count;
        unsigned int libres_b = ext_superblock.s_free_blocks_count;

        memcpy(&bm_antes, &ext_bytemaps, sizeof(EXT_BYTE_MAPS));

        memcpy(&bm_lleno, &ext_bytemaps, sizeof(EXT_BYTE_MAPS));
        for (i = PRIM_BLOQUE_DATOS; i < MAX_BLOQUES_PARTICION; i++)
            bm_lleno.bmap_bloques[i] = 1;
        check("no free blocks: cmd_copy returns -1",
              cmd_copy(directorio, &ext_blq_inodos, &bm_lleno,
                       &ext_superblock, memdatos, "BelloGal.txt",
                       "LLENO.txt", fent) == -1);
        check("no free blocks: inode bytemap and counters unchanged",
              memcmp(bm_lleno.bmap_inodos, bm_antes.bmap_inodos,
                     MAX_INODOS) == 0 &&
              ext_superblock.s_free_inodes_count == libres_i &&
              ext_superblock.s_free_blocks_count == libres_b);
        check("no free blocks: no directory entry LLENO.txt",
              find_file(directorio, &ext_blq_inodos, "LLENO.txt") < 0);

        memcpy(dir_lleno, directorio, sizeof(dir_lleno));
        for (i = 0; i < MAX_FICHEROS; i++) {
            if (dir_lleno[i].dir_inodo == NULL_INODO) {
                strcpy(dir_lleno[i].dir_nfich, "x");
                dir_lleno[i].dir_inodo = 0;
            }
        }
        check("directory full: cmd_copy returns -1",
              cmd_copy(dir_lleno, &ext_blq_inodos, &ext_bytemaps,
                       &ext_superblock, memdatos, "HOLA.txt",
                       "LLENO.txt", fent) == -1);
        check("directory full: bytemaps and counters unchanged",
              memcmp(&ext_bytemaps, &bm_antes, sizeof(EXT_BYTE_MAPS)) == 0 &&
              ext_superblock.s_free_inodes_count == libres_i &&
              ext_superblock.s_free_blocks_count == libres_b);
    }

    printf("\n========== TEST 6: particion.bin was saved correctly ==========\n");
    fclose(fent);
    fent = fopen("particion.bin", "rb");
    if (fent == NULL) {
        printf("ERROR: cannot open particion.bin\n");
        return 1;
    }
    fread(datosfich, SIZE_BLOQUE, MAX_BLOQUES_PARTICION, fent);
    {
        EXT_SIMPLE_SUPERBLOCK sup_disco;
        EXT_BYTE_MAPS byt_disco;
        EXT_BLQ_INODOS ino_disco;
        EXT_ENTRADA_DIR dir_disco[MAX_FICHEROS];
        int e1, e2;

        memcpy(&sup_disco, &datosfich[0], SIZE_BLOQUE);
        memcpy(&byt_disco, &datosfich[1], SIZE_BLOQUE);
        memcpy(&ino_disco, &datosfich[2], SIZE_BLOQUE);
        memcpy(dir_disco, &datosfich[3],
               MAX_FICHEROS * sizeof(EXT_ENTRADA_DIR));

        check("superblock saved: free inodes = 16 and free blocks = 87",
              sup_disco.s_free_inodes_count == 16 &&
              sup_disco.s_free_blocks_count == 87);
        check("bytemaps saved: inodes 4 and 6 busy, blocks 5, 10, 11, 12 busy",
              byt_disco.bmap_inodos[4] == 1 && byt_disco.bmap_inodos[6] == 1 &&
              byt_disco.bmap_bloques[5] == 1 &&
              byt_disco.bmap_bloques[10] == 1 &&
              byt_disco.bmap_bloques[11] == 1 &&
              byt_disco.bmap_bloques[12] == 1);
        check("inodes saved: inode 4 has size 11 and block 5",
              ino_disco.blq_inodos[4].size_fichero == 11 &&
              ino_disco.blq_inodos[4].i_nbloque[0] == 5);
        check("inodes saved: inode 6 has size 1289 and blocks 10, 11, 12",
              ino_disco.blq_inodos[6].size_fichero == 1289 &&
              ino_disco.blq_inodos[6].i_nbloque[0] == 10 &&
              ino_disco.blq_inodos[6].i_nbloque[1] == 11 &&
              ino_disco.blq_inodos[6].i_nbloque[2] == 12);
        e1 = e2 = -1;
        for (i = 0; i < MAX_FICHEROS; i++) {
            if (dir_disco[i].dir_inodo != NULL_INODO) {
                if (strcmp(dir_disco[i].dir_nfich, "HOLA2.txt") == 0)
                    e1 = i;
                if (strcmp(dir_disco[i].dir_nfich, "BelloGal2.txt") == 0)
                    e2 = i;
            }
        }
        check("directory saved: entries HOLA2.txt (inode 4) and BelloGal2.txt (inode 6)",
              e1 >= 0 && dir_disco[e1].dir_inodo == 4 &&
              e2 >= 0 && dir_disco[e2].dir_inodo == 6);
        check("data saved: block 5 on disk == block 4 on disk",
              memcmp(&datosfich[5], &datosfich[4], SIZE_BLOQUE) == 0);
        check("data saved: block 10 on disk == block 6 on disk",
              memcmp(&datosfich[10], &datosfich[6], SIZE_BLOQUE) == 0);
    }
    fclose(fent);

    printf("\n========== FINAL STATE ==========\n");
    cmd_dir(directorio, &ext_blq_inodos);
    printf("inode bytemap: ");
    for (i = 0; i < MAX_INODOS; i++)
        printf("%d", ext_bytemaps.bmap_inodos[i]);
    printf("\nblock bytemap (0..24): ");
    for (i = 0; i < 25; i++)
        printf("%d", ext_bytemaps.bmap_bloques[i]);
    printf("\n\nAll tests finished. Restore the partition with: "
           "git checkout -- particion.bin\n");
    return 0;
}

#else

/* Minimal command loop so this branch runs on its own; the team's main()
   (with init_partition, info, bytemaps, rename, remove) replaces it. */
int main(void)
{
    char comando[LONGITUD_COMANDO];
    char orden[LONGITUD_COMANDO];
    char argumento1[LONGITUD_COMANDO];
    char argumento2[LONGITUD_COMANDO];
    int ncampos;
    EXT_SIMPLE_SUPERBLOCK ext_superblock;
    EXT_BYTE_MAPS ext_bytemaps;
    EXT_BLQ_INODOS ext_blq_inodos;
    EXT_ENTRADA_DIR directorio[MAX_FICHEROS];
    EXT_DATOS memdatos[MAX_BLOQUES_DATOS];
    EXT_DATOS datosfich[MAX_BLOQUES_PARTICION];
    FILE *fent;

    fent = fopen("particion.bin", "r+b");
    if (fent == NULL) {
        printf("ERROR: cannot open particion.bin\n");
        return 1;
    }
    fread(datosfich, SIZE_BLOQUE, MAX_BLOQUES_PARTICION, fent);

    /* split the 100 blocks read from the file into its parts */
    memcpy(&ext_superblock, &datosfich[0], SIZE_BLOQUE);
    memcpy(&ext_bytemaps,   &datosfich[1], SIZE_BLOQUE);
    memcpy(&ext_blq_inodos, &datosfich[2], SIZE_BLOQUE);
    memcpy(directorio, &datosfich[3], MAX_FICHEROS * sizeof(EXT_ENTRADA_DIR));
    memcpy(memdatos, &datosfich[PRIM_BLOQUE_DATOS],
           MAX_BLOQUES_DATOS * SIZE_BLOQUE);

    for (;;) {
        printf(">> ");
        fflush(stdout);
        if (fgets(comando, LONGITUD_COMANDO, stdin) == NULL)
            break;
        orden[0] = '\0';
        argumento1[0] = '\0';
        argumento2[0] = '\0';
        ncampos = sscanf(comando, "%99s %99s %99s",
                         orden, argumento1, argumento2);
        if (ncampos < 1)
            continue;

        if (strcmp(orden, "dir") == 0) {
            cmd_dir(directorio, &ext_blq_inodos);
        } else if (strcmp(orden, "imprimir") == 0 || strcmp(orden, "print") == 0) {
            if (ncampos >= 2)
                cmd_imprimir(directorio, &ext_blq_inodos, memdatos,
                             argumento1);
            else
                printf("Usage: imprimir <file>\n");
        } else if (strcmp(orden, "copy") == 0) {
            if (ncampos >= 3)
                cmd_copy(directorio, &ext_blq_inodos, &ext_bytemaps,
                         &ext_superblock, memdatos, argumento1, argumento2,
                         fent);
            else
                printf("Usage: copy <source> <destination>\n");
        } else if (strcmp(orden, "exit") == 0 || strcmp(orden, "salir") == 0) {
            fclose(fent);
            return 0;
        } else {
            printf("ERROR: the command does not exist\n");
        }
    }
    fclose(fent);
    return 0;
}

#endif
