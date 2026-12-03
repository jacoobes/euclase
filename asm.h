// asm.h
#ifndef ASM_H
#define ASM_H

#include <stdint.h>
#include "./vm.h"
#include "./darray.h"

typedef struct {
    char* name;
    int address;
   
    int arity;

    darray(uint8_t) code;

    darray(lobj) constants;
} Label;

typedef darray(Label*) LabelArray;

typedef struct {
    Label* current_label;
    LabelArray labels;
    VM* vm;
} Assembler;

void asm_init(Assembler* a, VM* vm);
void asm_free(Assembler* a);
int asm_compile(Assembler* a, const char* source);
lobj asm_get_entry(Assembler* a);

#endif
