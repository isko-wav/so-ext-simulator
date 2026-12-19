#include <stdio.h>
#include <string.h>
#include "headers.h"

#define LONGITUD_COMANDO 100

void save_partition(EXT_SIMPLE_SUPERBLOCK *ext_superblock,
                    EXT_BYTE_MAPS *ext_bytemaps,
                    EXT_BLQ_INODOS *inodos, EXT_ENTRADA_DIR *directorio,
                    EXT_DATOS *memdatos, FILE *fich)
{
    rewind(fich);
    fwrite(ext_superblock, SIZE_BLOQUE, 1, fich);
    fwrite(ext_bytemaps, SIZE_BLOQUE, 1, fich);
    fwrite(inodos, SIZE_BLOQUE, 1, fich);
    fwrite(directorio, sizeof(EXT_ENTRADA_DIR), MAX_FICHEROS, fich);
    fseek(fich, PRIM_BLOQUE_DATOS * SIZE_BLOQUE, SEEK_SET);
    fwrite(memdatos, SIZE_BLOQUE, MAX_BLOQUES_DATOS, fich);
    fflush(fich);
}

void cmd_dir(EXT_ENTRADA_DIR *directorio, EXT_BLQ_INODOS *inodos)
{
    int i, j;
    unsigned short ninodo;

    printf("%-16s %10s %6s  %s\n", "Name", "Size", "Inode", "Blocks");
    for (i = 1; i < MAX_FICHEROS; i++) {
        if (directorio[i].dir_inodo == NULL_INODO)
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

int find_file(EXT_ENTRADA_DIR *directorio, EXT_BLQ_INODOS *inodos,
              char *nombre)
{
    int i;
    (void)inodos;

    for (i = 0; i < MAX_FICHEROS; i++) {
        if (directorio[i].dir_inodo != NULL_INODO &&
            strcmp(directorio[i].dir_nfich, nombre) == 0)
            return i;
    }
    return -1;
}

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
        if (inodo->i_nbloque[i] == NULL_BLOQUE)
            break;
        memcpy(&texto[nbytes],
               memdatos[inodo->i_nbloque[i] - PRIM_BLOQUE_DATOS].dato,
               SIZE_BLOQUE);
        nbytes = nbytes + SIZE_BLOQUE;
    }
    if (inodo->size_fichero < (unsigned int)nbytes)
        texto[inodo->size_fichero] = '\0';
    else
        texto[nbytes] = '\0';
    puts(texto);
    return 0;
}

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
       the partition untouched. */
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

    inododestino->size_fichero = inodoorigen->size_fichero;
    ext_bytemaps->bmap_inodos[ninodo] = 1;
    ext_superblock->s_free_inodes_count--;

    for (i = 0; i < MAX_NUMS_BLOQUE_INODO; i++)
        inododestino->i_nbloque[i] = NULL_BLOQUE;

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

    strcpy(directorio[entdir].dir_nfich, nombredestino);
    directorio[entdir].dir_inodo = ninodo;

    save_partition(ext_superblock, ext_bytemaps, inodos, directorio,
                   memdatos, fich);
    return 0;
}

void init_partition(EXT_SIMPLE_SUPERBLOCK *s, EXT_BYTE_MAPS *b,
                    EXT_BLQ_INODOS *i, EXT_ENTRADA_DIR *d,
                    EXT_DATOS *m, FILE *f)
{
    EXT_DATOS datosfich[MAX_BLOQUES_PARTICION];

    rewind(f);
    fread(datosfich, SIZE_BLOQUE, MAX_BLOQUES_PARTICION, f);
    memcpy(s, &datosfich[0], SIZE_BLOQUE);
    memcpy(b, &datosfich[1], SIZE_BLOQUE);
    memcpy(i, &datosfich[2], SIZE_BLOQUE);
    memcpy(d, &datosfich[3], MAX_FICHEROS * sizeof(EXT_ENTRADA_DIR));
    memcpy(m, &datosfich[PRIM_BLOQUE_DATOS], MAX_BLOQUES_DATOS * SIZE_BLOQUE);
}

void cmd_info(EXT_SIMPLE_SUPERBLOCK *s)
{
    printf("Bloques particion = %u\n", s->s_blocks_count);
    printf("Bloques libres = %u\n", s->s_free_blocks_count);
    printf("Inodos particion = %u\n", s->s_inodes_count);
    printf("Inodos libres = %u\n", s->s_free_inodes_count);
    printf("Primer bloque de datos = %u\n", s->s_first_data_block);
    printf("Tamano de bloque = %u\n", s->s_block_size);
}

void cmd_bytemaps(EXT_BYTE_MAPS *b)
{
    int i;

    printf("Inodos :");
    for (i = 0; i < MAX_INODOS; i++)
        printf(" %u", b->bmap_inodos[i]);
    printf("\n");

    printf("Bloques [0-24] :");
    for (i = 0; i < 25 && i < MAX_BLOQUES_PARTICION; i++)
        printf(" %u", b->bmap_bloques[i]);
    printf("\n");
}

