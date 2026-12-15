/*
 * simul_ext.c  -  Simplified ext file system simulator
 * ---------------------------------------------------------------
 * PERSON 1 SECTION (branch-p1):
 *   init_partition(), cmd_info(), cmd_bytemaps(), cmd_rename(), cmd_remove()
 * PERSON 2 SECTION (branch-p2): save_partition(), cmd_dir(), cmd_imprimir(), cmd_copy()
 *
 * Partition layout (512-byte blocks, 100 blocks):
 *   block 0 = superblock | block 1 = bytemaps | block 2 = inode list
 *   block 3 = directory  | blocks 4..99 = data
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "headers.h"

#define PARTITION_FILE "particion.bin"

/* ------------------------------------------------------------------
 * Helper (P1): index of the directory entry called `nombre`, or -1.
 * Entry 0 is the special "." entry and is never searched.
 * Names are case sensitive.
 * ------------------------------------------------------------------ */
static int find_entry(EXT_ENTRADA_DIR *dir, const char *nombre)
{
    for (int i = 1; i < MAX_FICHEROS; i++) {
        if (dir[i].dir_inodo != NULL_INODO &&
            strncmp(dir[i].dir_nfich, nombre, LEN_NFICH) == 0)
            return i;
    }
    return -1;
}

/* ==================================================================
 *                    PERSON 1  -  START
 * ================================================================== */

/*
 * init_partition: opens particion.bin, reads all 100 blocks in one go and
 * splits them into the in-memory structures.
 * Returns the open FILE* (r+b) or NULL on error (a message is printed).
 */
FILE *init_partition(EXT_SIMPLE_SUPERBLOCK *sb, EXT_BYTE_MAPS *maps,
                     EXT_BLQ_INODOS *inodes, EXT_ENTRADA_DIR *dir,
                     EXT_DATOS *memdatos)
{
    EXT_DATOS datosfich[MAX_BLOQUES_PARTICION];
    FILE *f = fopen(PARTITION_FILE, "r+b");
    if (f == NULL) {
        perror("ERROR: no se puede abrir " PARTITION_FILE);
        return NULL;
    }
    if (fread(datosfich, SIZE_BLOQUE, MAX_BLOQUES_PARTICION, f)
            != MAX_BLOQUES_PARTICION) {
        fprintf(stderr, "ERROR: " PARTITION_FILE " es demasiado pequeno "
                        "(se esperaban %d bloques)\n", MAX_BLOQUES_PARTICION);
        fclose(f);
        return NULL;
    }
    memcpy(sb,       &datosfich[0], SIZE_BLOQUE);
    memcpy(maps,     &datosfich[1], SIZE_BLOQUE);
    memcpy(inodes,   &datosfich[2], SIZE_BLOQUE);
    memcpy(dir,      &datosfich[3], SIZE_BLOQUE);
    memcpy(memdatos, &datosfich[PRIM_BLOQUE_DATOS],
           MAX_BLOQUES_DATOS * SIZE_BLOQUE);
    return f;
}

/* info: prints the superblock */
void cmd_info(EXT_SIMPLE_SUPERBLOCK *sb)
{
    printf("Bloque %u Bytes\n",             sb->s_block_size);
    printf("inodos particion = %u\n",       sb->s_inodes_count);
    printf("inodos libres = %u\n",          sb->s_free_inodes_count);
    printf("Bloques particion = %u\n",      sb->s_blocks_count);
    printf("Bloques libres = %u\n",         sb->s_free_blocks_count);
    printf("Primer bloque de datos = %u\n", sb->s_first_data_block);
}

/* bytemaps: whole inode bytemap + first 25 entries of the block bytemap */
void cmd_bytemaps(EXT_BYTE_MAPS *maps)
{
    printf("Inodos :");
    for (int i = 0; i < MAX_INODOS; i++)
        printf("%d ", maps->bmap_inodos[i]);
    printf("\nBloques [0-24] :");
    for (int i = 0; i < 25; i++)
        printf("%d ", maps->bmap_bloques[i]);
    printf("\n");
}

/*
 * rename: only changes the directory entry (inode and block list untouched).
 * Returns 0 on success, -1 on error (message printed).
 */
int cmd_rename(EXT_ENTRADA_DIR *dir, const char *old_name, const char *new_name)
{
    int idx = find_entry(dir, old_name);
    if (idx < 0) {
        printf("ERROR: Fichero %s no encontrado\n", old_name);
        return -1;
    }
    if (find_entry(dir, new_name) >= 0) {
        printf("ERROR: El fichero %s ya existe\n", new_name);
        return -1;
    }
    if (strlen(new_name) >= LEN_NFICH) {
        printf("ERROR: El nombre %s es demasiado largo (max %d caracteres)\n",
               new_name, LEN_NFICH - 1);
        return -1;
    }
    strncpy(dir[idx].dir_nfich, new_name, LEN_NFICH - 1);
    dir[idx].dir_nfich[LEN_NFICH - 1] = '\0';
    return 0;
}

/*
 * remove: frees inode + blocks in the bytemaps, zeroes the inode, sets its
 * block pointers to FFFFH, empties the directory entry and updates the
 * superblock counters. Block CONTENTS are not erased. Works for 1..7 blocks.
 * Returns 0 on success, -1 on error.
 */
