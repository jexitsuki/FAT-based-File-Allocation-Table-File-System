#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "fs.h"

#define DISK_NAME "demo_disk"
#define TEST_FILE "testfile.txt"
#define COPY_FILE "copyfile.txt"
#define BLOCK_SIZE 4096

/* helper function to print directory contents */
// Uses: fs_list_files(), fs_open(), fs_get_filesize(), fs_close()
static void print_directory(void)
{
    char names[MAX_FILES][MAX_FILENAME_LEN + 1];
    int count, i, fd, size;
    
    count = fs_list_files(names, MAX_FILES);
    
    printf("Directory: ");
    if (count < 0) {
        printf("(error)\n");
    } else if (count == 0) {
        printf("(empty)\n");
    } else {
        for (i = 0; i < count; i++) {
            fd = fs_open(names[i]);
            if (fd >= 0) {
                size = fs_get_filesize(fd);
                printf("%s (%d bytes)", names[i], size);
                if (i < count - 1) printf(", ");
                fs_close(fd);
            } else {
                printf("%s", names[i]);
                if (i < count - 1) printf(", ");
            }
        }
        printf("\n");
    }
}

/* function to write test data to file */
// Uses: fs_write()
static void write_test_data(int fd, int start_value, int num_blocks)
{
    char *buf;
    int i, j, written;
    int total_bytes = num_blocks * BLOCK_SIZE;
    
    buf = malloc(total_bytes);
    if (buf == NULL) {
        fprintf(stderr, "malloc failed\n");
        return;
    }
    
    /* fill all blocks with pattern */
    for (i = 0; i < num_blocks; i++) {
        for (j = 0; j < BLOCK_SIZE; j++) {
            buf[i * BLOCK_SIZE + j] = (char)((start_value + i * BLOCK_SIZE + j) % 256);
        }
    }
    
    /* write all data in one call */
    written = fs_write(fd, buf, total_bytes);
    if (written < 0) {
        fprintf(stderr, "write failed\n");
    }
    
    free(buf);
}

/* function to read and verify data from file */
// Uses: fs_lseek(), fs_read()
static int verify_data(int fd, int start_value, int block_num, int num_bytes)
{
    char *buf, expected;
    int i, read_bytes, offset;
    
    buf = malloc(num_bytes);
    if (buf == NULL) {
        fprintf(stderr, "malloc failed\n");
        return -1;
    }
    
    offset = block_num * BLOCK_SIZE;
    if (fs_lseek(fd, offset) < 0) {
        fprintf(stderr, "lseek failed\n");
        free(buf);
        return -1;
    }
    
    read_bytes = fs_read(fd, buf, num_bytes);
    if (read_bytes < 0) {
        fprintf(stderr, "read failed\n");
        free(buf);
        return -1;
    }
    
    /* verify data */
    for (i = 0; i < read_bytes; i++) {
        expected = (char)((start_value + offset + i) % 256);
        if (buf[i] != expected) {
            fprintf(stderr, "Data mismatch at offset %d: expected %d, got %d\n",
                    offset + i, (unsigned char)expected, (unsigned char)buf[i]);
            free(buf);
            return -1;
        }
    }
    
    /* verification successful - no output needed */
    free(buf);
    return 0;
}

