#ifndef VGA_DRIVER_H
#define VGA_DRIVER_H

#define VGA_ADDRESS 0xB8000
#define VGA_WIDTH 80
#define VGA_HEIGHT 25
#define WHITE_ON_BLACK 0x0F

extern int cursor_x;
extern int cursor_y;

void clear_screen(void);
void print_char(char c);
void print_string(const char* str);
void update_hardware_cursor(void);

void outb(unsigned short port, unsigned char data);
unsigned char inb(unsigned short port);
void outw(unsigned short port, unsigned short data);
unsigned short inw(unsigned short port);
void outl(unsigned short port, unsigned int data);
unsigned int inl(unsigned short port);

#endif