/*
 * File System Implementation (fs.c)
 * 
 * This file implements a FAT-based file system on a virtual disk.
 * The file system uses a File Allocation Table (FAT) to track data blocks
 * and supports basic file operations: create, delete, open, close, read, write.
 * 
 * Disk Layout:
 *   Block 0: Super block (file system metadata)
 *   Blocks 1-N: File Allocation Table (FAT)
 *   Block N+1: Root directory
 *   Blocks N+2+: Data blocks (file contents)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "fs.h"

/* ============================================================================
 * Data Structures
 * ============================================================================ */

/* Super block: Contains file system metadata stored in block 0 */
typedef struct {
    uint32_t magic;        /* Magic number to identify valid file system */
    uint32_t fat_start;    /* Starting block number of FAT */
    uint32_t dir_start;    /* Starting block number of root directory */
    uint32_t data_start;   /* Starting block number of data region */
    uint32_t data_blocks;  /* Number of data blocks available */
    uint32_t fat_blocks;   /* Number of blocks used by FAT */
    char padding[BLOCK_SIZE - 6 * sizeof(uint32_t)];  /* Padding to fill block */
} super_block_t;

/* Directory entry: Represents one file in the root directory */
typedef struct {
    char name[MAX_FILENAME_LEN + 1];  /* File name (null-terminated) */
    uint32_t size;                    /* File size in bytes */
    uint32_t first_block;             /* First data block number (FAT chain head) */
    char padding[BLOCK_SIZE - (MAX_FILENAME_LEN + 1) - 2 * sizeof(uint32_t)];  /* Padding */
} dir_entry_t;

/* Root directory: Contains up to MAX_FILES directory entries */
typedef struct {
    dir_entry_t entries[MAX_FILES];  /* Array of directory entries */
} directory_t;

/* File descriptor: In-memory structure for an open file */
typedef struct {
    int in_use;      /* 1 if descriptor is in use, 0 otherwise */
    int file_idx;    /* Index into directory entries array */
    off_t offset;    /* Current read/write position in the file */
} fd_t;

/* ============================================================================
 * Global Variables
 * ============================================================================ */

static int mounted = 0;           /* 1 if file system is mounted, 0 otherwise */
static super_block_t sb;         /* Super block (loaded into memory) */
static int *fat = NULL;          /* File Allocation Table (loaded into memory) */
static directory_t dir;          /* Root directory (loaded into memory) */
static fd_t fds[MAX_FDS];        /* Array of file descriptors */

/* ============================================================================
 * Helper Function Declarations
 * ============================================================================ */

static int read_sb(void);                    /* Read super block from disk */
static int write_sb(void);                   /* Write super block to disk */
static int read_fat(void);                   /* Read FAT from disk into memory */
static int write_fat(void);                  /* Write FAT from memory to disk */
static int read_dir(void);                   /* Read root directory from disk */
static int write_dir(void);                  /* Write root directory to disk */
static int find_file(const char *name);      /* Find file index by name */
static int get_free_fd(void);                /* Get an available file descriptor */
static int alloc_block(void);                /* Allocate a free data block */
static void free_chain(int first);           /* Free a chain of blocks */
static int get_block(int first, int offset); /* Get block number at offset in chain */
static int file_open(int idx);               /* Check if file is currently open */
static int add_blocks(int idx, int needed);  /* Add blocks to extend a file */

/* ============================================================================
 * Initialization Functions
 * ============================================================================ */

/* Initialize all file system structures with default values.
 * Sets up super block, FAT, directory, and file descriptors. */
static void init_structures(void)
{
    int i;
    
    sb.magic = FS_MAGIC;
    sb.fat_start = FAT_START_BLOCK;
    sb.dir_start = DIR_BLOCK;
    sb.data_start = DATA_START_BLOCK;
    sb.data_blocks = DATA_BLOCKS;
    sb.fat_blocks = FAT_BLOCKS;
    
    if (fat == NULL) {
        fat = malloc(FAT_ENTRIES * sizeof(int));
        if (fat == NULL) {
            fprintf(stderr, "malloc failed\n");
            exit(1);
        }
    }
    for (i = 0; i < FAT_ENTRIES; i++) {
        fat[i] = FAT_FREE;
    }
    
    memset(&dir, 0, sizeof(directory_t));
    for (i = 0; i < MAX_FILES; i++) {
        dir.entries[i].name[0] = '\0';
        dir.entries[i].size = 0;
        dir.entries[i].first_block = FAT_EOF;
    }
    
    for (i = 0; i < MAX_FDS; i++) {
        fds[i].in_use = 0;
        fds[i].file_idx = -1;
        fds[i].offset = 0;
    }
}

