#include "vga_driver.h"

int cursor_x = 0;
int cursor_y = 0;

void outb(unsigned short port, unsigned char data) {
    asm volatile("outb %0, %1" : : "a"(data), "Nd"(port));
}

unsigned char inb(unsigned short port) {
    unsigned char result;
    asm volatile("inb %1, %0" : "=a"(result) : "Nd"(port));
    return result;
}

void outw(unsigned short port, unsigned short data) {
    asm volatile("outw %0, %1" : : "a"(data), "Nd"(port));
}

unsigned short inw(unsigned short port) {
    unsigned short result;
    asm volatile("inw %1, %0" : "=a"(result) : "Nd"(port));
    return result;
}

void outl(unsigned short port, unsigned int data) {
    asm volatile("outl %0, %1" : : "a"(data), "Nd"(port));
}

unsigned int inl(unsigned short port) {
    unsigned int result;
    asm volatile("inl %1, %0" : "=a"(result) : "Nd"(port));
    return result;
}

void clear_screen() {
    char* vga = (char*) VGA_ADDRESS;
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
        vga[i * 2] = ' ';
        vga[i * 2 + 1] = WHITE_ON_BLACK;
    }
    cursor_x = 0;
    cursor_y = 0;
    update_hardware_cursor();
}

void scroll_screen() {
    char* vga = (char*) VGA_ADDRESS;
    for (int i = VGA_WIDTH * 2; i < VGA_WIDTH * VGA_HEIGHT * 2; i++) {
        vga[i - VGA_WIDTH * 2] = vga[i];
    }

    int last_row_offset = ((VGA_HEIGHT - 1) * VGA_WIDTH) * 2;
    for (int x = 0; x < VGA_WIDTH; x++) {
        vga[last_row_offset + x * 2] = ' ';
        vga[last_row_offset + x * 2 + 1] = WHITE_ON_BLACK;
    }
    cursor_y = VGA_HEIGHT - 1;
    cursor_x = 0;
}

void print_char(char c) {
    volatile char* vga = (char*)VGA_ADDRESS;
    if (c == '\r') {
        cursor_x = 0;
        return;
    }
    if (c == '\n') {
        cursor_y++;
        cursor_x = 0;
        if (cursor_y >= VGA_HEIGHT) {
            scroll_screen();
        }
        return;
    }
    if (c == '\b') {
        if (cursor_x > 0) {
            cursor_x--;
        } else if (cursor_y > 0) {
            cursor_y--;
            cursor_x = VGA_WIDTH - 1;
        }
        int offset = (cursor_y * VGA_WIDTH + cursor_x) * 2;
        vga[offset] = ' ';
        vga[offset + 1] = WHITE_ON_BLACK;
        update_hardware_cursor();
        return;
    }
    int offset = (cursor_y * VGA_WIDTH + cursor_x) * 2;
    vga[offset] = c;
    vga[offset + 1] = WHITE_ON_BLACK;
    cursor_x++;
    if (cursor_x >= VGA_WIDTH) {
        cursor_x = 0;
        cursor_y++;
    }
    if (cursor_y >= VGA_HEIGHT) {
        scroll_screen();
    }
    update_hardware_cursor();
}

void print_string(const char* str) {
    int i = 0;
    while (str[i] != '\0') {
        print_char(str[i]);
        i++;
    }
}

void update_hardware_cursor(void) {
    unsigned short position = cursor_y * VGA_WIDTH + cursor_x;
    outb(0x3D4, 0x0E);
    outb(0x3D5, (unsigned char)((position >> 8) & 0xFF));
    outb(0x3D4, 0x0F);
    outb(0x3D5, (unsigned char)(position & 0xFF));
}