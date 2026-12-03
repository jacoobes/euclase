// asm.h
#ifndef ASM_H
#define ASM_H

#include <stdint.h>
#include "./vm.h"
#include "./darray.h"

// A slice into the source passed to asm_compile. Not NUL terminated.
// The source must outlive the Assembler.
typedef struct {
    const char* start;
    int len;
} Tok;

// Assemble-time constant, like compiler.c's Const. No VM objects exist
// until asm_link turns these into lobjs.
typedef struct {
    enum { A_NUM, A_LABEL } tag;
    union {
        double num;
        Tok label; // name of the label to load; resolved in asm_link
    } as;
} AsmConst;

typedef struct {
    Tok name;
    int arity;

    darray(uint8_t) code;      // handed to the vm_function in asm_link
    darray(AsmConst) constants;

    lobj closure;              // set by asm_link
} Label;

typedef darray(Label*) LabelArray;

typedef struct {
    Label* current_label;
    LabelArray labels;
} Assembler;

// assemble: no VM, no GC objects
void asm_init(Assembler* a);
int asm_compile(Assembler* a, const char* source);

// link: build a closure per label, patch A_LABEL slots, return main's closure
lobj asm_link(Assembler* a, VM* vm);

void asm_free(Assembler* a);
int tok_cmp(Tok a, Tok b);

#endif