/* Read the super block from disk block 0.
 * Verifies the magic number to ensure valid file system.
 * Returns 0 on success, -1 on error. */
static int read_sb(void)
{
    if (block_read(SUPER_BLOCK, (char *)&sb) < 0) {
        return -1;
    }
    
    if (sb.magic != FS_MAGIC) {
        return -1;
    }
    
    return 0;
}

/* Write the super block to disk block 0.
 * Returns 0 on success, -1 on error. */
static int write_sb(void)
{
    return block_write(SUPER_BLOCK, (char *)&sb);
}

/* Read the File Allocation Table from disk into memory.
 * Allocates memory for FAT if not already allocated.
 * Returns 0 on success, -1 on error. */
static int read_fat(void)
{
    int i;
    char buf[BLOCK_SIZE];
    
    if (fat == NULL) {
        fat = malloc(FAT_ENTRIES * sizeof(int));
        if (fat == NULL) {
            return -1;
        }
    }
    
    for (i = 0; i < (int)FAT_BLOCKS; i++) {
        if (block_read(FAT_START_BLOCK + i, buf) < 0) {
            return -1;
        }
        memcpy(&fat[i * (BLOCK_SIZE / FAT_ENTRY_SIZE)], buf, BLOCK_SIZE);
    }
    
    return 0;
}

/* Write the File Allocation Table from memory to disk.
 * Returns 0 on success, -1 on error. */
static int write_fat(void)
{
    int i;
    char buf[BLOCK_SIZE];
    
    if (fat == NULL) {
        return -1;
    }
    
    for (i = 0; i < (int)FAT_BLOCKS; i++) {
        memcpy(buf, &fat[i * (BLOCK_SIZE / FAT_ENTRY_SIZE)], BLOCK_SIZE);
        if (block_write(FAT_START_BLOCK + i, buf) < 0) {
            return -1;
        }
    }
    
    return 0;
}

/* Read the root directory from disk into memory.
 * Returns 0 on success, -1 on error. */
static int read_dir(void)
{
    return block_read(DIR_BLOCK, (char *)&dir);
}

/* Write the root directory from memory to disk.
 * Returns 0 on success, -1 on error. */
static int write_dir(void)
{
    return block_write(DIR_BLOCK, (char *)&dir);
}

/* Find a file by name in the root directory.
 * Returns the directory entry index on success, -1 if not found. */
static int find_file(const char *name)
{
    int i;
    
    if (name == NULL || strlen(name) == 0 || strlen(name) > MAX_FILENAME_LEN) {
        return -1;
    }
    
    for (i = 0; i < MAX_FILES; i++) {
        if (dir.entries[i].name[0] != '\0' && strcmp(dir.entries[i].name, name) == 0) {
            return i;
        }
    }
    
    return -1;
}

/* Get an available file descriptor slot.
 * Returns the file descriptor index on success, -1 if all are in use. */
static int get_free_fd(void)
{
    int i;
    
    for (i = 0; i < MAX_FDS; i++) {
        if (!fds[i].in_use) {
            return i;
        }
    }
    
    return -1;
}

/* Find an empty slot in the root directory.
 * Returns the directory entry index on success, -1 if directory is full. */
static int find_free_dir_entry(void)
{
    int i;
    
    for (i = 0; i < MAX_FILES; i++) {
        if (dir.entries[i].name[0] == '\0') {
            return i;
        }
    }
    
    return -1;
}

/* Allocate a free data block from the FAT.
 * Marks the block as allocated (sets to FAT_EOF initially).
 * Returns the block number on success, -1 if no blocks available. */
static int alloc_block(void)
{
    int i;
    
    for (i = 0; i < FAT_ENTRIES; i++) {
        if (fat[i] == FAT_FREE) {
            fat[i] = FAT_EOF;
            return i;
        }
    }
    
    return -1;
}

/* Free a chain of blocks starting from 'first'.
 * Traverses the FAT chain and marks all blocks as free.
 * Does nothing if first is invalid. */
static void free_chain(int first)
{
    int curr, next;
    
    if (first < 0 || first >= FAT_ENTRIES) {
        return;
    }
    
    curr = first;
    while (curr != FAT_EOF && curr != FAT_FREE) {
        next = fat[curr];
        fat[curr] = FAT_FREE;
        curr = next;
    }
}

