#include "../src/syscall.h"

void main(void) {
    user_print("\r\n=== Hello from User Mode ELF! ===\r\n");
    user_print("VnOS User Program is running in Ring 3.\r\n\r\n");

    int i = 0;
    while (1) {
        user_print("User program tick: ");
        char num[16];
        int temp = i++;
        int pos = 14;
        num[pos] = '\0';
        do {
            num[--pos] = '0' + (temp % 10);
            temp /= 10;
        } while (temp > 0 && pos > 0);
        user_print(num + pos);
        user_print("\r\n");

        user_sleep(50);  // sleep 500ms
    }
}