int cmd_remove(EXT_ENTRADA_DIR *dir, EXT_BLQ_INODOS *inodes,
               EXT_BYTE_MAPS *maps, EXT_SIMPLE_SUPERBLOCK *sb,
               const char *nombre)
{
    int idx = find_entry(dir, nombre);
    if (idx < 0) {
        printf("ERROR: Fichero %s no encontrado\n", nombre);
        return -1;
    }
    unsigned short ino = dir[idx].dir_inodo;
    EXT_SIMPLE_INODE *inode = &inodes->blq_inodos[ino];

    for (int i = 0; i < MAX_NUMS_BLOQUE_INODO; i++) {
        unsigned short b = inode->i_nbloque[i];
        if (b != NULL_BLOQUE) {
            if (maps->bmap_bloques[b] == 1) {      /* avoid double counting */
                maps->bmap_bloques[b] = 0;
                sb->s_free_blocks_count++;
            }
            inode->i_nbloque[i] = NULL_BLOQUE;
        }
    }
    inode->size_fichero = 0;
    if (maps->bmap_inodos[ino] == 1) {
        maps->bmap_inodos[ino] = 0;
        sb->s_free_inodes_count++;
    }
    memset(dir[idx].dir_nfich, 0, LEN_NFICH);
    dir[idx].dir_inodo = NULL_INODO;
    return 0;
}

/* ==================================================================
 *                    PERSON 1  -  END
 * ================================================================== */

#ifdef TEST_P1
/* Temporary test harness - DELETE before the final merge */
#include <assert.h>
static void list(EXT_ENTRADA_DIR *d, EXT_BLQ_INODOS *in)
{
    for (int i = 1; i < MAX_FICHEROS; i++)
        if (d[i].dir_inodo != NULL_INODO) {
            EXT_SIMPLE_INODE *n = &in->blq_inodos[d[i].dir_inodo];
            printf("  %-17s size=%u inode=%u blocks:", d[i].dir_nfich,
                   n->size_fichero, d[i].dir_inodo);
            for (int k = 0; k < MAX_NUMS_BLOQUE_INODO; k++)
                if (n->i_nbloque[k] != NULL_BLOQUE) printf(" %u", n->i_nbloque[k]);
            printf("\n");
        }
}

int main(void)
{
    EXT_SIMPLE_SUPERBLOCK sb; EXT_BYTE_MAPS maps; EXT_BLQ_INODOS in;
    EXT_ENTRADA_DIR dir[MAX_FICHEROS]; EXT_DATOS mem[MAX_BLOQUES_DATOS];

    FILE *f = init_partition(&sb, &maps, &in, dir, mem);
    if (!f) return 1;
    printf("== info ==\n");      cmd_info(&sb);
    printf("== bytemaps ==\n");  cmd_bytemaps(&maps);
    printf("== files ==\n");     list(dir, &in);

    printf("== rename tests ==\n");
    assert(cmd_rename(dir, "NOEXISTE.txt", "X.txt") == -1);   /* missing source */
    assert(cmd_rename(dir, "BelloGal.txt", "CHISTE.txt") == -1); /* duplicate */
    assert(cmd_rename(dir, "BelloGal.txt", "belloGAL.txt") == 0); /* case */
    assert(find_entry(dir, "belloGAL.txt") > 0);
    assert(cmd_rename(dir, "belloGAL.txt", "BelloGal.txt") == 0);
    list(dir, &in);

    printf("== remove tests ==\n");
    assert(cmd_remove(dir, &in, &maps, &sb, "NOEXISTE.txt") == -1);
    unsigned fb = sb.s_free_blocks_count, fi = sb.s_free_inodes_count;
    /* remove every file; first print what each one has */
    for (int i = 1; i < MAX_FICHEROS; i++) {
        if (dir[i].dir_inodo == NULL_INODO) continue;
        char nm[LEN_NFICH]; strcpy(nm, dir[i].dir_nfich);
        unsigned short ino = dir[i].dir_inodo;
        int nb = 0; for (int k=0;k<MAX_NUMS_BLOQUE_INODO;k++) if (in.blq_inodos[ino].i_nbloque[k]!=NULL_BLOQUE) nb++;
        printf("removing %s (%d block(s))\n", nm, nb);
        assert(cmd_remove(dir, &in, &maps, &sb, nm) == 0);
        assert(in.blq_inodos[ino].size_fichero == 0);
        assert(maps.bmap_inodos[ino] == 0);
        assert(find_entry(dir, nm) == -1);
        assert(dir[i].dir_inodo == NULL_INODO && dir[i].dir_nfich[0] == 0);
        for (int k=0;k<MAX_NUMS_BLOQUE_INODO;k++) assert(in.blq_inodos[ino].i_nbloque[k]==NULL_BLOQUE);
        fb += nb; fi++;
        assert(sb.s_free_blocks_count == fb && sb.s_free_inodes_count == fi);
    }
    cmd_info(&sb); cmd_bytemaps(&maps);
    printf("ALL P1 TESTS PASSED\n");
    fclose(f);
    return 0;
}
#endif