/* Get the block number at a given offset in a file's block chain.
 * Traverses the FAT chain starting from 'first' for 'offset' steps.
 * Returns the block number on success, -1 on error. */
static int get_block(int first, int offset)
{
    int curr = first;
    int i;
    
    if (first < 0 || first >= FAT_ENTRIES) {
        return -1;
    }
    
    if (offset == 0) {
        return curr;
    }
    
    for (i = 0; i < offset; i++) {
        if (curr == FAT_EOF || curr == FAT_FREE) {
            return -1;
        }
        if (curr < 0 || curr >= FAT_ENTRIES) {
            return -1;
        }
        curr = fat[curr];
    }
    
    return curr;
}

/* Check if a file (by directory index) is currently open.
 * Returns 1 if file is open, 0 otherwise. */
static int file_open(int idx)
{
    int i;
    
    for (i = 0; i < MAX_FDS; i++) {
        if (fds[i].in_use && fds[i].file_idx == idx) {
            return 1;
        }
    }
    
    return 0;
}

/* Add blocks to extend a file.
 * Allocates 'needed' new blocks and links them to the file's block chain.
 * Returns 0 on success, -1 on error. */
static int add_blocks(int idx, int needed)
{
    int i, new;
    uint32_t last;
    
    if (idx < 0 || idx >= MAX_FILES) {
        return -1;
    }
    
    last = dir.entries[idx].first_block;
    
    if (last == (uint32_t)FAT_EOF) {
        if (needed <= 0) {
            return 0;
        }
        new = alloc_block();
        if (new < 0) {
            return -1;
        }
        dir.entries[idx].first_block = new;
        last = new;
        needed--;
    } else {
        while (fat[last] != FAT_EOF) {
            last = fat[last];
        }
    }
    
    for (i = 0; i < needed; i++) {
        new = alloc_block();
        if (new < 0) {
            return -1;
        }
        fat[last] = new;
        last = new;
    }
    
    return 0;
}

/* ============================================================================
 * Public API: File System Management
 * ============================================================================ */

/* Creates a new file system on the specified disk.
 * Initializes the super block, FAT, and root directory with default values.
 * Writes all structures to disk and closes the disk.
 * 
 * Parameters:
 *   disk_name - Name of the disk file to create
 * 
 * Returns:
 *   0 on success, -1 on error */
int make_fs(char *disk_name)
{
    if (disk_name == NULL) {
        return -1;
    }
    
    if (make_disk(disk_name) < 0) {
        return -1;
    }
    
    if (open_disk(disk_name) < 0) {
        return -1;
    }
    
    init_structures();
    
    if (write_sb() < 0) {
        close_disk();
        return -1;
    }
    
    if (write_fat() < 0) {
        close_disk();
        return -1;
    }
    
    if (write_dir() < 0) {
        close_disk();
        return -1;
    }
    
    if (close_disk() < 0) {
        return -1;
    }
    
    return 0;
}

/* Mounts an existing file system from the specified disk.
 * Opens the disk, reads the super block, FAT, and root directory into memory.
 * Initializes all file descriptors as unused.
 * 
 * Parameters:
 *   disk_name - Name of the disk file to mount
 * 
 * Returns:
 *   0 on success, -1 on error */
int mount_fs(char *disk_name)
{
    int i;
    
    if (disk_name == NULL) {
        return -1;
    }
    
    if (mounted) {
        return -1;
    }
    
    if (open_disk(disk_name) < 0) {
        return -1;
    }
    
    if (read_sb() < 0) {
        close_disk();
        return -1;
    }
    
    if (read_fat() < 0) {
        close_disk();
        return -1;
    }
    
    if (read_dir() < 0) {
        close_disk();
        return -1;
    }
    
    for (i = 0; i < MAX_FDS; i++) {
        fds[i].in_use = 0;
        fds[i].file_idx = -1;
        fds[i].offset = 0;
    }
    
    mounted = 1;
    return 0;
}

/* Unmounts the current file system.
 * Closes all open file descriptors, writes all cached data (super block,
 * FAT, directory) to disk, frees memory, and closes the disk.
 * 
 * Parameters:
 *   disk_name - Unused (kept for interface compatibility)
 * 
 * Returns:
 *   0 on success, -1 on error */
