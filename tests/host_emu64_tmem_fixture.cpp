#include "libforest/emu64/emu64.hpp"

int main() {
    emu64 emulator = {};

    if (emulator.tmem_swap(0, 0) != 0 ||
        emulator.tmem_swap(4, 0) != 4 ||
        emulator.tmem_swap(0x1234, 0) != 0x1234) {
        return 1;
    }

    return emulator.tmem_swap(15, 2) == 15 &&
                   emulator.tmem_swap(16, 2) == 20 &&
                   emulator.tmem_swap(20, 2) == 16 &&
                   emulator.tmem_swap(31, 2) == 27 &&
                   emulator.tmem_swap(32, 2) == 32
               ? 0
               : 2;
}
