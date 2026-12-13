#include "ppe_cpu.h"
asm(".pushsection .rodata\n.global ppelf,ppend\nppelf: .incbin \"scene.elf\"\nppend:\n.popsection");
extern B ppelf[],ppend[];
static B mainmem[0x80000],saved[0x80000];
static PpeImage image;
static void load_scene(void) {
    MUST(ppe_load(&image,mainmem,sizeof mainmem,ppelf,(uintptr_t)ppend-(uintptr_t)ppelf));
}
static void service(L);
static void interpret(U phase) {
    MUST(ppe_execute(&image,phase*48,service));
}