int umount_fs(char *disk_name)
{
    int i;
    
    (void)disk_name;
    
    if (!mounted) {
        return -1;
    }
    
    for (i = 0; i < MAX_FDS; i++) {
        if (fds[i].in_use) {
            fds[i].in_use = 0;
            fds[i].file_idx = -1;
            fds[i].offset = 0;
        }
    }
    
    if (write_sb() < 0) {
        close_disk();
        return -1;
    }
    
    if (write_fat() < 0) {
        close_disk();
        return -1;
    }
    
    if (write_dir() < 0) {
        close_disk();
        return -1;
    }
    
    if (close_disk() < 0) {
        return -1;
    }
    
    mounted = 0;
    return 0;
}

/* ============================================================================
 * Public API: File Operations
 * ============================================================================ */

/* Opens a file by name and returns a file descriptor.
 * The file must exist and not already be open.
 * File offset is set to 0 (beginning of file).
 * 
 * Parameters:
 *   name - Name of the file to open
 * 
 * Returns:
 *   File descriptor (>= 0) on success, -1 on error */
int fs_open(char *name)
{
    int fd, idx;
    
    if (!mounted) {
        return -1;
    }
    
    if (name == NULL) {
        return -1;
    }
    
    idx = find_file(name);
    if (idx < 0) {
        return -1;
    }
    
    fd = get_free_fd();
    if (fd < 0) {
        return -1;
    }
    
    fds[fd].in_use = 1;
    fds[fd].file_idx = idx;
    fds[fd].offset = 0;
    
    return fd;
}

/* Closes a file descriptor.
 * Marks the descriptor as unused and clears its state.
 * 
 * Parameters:
 *   fildes - File descriptor to close
 * 
 * Returns:
 *   0 on success, -1 on error */
int fs_close(int fildes)
{
    if (!mounted) {
        return -1;
    }
    
    if (fildes < 0 || fildes >= MAX_FDS) {
        return -1;
    }
    
    if (!fds[fildes].in_use) {
        return -1;
    }
    
    fds[fildes].in_use = 0;
    fds[fildes].file_idx = -1;
    fds[fildes].offset = 0;
    
    return 0;
}

/* Creates a new file with the specified name.
 * The file must not already exist, and the directory must have space.
 * Initializes the file with size 0 and no data blocks.
 * 
 * Parameters:
 *   name - Name of the file to create
 * 
 * Returns:
 *   0 on success, -1 if file exists or on error */
int fs_create(char *name)
{
    int idx;
    
    if (!mounted) {
        return -1;
    }
    
    if (name == NULL || strlen(name) == 0 || strlen(name) > MAX_FILENAME_LEN) {
        return -1;
    }
    
    if (find_file(name) >= 0) {
        return -1;
    }
    
    idx = find_free_dir_entry();
    if (idx < 0) {
        return -1;
    }
    
    strcpy(dir.entries[idx].name, name);
    dir.entries[idx].size = 0;
    dir.entries[idx].first_block = FAT_EOF;
    
    return 0;
}

/* Deletes a file by name.
 * The file must exist and not be currently open.
 * Frees all data blocks allocated to the file and removes the directory entry.
 * 
 * Parameters:
 *   name - Name of the file to delete
 * 
 * Returns:
 *   0 on success, -1 if file doesn't exist, is open, or on error */
int fs_delete(char *name)
{
    int idx;
    
    if (!mounted) {
        return -1;
    }
    
    if (name == NULL) {
        return -1;
    }
    
    idx = find_file(name);
    if (idx < 0) {
        return -1;
    }
    
    if (file_open(idx)) {
        return -1;
    }
    
    if (dir.entries[idx].first_block != (uint32_t)FAT_EOF) {
        free_chain(dir.entries[idx].first_block);
    }
    
    dir.entries[idx].name[0] = '\0';
    dir.entries[idx].size = 0;
    dir.entries[idx].first_block = FAT_EOF;
    
    return 0;
}

/* Reads nbyte bytes from the file at the current offset into buf.
 * Stops reading if end of file is reached.
 * Updates the file offset after reading.
 * 
 * Parameters:
 *   fildes - File descriptor
 *   buf - Buffer to store read data
 *   nbyte - Number of bytes to read
 * 
 * Returns:
 *   Number of bytes read on success, -1 on error */
