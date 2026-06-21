#include "../src/libc.h"

void main(void) {
    printf("\n=== VnOS User Mode Libc Verification ===\n");

    // 1. Test printf and scanf (formatted input/output)
    printf("Please enter your name: ");
    char name[64] = {0};
    scanf("%s", name);
    printf("Hello, %s! Welcome to VnOS user space!\n\n", name);

    printf("Please enter a number: ");
    int number = 0;
    scanf("%d", &number);
    printf("You entered number: %d (hex: 0x%x)\n\n", number, number);

    // 2. Test malloc and free (dynamic memory allocation)
    printf("Allocating memory for a message buffer...\n");
    char* dynamic_buf = (char*)malloc(128);
    if (dynamic_buf == NULL) {
        printf("ERROR: malloc failed!\n");
        user_exit();
    }
    printf("malloc successful! Buffer address: 0x%x\n", (unsigned int)dynamic_buf);
    
    sprintf(dynamic_buf, "This is a dynamically allocated message for %s.", name);
    printf("Message contents: %s\n", dynamic_buf);
    
    printf("Freeing memory...\n");
    free(dynamic_buf);
    printf("free successful!\n\n");

    // 3. Test open, write, read, close (simulated file descriptors)
    const char* filename = "test.txt";
    printf("Opening file '%s' for writing...\n", filename);
    int fd = open(filename, O_WRONLY | O_CREAT);
    if (fd < 0) {
        printf("ERROR: Failed to open file for writing!\n");
        user_exit();
    }
    printf("File opened successfully (FD = %d)\n", fd);

    const char* write_msg = "Hello from Libc simulated FD writing! VNFS works.";
    int bytes_written = write(fd, write_msg, strlen(write_msg));
    printf("Written %d bytes to FD %d.\n", bytes_written, fd);
    close(fd);
    printf("File closed.\n\n");

    printf("Re-opening file '%s' for reading...\n", filename);
    fd = open(filename, O_RDONLY);
    if (fd < 0) {
        printf("ERROR: Failed to open file for reading!\n");
        user_exit();
    }
    printf("File opened successfully (FD = %d)\n", fd);

    char read_buf[128] = {0};
    int bytes_read = read(fd, read_buf, 127);
    printf("Read %d bytes from FD %d.\n", bytes_read, fd);
    printf("File contents: '%s'\n", read_buf);
    close(fd);
    printf("File closed.\n\n");

    printf("Libc verification completed successfully!\n");
    user_exit();
}