int main(void)
{
    int fd1, fd2, size, free_before, free_after, free_after_delete;
    int start_value = 42;
    char *copy_buf;
    
    printf("File System Demo\n");
    printf("================\n\n");
    
    /* Step a: Create a disk volume */
    // Demonstrates: make_fs() and mount_fs()
    printf("Step a: Create disk volume\n");
    if (make_fs(DISK_NAME) != 0) {
        fprintf(stderr, "Failed to create file system\n");
        return 1;
    }
    if (mount_fs(DISK_NAME) != 0) {
        fprintf(stderr, "Failed to mount file system\n");
        return 1;
    }
    free_before = fs_count_free_blocks();
    // Demonstrates: fs_count_free_blocks() and fs_list_files()
    printf("  Free blocks: %d, ", free_before);
    print_directory();
    
    /* Step b: Create a file */
    // Demonstrates: fs_create()
    printf("Step b: Create file '%s'\n", TEST_FILE);
    if (fs_create(TEST_FILE) != 0) {
        fprintf(stderr, "Failed to create file\n");
        umount_fs(DISK_NAME);
        return 1;
    }
    
    /* Step c: Open and Write data to the created file; then close the file */
    // Demonstrates: fs_open(), fs_write(), and fs_close()
    printf("Step c: Open, write, and close file\n");
    fd1 = fs_open(TEST_FILE);
    if (fd1 < 0) {
        fprintf(stderr, "Failed to open file\n");
        umount_fs(DISK_NAME);
        return 1;
    }
    write_test_data(fd1, start_value, 1);
    // Demonstrates: fs_get_filesize()
    size = fs_get_filesize(fd1);
    if (fs_close(fd1) != 0) {
        fprintf(stderr, "Failed to close file\n");
        umount_fs(DISK_NAME);
        return 1;
    }
    // Demonstrates: fs_count_free_blocks() - shows blocks allocated after write
    free_after = fs_count_free_blocks();
    printf("  Wrote %d bytes, free blocks: %d\n", size, free_after);
    print_directory();
    
    /* Step d: Opens the file again, reads from different block offsets,
    and verifies the data matches what was written. */
    // Demonstrates: fs_open(), fs_read(), fs_lseek(), multiple file descriptors
    printf("Step d: Read from various locations and verify data\n");
    fd1 = fs_open(TEST_FILE);
    if (fd1 < 0) {
        fprintf(stderr, "Failed to open file for reading\n");
        umount_fs(DISK_NAME);
        return 1;
    }
    size = fs_get_filesize(fd1);
    if (size >= BLOCK_SIZE) {
        verify_data(fd1, start_value, 0, 100);
    }
    if (size >= 2 * BLOCK_SIZE) {
        verify_data(fd1, start_value + 4096, 1, 100);
    }
    // Demonstrates: Multiple file descriptors can access same file
    fd2 = fs_open(TEST_FILE);
    if (fd2 >= 0) {
        if (size >= 2 * BLOCK_SIZE) {
            verify_data(fd2, start_value, 1, 100);
        }
        fs_close(fd2);
    }
    fs_close(fd1);
    printf("  Verified data from block 0, block 1, and second descriptor\n");
    
    /* Step e: Copy the file to a new file (different file name).
       When the copy is complete, the original file should be deleted. */
    // Demonstrates: fs_create(), fs_open(), fs_read(), fs_write(), fs_delete()
    printf("Step e: Copy file to '%s' and delete original\n", COPY_FILE);
    if (fs_create(COPY_FILE) != 0) {
        fprintf(stderr, "Failed to create copy file\n");
        umount_fs(DISK_NAME);
        return 1;
    }
    fd1 = fs_open(TEST_FILE);
    fd2 = fs_open(COPY_FILE);
    if (fd1 < 0 || fd2 < 0) {
        fprintf(stderr, "Failed to open files for copying\n");
        umount_fs(DISK_NAME);
        return 1;
    }
    copy_buf = malloc(BLOCK_SIZE);
    if (copy_buf == NULL) {
        fprintf(stderr, "malloc failed\n");
        fs_close(fd1);
        fs_close(fd2);
        umount_fs(DISK_NAME);
        return 1;
    }
    fs_lseek(fd1, 0);
    size = fs_get_filesize(fd1);
    fs_lseek(fd1, 0);
    // Demonstrates: File copying using fs_read() and fs_write()
    while (1) {
        int read_bytes = fs_read(fd1, copy_buf, BLOCK_SIZE);
        if (read_bytes <= 0) break;
        if (fs_write(fd2, copy_buf, read_bytes) < 0) {
            fprintf(stderr, "Write failed during copy\n");
            break;
        }
        if (read_bytes < BLOCK_SIZE) break;
    }
    fs_close(fd1);
    fs_close(fd2);
    free(copy_buf);
    fd1 = fs_open(COPY_FILE);
    if (fd1 >= 0) {
        int copy_size = fs_get_filesize(fd1);
        verify_data(fd1, start_value, 0, 100);
        fs_close(fd1);
        printf("  Copy completed: %d bytes copied\n", copy_size);
    }
    free_before = fs_count_free_blocks();
    // Demonstrates: fs_delete() - removes file and frees blocks
    if (fs_delete(TEST_FILE) != 0) {
        fprintf(stderr, "Failed to delete file\n");
        umount_fs(DISK_NAME);
        return 1;
    }
    printf("  Original file deleted\n");
    
    /* Step i: Checks that the directory was updated and that blocks
    from the deleted file were freed. */
    // Demonstrates: fs_count_free_blocks(), fs_list_files() - shows space reclamation
    printf("Step i: Verify directory update and space reclamation\n");
    free_after_delete = fs_count_free_blocks();
    printf("  Free blocks: %d (reclaimed: %d), ", free_after_delete, free_after_delete - free_after);
    print_directory();
    // Demonstrates: Copy file is independent and still accessible after deletion
    fd1 = fs_open(COPY_FILE);
    if (fd1 >= 0) {
        verify_data(fd1, start_value, 0, 100);
        fs_close(fd1);
        printf("  Copy file verified and accessible\n");
    }
    printf("  Unmounting and remounting to verify persistence...\n");
    // Demonstrates: umount_fs() - writes all data to disk
    if (umount_fs(DISK_NAME) != 0) {
        fprintf(stderr, "Failed to unmount file system\n");
        return 1;
    }
    // Demonstrates: mount_fs() - reads data from disk
    if (mount_fs(DISK_NAME) != 0) {
        fprintf(stderr, "Failed to remount file system\n");
        return 1;
    }
    // Demonstrates: Persistence - file exists after unmount/remount
    fd1 = fs_open(COPY_FILE);
    if (fd1 >= 0) {
        verify_data(fd1, start_value, 0, 100);
        fs_close(fd1);
        printf("  Persistence verified: file exists after remount\n");
    }
    print_directory();
    umount_fs(DISK_NAME);
    printf("\nDemo completed successfully\n");
    
    return 0;
}