int fs_read(int fildes, void *buf, size_t nbyte)
{
    int idx, blk, off, read, n;
    int avail, left;
    char blk_buf[BLOCK_SIZE];
    char *out = (char *)buf;
    
    if (!mounted) {
        return -1;
    }
    
    if (fildes < 0 || fildes >= MAX_FDS || !fds[fildes].in_use) {
        return -1;
    }
    
    if (nbyte == 0) {
        return 0;
    }
    
    idx = fds[fildes].file_idx;
    if (idx < 0 || idx >= MAX_FILES) {
        return -1;
    }
    
    read = 0;
    left = nbyte;
    
    while (left > 0 && fds[fildes].offset < dir.entries[idx].size) {
        blk = fds[fildes].offset / BLOCK_SIZE;
        off = fds[fildes].offset % BLOCK_SIZE;
        
        if (dir.entries[idx].first_block == (uint32_t)FAT_EOF) {
            break;
        }
        
        blk = get_block(dir.entries[idx].first_block, blk);
        if (blk < 0) {
            break;
        }
        
        if (block_read(DATA_START_BLOCK + blk, blk_buf) < 0) {
            return -1;
        }
        
        avail = BLOCK_SIZE - off;
        if (fds[fildes].offset + avail > dir.entries[idx].size) {
            avail = dir.entries[idx].size - fds[fildes].offset;
        }
        
        n = (left < avail) ? left : avail;
        memcpy(out + read, blk_buf + off, n);
        
        read += n;
        left -= n;
        fds[fildes].offset += n;
    }
    
    return read;
}

/* Writes nbyte bytes from buf to the file at the current offset.
 * Automatically extends the file if writing beyond the current end.
 * Updates the file size if writing past the current end.
 * 
 * Parameters:
 *   fildes - File descriptor
 *   buf - Buffer containing data to write
 *   nbyte - Number of bytes to write
 * 
 * Returns:
 *   Number of bytes written on success, -1 on error */
int fs_write(int fildes, void *buf, size_t nbyte)
{
    int idx, blk, off, written, n;
    int avail, left, needed, cur_blocks;
    char blk_buf[BLOCK_SIZE];
    char *in = (char *)buf;
    
    if (!mounted) {
        return -1;
    }
    
    if (fildes < 0 || fildes >= MAX_FDS || !fds[fildes].in_use) {
        return -1;
    }
    
    if (nbyte == 0) {
        return 0;
    }
    
    idx = fds[fildes].file_idx;
    if (idx < 0 || idx >= MAX_FILES) {
        return -1;
    }
    
    written = 0;
    left = nbyte;
    
    while (left > 0) {
        blk = fds[fildes].offset / BLOCK_SIZE;
        off = fds[fildes].offset % BLOCK_SIZE;
        
        if (dir.entries[idx].first_block == (uint32_t)FAT_EOF) {
            if (add_blocks(idx, 1) < 0) {
                break;
            }
        }
        
        cur_blocks = (dir.entries[idx].size + BLOCK_SIZE - 1) / BLOCK_SIZE;
        if (dir.entries[idx].size == 0) {
            cur_blocks = 0;
        }
        
        if (blk >= cur_blocks) {
            needed = blk - cur_blocks + 1;
            if (needed > 0) {
                if (add_blocks(idx, needed) < 0) {
                    break;
                }
            }
        }
        
        blk = get_block(dir.entries[idx].first_block, blk);
        if (blk < 0) {
            break;
        }
        
        if (block_read(DATA_START_BLOCK + blk, blk_buf) < 0) {
            return -1;
        }
        
        avail = BLOCK_SIZE - off;
        n = (left < avail) ? left : avail;
        
        memcpy(blk_buf + off, in + written, n);
        
        if (block_write(DATA_START_BLOCK + blk, blk_buf) < 0) {
            return -1;
        }
        
        written += n;
        left -= n;
        fds[fildes].offset += n;
        
        if (fds[fildes].offset > dir.entries[idx].size) {
            dir.entries[idx].size = fds[fildes].offset;
        }
        
        if (dir.entries[idx].size >= DATA_BLOCKS * BLOCK_SIZE) {
            break;
        }
        
        if (n == 0) {
            break;
        }
        
        if (written == 0 && left > 0) {
            break;
        }
    }
    
    return written;
}

/* Returns the current size of the file in bytes.
 * 
 * Parameters:
 *   fildes - File descriptor
 * 
 * Returns:
 *   File size in bytes (>= 0) on success, -1 on error */
