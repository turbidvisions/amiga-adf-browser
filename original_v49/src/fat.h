/*
 * fat.h : lecture du répertoire racine d'une clé FAT12/16/32 via Direct Access.
 */
#ifndef FAT_H
#define FAT_H

#include "common.h"

#define FAT_OK        0
#define FAT_ERR_IO   -1     /* lecture DA impossible */
#define FAT_ERR_NOFS -2     /* pas de volume FAT reconnu */

#define FAT_ATTR_DIR  0x10

/* Appelée pour chaque fichier/dossier du répertoire racine.
 * name : nom long (ou 8.3) converti en Latin-1, terminé par 0. */
typedef void (*fat_cb)(const char *name, uint32_t size, uint8_t attr);

/* Extended read-only callback includes the first FAT cluster of each entry.
 * This is a filesystem cluster number, not an absolute LBA. */
typedef void (*fat_meta_cb)(const char *name, uint32_t size,
                            uint8_t attr, uint32_t first_cluster);
int fat_scan_root(fat_cb cb);
int fat_scan_root_meta(fat_meta_cb cb);
/* Scan exactly one directory. 0 means root; otherwise a directory cluster.
 * Never follows child directories; callback includes their cluster numbers. */
int fat_scan_directory(uint32_t directory_cluster, fat_meta_cb cb);
/* Read-only FAT chain mapping. Requires file's verified first cluster and
 * sector index. Returns FAT_ERR_LIMIT for out-of-range chains. */
int fat_file_sector_lba(uint32_t first_cluster, uint32_t sector_index,
                        uint32_t *absolute_lba);
/* Read-only recursive traversal; callback receives root-relative path.
 * Bounded queue: returns FAT_ERR_LIMIT if too many folders/long paths. */
#define FAT_ERR_LIMIT -3
typedef void (*fat_tree_cb)(const char *relative_path, uint32_t size,
                            uint8_t attr, uint32_t first_cluster);
int fat_scan_tree(fat_tree_cb cb);

#endif
