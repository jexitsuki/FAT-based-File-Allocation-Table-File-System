CC = gcc
CFLAGS = -Wall -Wextra -std=c99 -g -D_GNU_SOURCE
LDFLAGS = 

# Source files
DISK_SRC = disk.c
FS_SRC = fs.c
SOURCES = $(DISK_SRC) $(FS_SRC)

# Object files
DISK_OBJ = disk.o
FS_OBJ = fs.o
OBJECTS = $(DISK_OBJ) $(FS_OBJ)

# Header files
HEADERS = disk.h fs.h

# Target executable (if needed for testing)
TARGET = fs_test
TEST_TARGET = test_week1
TEST_WEEK2 = test_week2
DEMO = demo

# Default target
all: $(OBJECTS)

# Compile object files
$(DISK_OBJ): $(DISK_SRC) disk.h
	$(CC) $(CFLAGS) -c $(DISK_SRC) -o $(DISK_OBJ)

$(FS_OBJ): $(FS_SRC) fs.h disk.h
	$(CC) $(CFLAGS) -c $(FS_SRC) -o $(FS_OBJ)

# Build test programs
$(TEST_TARGET): test_week1.c $(OBJECTS)
	$(CC) $(CFLAGS) test_week1.c $(OBJECTS) -o $(TEST_TARGET) $(LDFLAGS)

$(TEST_WEEK2): test_week2.c $(OBJECTS)
	$(CC) $(CFLAGS) test_week2.c $(OBJECTS) -o $(TEST_WEEK2) $(LDFLAGS)

$(DEMO): demo.c $(OBJECTS)
	$(CC) $(CFLAGS) demo.c $(OBJECTS) -o $(DEMO) $(LDFLAGS)

# Clean build artifacts
clean:
	rm -f $(OBJECTS) $(TARGET) $(TEST_TARGET) $(TEST_WEEK2) $(DEMO) *.o test_disk test_disk2 demo_disk

# Phony targets
.PHONY: all clean