int fs_get_filesize(int fildes)
{
    int idx;
    
    if (!mounted) {
        return -1;
    }
    
    if (fildes < 0 || fildes >= MAX_FDS || !fds[fildes].in_use) {
        return -1;
    }
    
    idx = fds[fildes].file_idx;
    if (idx < 0 || idx >= MAX_FILES) {
        return -1;
    }
    
    return dir.entries[idx].size;
}

/* Sets the file offset for the next read/write operation.
 * The offset can be set to any value from 0 to the file size.
 * 
 * Parameters:
 *   fildes - File descriptor
 *   offset - New file offset
 * 
 * Returns:
 *   0 on success, -1 on error */
int fs_lseek(int fildes, off_t offset)
{
    int idx;
    
    if (!mounted) {
        return -1;
    }
    
    if (fildes < 0 || fildes >= MAX_FDS || !fds[fildes].in_use) {
        return -1;
    }
    
    if (offset < 0) {
        return -1;
    }
    
    idx = fds[fildes].file_idx;
    if (idx < 0 || idx >= MAX_FILES) {
        return -1;
    }
    
    if (offset > dir.entries[idx].size) {
        return -1;
    }
    
    fds[fildes].offset = offset;
    
    return 0;
}

/* Truncates or extends the file to the specified length.
 * If length is less than current size, removes blocks beyond the new size.
 * If length equals current size, does nothing.
 * Cannot extend files (length must be <= current size).
 * 
 * Parameters:
 *   fildes - File descriptor
 *   length - New file length (must be <= current size)
 * 
 * Returns:
 *   0 on success, -1 on error */
int fs_truncate(int fildes, off_t length)
{
    int idx, cur_blocks, new_blocks, keep, next;
    
    if (!mounted) {
        return -1;
    }
    
    if (fildes < 0 || fildes >= MAX_FDS || !fds[fildes].in_use) {
        return -1;
    }
    
    idx = fds[fildes].file_idx;
    if (idx < 0 || idx >= MAX_FILES) {
        return -1;
    }
    
    if (length > dir.entries[idx].size) {
        return -1;
    }
    
    if (length == dir.entries[idx].size) {
        return 0;
    }
    
    if (length == 0) {
        if (dir.entries[idx].first_block != (uint32_t)FAT_EOF) {
            free_chain(dir.entries[idx].first_block);
            dir.entries[idx].first_block = FAT_EOF;
        }
        dir.entries[idx].size = 0;
        if (fds[fildes].offset > 0) {
            fds[fildes].offset = 0;
        }
        return 0;
    }
    
    cur_blocks = (dir.entries[idx].size + BLOCK_SIZE - 1) / BLOCK_SIZE;
    new_blocks = (length + BLOCK_SIZE - 1) / BLOCK_SIZE;
    
    if (new_blocks < cur_blocks) {
        keep = get_block(dir.entries[idx].first_block, new_blocks - 1);
        if (keep >= 0) {
            next = fat[keep];
            if (next != FAT_EOF) {
                free_chain(next);
                fat[keep] = FAT_EOF;
            }
        }
    }
    
    dir.entries[idx].size = length;
    if (fds[fildes].offset > length) {
        fds[fildes].offset = length;
    }
    
    return 0;
}

/* ============================================================================
 * Helper Functions (for demo/debugging)
 * ============================================================================ */

/* Returns the number of free data blocks available in the file system.
 * 
 * Returns:
 *   Number of free blocks (>= 0) on success, -1 on error */
int fs_count_free_blocks(void)
{
    int i, count = 0;
    
    if (!mounted) {
        return -1;
    }
    
    for (i = 0; i < FAT_ENTRIES; i++) {
        if (fat[i] == FAT_FREE) {
            count++;
        }
    }
    
    return count;
}

/* Lists all file names in the root directory.
 * Fills the provided names array with up to max_files filenames.
 * 
 * Parameters:
 *   names - Array to store file names (must be at least max_files entries)
 *   max_files - Maximum number of file names to return
 * 
 * Returns:
 *   Number of files found (>= 0) on success, -1 on error */
int fs_list_files(char names[][MAX_FILENAME_LEN + 1], int max_files)
{
    int i, count = 0;
    
    if (!mounted) {
        return -1;
    }
    
    if (names == NULL || max_files <= 0) {
        return -1;
    }
    
    for (i = 0; i < MAX_FILES && count < max_files; i++) {
        if (dir.entries[i].name[0] != '\0') {
            strcpy(names[count], dir.entries[i].name);
            count++;
        }
    }
    
    return count;
}