void cmd_rename(EXT_ENTRADA_DIR *d, char *old_name, char *new_name)
{
    int src, dst, i;

    src = -1;
    dst = -1;
    for (i = 0; i < MAX_FICHEROS; i++) {
        if (d[i].dir_inodo != NULL_INODO) {
            if (strcmp(d[i].dir_nfich, old_name) == 0)
                src = i;
            if (strcmp(d[i].dir_nfich, new_name) == 0)
                dst = i;
        }
    }

    if (src < 0) {
        printf("ERROR: the file %s does not exist\n", old_name);
        return;
    }
    if (dst >= 0) {
        printf("ERROR: the file %s already exists\n", new_name);
        return;
    }
    if (strlen(new_name) >= LEN_NFICH) {
        printf("ERROR: the name %s is too long\n", new_name);
        return;
    }

    strcpy(d[src].dir_nfich, new_name);
}

void cmd_remove(EXT_ENTRADA_DIR *d, EXT_BLQ_INODOS *i,
                EXT_BYTE_MAPS *b, EXT_SIMPLE_SUPERBLOCK *s, char *name)
{
    int entrada, j;
    unsigned short ninodo;
    EXT_SIMPLE_INODE *inodo;

    entrada = find_file(d, i, name);
    if (entrada < 0 || entrada == 0) {
        printf("ERROR: the file %s does not exist\n", name);
        return;
    }

    ninodo = d[entrada].dir_inodo;
    inodo = &i->blq_inodos[ninodo];

    for (j = 0; j < MAX_NUMS_BLOQUE_INODO; j++) {
        unsigned short nbloque = inodo->i_nbloque[j];
        if (nbloque != NULL_BLOQUE && nbloque < MAX_BLOQUES_PARTICION) {
            if (b->bmap_bloques[nbloque] != 0) {
                b->bmap_bloques[nbloque] = 0;
                s->s_free_blocks_count++;
            }
        }
        inodo->i_nbloque[j] = NULL_BLOQUE;
    }

    inodo->size_fichero = 0;
    if (ninodo < MAX_INODOS && b->bmap_inodos[ninodo] != 0) {
        b->bmap_inodos[ninodo] = 0;
        s->s_free_inodes_count++;
    }

    d[entrada].dir_inodo = NULL_INODO;
    d[entrada].dir_nfich[0] = '\0';
}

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
    FILE *fent;

    fent = fopen("particion.bin", "r+b");
    if (fent == NULL) {
        printf("ERROR: cannot open particion.bin\n");
        return 1;
    }

    init_partition(&ext_superblock, &ext_bytemaps, &ext_blq_inodos,
                   directorio, memdatos, fent);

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

        if (strcmp(orden, "info") == 0) {
            cmd_info(&ext_superblock);
        } else if (strcmp(orden, "bytemaps") == 0) {
            cmd_bytemaps(&ext_bytemaps);
        } else if (strcmp(orden, "dir") == 0) {
            cmd_dir(directorio, &ext_blq_inodos);
        } else if (strcmp(orden, "imprimir") == 0 || strcmp(orden, "print") == 0) {
            if (ncampos >= 2)
                cmd_imprimir(directorio, &ext_blq_inodos, memdatos, argumento1);
            else
                printf("Usage: imprimir <file>\n");
        } else if (strcmp(orden, "rename") == 0) {
            if (ncampos >= 3) {
                cmd_rename(directorio, argumento1, argumento2);
                save_partition(&ext_superblock, &ext_bytemaps, &ext_blq_inodos,
                               directorio, memdatos, fent);
            } else {
                printf("Usage: rename <old> <new>\n");
            }
        } else if (strcmp(orden, "remove") == 0) {
            if (ncampos >= 2) {
                cmd_remove(directorio, &ext_blq_inodos, &ext_bytemaps,
                           &ext_superblock, argumento1);
                save_partition(&ext_superblock, &ext_bytemaps, &ext_blq_inodos,
                               directorio, memdatos, fent);
            } else {
                printf("Usage: remove <file>\n");
            }
        } else if (strcmp(orden, "copy") == 0) {
            if (ncampos >= 3)
                cmd_copy(directorio, &ext_blq_inodos, &ext_bytemaps,
                         &ext_superblock, memdatos, argumento1, argumento2, fent);
            else
                printf("Usage: copy <source> <destination>\n");
        } else if (strcmp(orden, "exit") == 0 || strcmp(orden, "salir") == 0) {
            save_partition(&ext_superblock, &ext_bytemaps, &ext_blq_inodos,
                           directorio, memdatos, fent);
            break;
        } else {
            printf("ERROR: the command does not exist\n");
        }
    }

    fclose(fent);
    return 0;
}

