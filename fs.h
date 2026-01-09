#ifndef FS_H
#define FS_H

/*
 * File System Header (fs.h)
 * 
 * This header defines the interface for a FAT-based file system implementation.
 * The file system uses a virtual disk and supports basic file operations:
 * create, delete, open, close, read, write, seek, and truncate.
 */

#include <sys/types.h>
#include "disk.h"

/* ============================================================================
 * File System Management Functions
 * ============================================================================ */

/* Creates a new file system on the specified disk.
 * Initializes the super block, FAT, and root directory.
 * Returns 0 on success, -1 on error. */
int make_fs(char *disk_name);

/* Mounts an existing file system from the specified disk.
 * Loads the super block, FAT, and directory into memory.
 * Returns 0 on success, -1 on error. */
int mount_fs(char *disk_name);

/* Unmounts the current file system.
 * Writes all cached data to disk and frees memory.
 * Returns 0 on success, -1 on error. */
int umount_fs(char *disk_name);

/* ============================================================================
 * File System Functions
 * ============================================================================ */

/* Opens a file by name and returns a file descriptor.
 * Returns file descriptor (>= 0) on success, -1 on error. */
int fs_open(char *name);

/* Closes a file descriptor.
 * Returns 0 on success, -1 on error. */
int fs_close(int fildes);

/* Creates a new file with the specified name.
 * Returns 0 on success, -1 if file already exists or on error. */
int fs_create(char *name);

/* Deletes a file by name.
 * Frees all blocks allocated to the file.
 * Returns 0 on success, -1 if file doesn't exist or is open. */
int fs_delete(char *name);

/* Reads nbyte bytes from the file into buf.
 * Returns number of bytes read, -1 on error. */
int fs_read(int fildes, void *buf, size_t nbyte);

/* Writes nbyte bytes from buf to the file.
 * Returns number of bytes written, -1 on error. */
int fs_write(int fildes, void *buf, size_t nbyte);

/* Returns the current size of the file in bytes.
 * Returns file size (>= 0) on success, -1 on error. */
int fs_get_filesize(int fildes);

/* Sets the file offset for the next read/write operation.
 * Returns 0 on success, -1 on error. */
int fs_lseek(int fildes, off_t offset);

/* Truncates or extends the file to the specified length.
 * Returns 0 on success, -1 on error. */
int fs_truncate(int fildes, off_t length);

/* ============================================================================
 * File System Constants
 * ============================================================================ */

#define FS_MAGIC 0x12345678        /* Magic number to identify valid file system */
#define MAX_FILENAME_LEN 15        /* Maximum length of a filename (excluding null terminator) */
#define MAX_FILES 64               /* Maximum number of files in the root directory */
#define MAX_FDS 32                 /* Maximum number of open file descriptors */
#define DATA_BLOCKS 4096           /* Number of data blocks available for file storage */
#define FAT_ENTRIES DATA_BLOCKS    /* Number of entries in the File Allocation Table */
#define FAT_ENTRY_SIZE sizeof(int) /* Size of each FAT entry (4 bytes) */
#define FAT_BLOCKS ((FAT_ENTRIES * FAT_ENTRY_SIZE + BLOCK_SIZE - 1) / BLOCK_SIZE)  /* Number of blocks needed for FAT */

/* ============================================================================
 * Disk Block Layout
 * ============================================================================ */

#define SUPER_BLOCK 0              /* Block 0: Super block (file system metadata) */
#define FAT_START_BLOCK 1          /* Block 1: Start of File Allocation Table */
#define DIR_BLOCK (FAT_START_BLOCK + FAT_BLOCKS)  /* Root directory block */
#define DATA_START_BLOCK (DIR_BLOCK + 1)           /* Start of data blocks */

/* ============================================================================
 * FAT Entry Values
 * ============================================================================ */

#define FAT_FREE 0                 /* FAT entry is free (available for allocation) */
#define FAT_EOF -1                 /* FAT entry marks end of file chain */

/* ============================================================================
 * Helper Functions (for demo/debugging)
 * ============================================================================ */

/* Returns the number of free data blocks available.
 * Returns count (>= 0) on success, -1 on error. */
int fs_count_free_blocks(void);

/* Lists all file names in the root directory.
 * Fills the names array with up to max_files filenames.
 * Returns number of files found, -1 on error. */
int fs_list_files(char names[][MAX_FILENAME_LEN + 1], int max_files);

#endif /* FS_H */

