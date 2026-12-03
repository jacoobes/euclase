#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "asm.h"
#include "darray.h"
#include "gc.h"
#include "io.h"
#include "vm.h"

#define ASM_CHUNK_SIZE 256

static void label_init(Label* l, const char* name, int arity) { 
    l->arity = arity;
    darray_init(l->code);
    darray_init(l->constants);
    l->name=(Tok){.start=name, .len=strlen(name) };
}


static void labels_write(Assembler* assembler, const char* name, int arity) {
    Label* l = malloc(sizeof(Label) * 1);
    label_init(l, name, arity);
    assembler->current_label = l;
    //printf("setting current label to %s\n", name);
    darray_push(assembler->labels, l);
}

static Label* labels_find(LabelArray* array, Tok name) {
    Label** labl;
    darray_foreach(labl, *array) {
        if (tok_cmp((*labl)->name, name) == 0) {
            return *labl;
        }
    }
    return NULL;
}

void asm_init(Assembler* a) {
    a->current_label = NULL;
    darray_init(a->labels);
}

//writing to chunk of label's code
static void write_byte(Assembler* a, uint8_t byte) {
    Label* current_label = a->current_label;
    if (current_label == NULL) {
        fprintf(stderr, "Instruction found before any label; start with a label such as ':main 0'\n");
        exit(1);
    }
    darray_append(current_label->code,byte); 
    //printf("WRITING %d to %s\n", byte, current_label->name);
}

static void write_uint16_t(Assembler* a, uint16_t value) {
    write_byte(a, (value >> 8) & 0xFF);
    write_byte(a, value & 0xFF);
}

static int add_constant(Assembler* a, AsmConst value) {
    Label* cur = a->current_label;
    if (darray_size(cur->constants) >= ASM_CHUNK_SIZE) {
        printf("Too many constants in one chunk.\n");
        exit(1);
    }
    size_t size = darray_size(cur->constants);
    darray_append(cur->constants, value);
    return size;
}

static long parse_number(Tok t) {
    char* end;
    long value = strtol(t.start, &end, 10);
    if (t.len == 0 || end != t.start + t.len) {
        fprintf(stderr, "Invalid number: '%.*s'\n", t.len, t.start);
        exit(1);
    }
    return value;
}

static char skip_whitespace(const char* source, int* pos) {
    while (isspace(source[*pos])) (*pos)++;
    return source[*pos];
}

static Tok read_token(const char* source, int* pos) {
    char cur = skip_whitespace(source, pos);
    //accumulate next token
    int len = 0;
    while(len < ASM_CHUNK_SIZE-1 && !isspace(cur) && cur != '\0') {
        cur=source[++(*pos)];
        len++;
    }

    if(len == 0) {
        return (Tok){.len=len, .start=&source[*pos-len]};
    }
    return (Tok){.len=len, .start=&source[*pos-len]};
}

int tok_cmp(Tok a, Tok b) {
    if (a.len != b.len) {
        return -1;
    } else {
        return memcmp(a.start, b.start, a.len);
    }
}


 static bool tok_is(Tok t, const char* s) {
      return tok_cmp(t, (Tok){ s, (int)strlen(s) }) == 0;
}


int asm_compile(Assembler* a, const char* source) {
    int pos = 0;

    while (pos < strlen(source) && source[pos] != '\0') {
        while(isspace(source[pos])) { pos++; }
        if (source[pos] == ';') {
            while(source[pos] != '\0' && source[pos] != '\n') pos++;
            continue;
        }
        Tok token = read_token(source, &pos);
#if DEBUG
        printf("Token: '%.*s'\n", token.len, token.start);
#endif
        if(token.len == 0) {
            continue;
        }
        // Check if it's a label definition :main 0
        if (token.start[0] == ':') {
            if (token.len == 1) {
                fprintf(stderr, "Label must have alphanumeric characters greater than length one\n");
                exit(1);
            }
            const char* tokname = token.start + 1;

            Tok arity = read_token(source, &pos);
            labels_write(a, tokname, parse_number(arity));
            continue;
        }

        // Parse instruction
        if (tok_is(token, "HALT")) {
            write_byte(a, I_HALT);
        } else if (tok_is(token, "LOAD")) {
            write_byte(a, I_LOAD);
            Tok operand = read_token(source, &pos);
            if(operand.start[0] == ':') {
                Tok tokname = (Tok){.start=operand.start+1, .len=operand.len-1};
                Label* addr = labels_find(&a->labels, tokname);
                if(!addr) {
                    printf("Could not find label %*.s", tokname.len, tokname.start);
                    exit(1);
                }
                AsmConst closure_name=(AsmConst){.tag=A_LABEL,
                                                 .as.label=tokname};
                int constant = add_constant(a, closure_name);
                write_byte(a, constant);
            } else {
                AsmConst number= {.tag=A_NUM, .as.num=parse_number(operand)};
                int constant = add_constant(a,number);
                write_byte(a, constant);
            }
        } else if (tok_is(token, "ADD")) {
            write_byte(a, I_ADD);
        } else if (tok_is(token, "SUB")) {
            write_byte(a, I_SUB);
        } else if (tok_is(token, "MUL")) {
            write_byte(a, I_MUL);
        } else if (tok_is(token, "DIV")) {
            write_byte(a, I_DIV);
        } else if (tok_is(token, "MOD")) {
            write_byte(a, I_MOD);
        } else if (tok_is(token, "NEG")) {
            write_byte(a, I_NEGATE);
        } else if (tok_is(token, "POP")) {
            write_byte(a, I_POP);
        } else if (tok_is(token, "RETURN")) {
            write_byte(a, I_RETURN);
        } else if (tok_is(token, "CALL")) {
            write_byte(a, I_CALL);
            Tok operand = read_token(source, &pos);
            write_byte(a, parse_number(operand));
        } else if (tok_is(token, "GET_LOCAL")) {
            write_byte(a, I_GET_LOCAL);
            Tok operand = read_token(source, &pos);
            write_byte(a, parse_number(operand));
        } else if (tok_is(token, "SET_LOCAL")) {
            write_byte(a, I_SET_LOCAL);
            Tok operand = read_token(source, &pos);
            write_byte(a, parse_number(operand));
        } else if (tok_is(token, "JMP")) {
            write_byte(a, I_JMP);
            Tok operand = read_token(source, &pos);
            int offset = parse_number(token);
            write_uint16_t(a, offset);
        } else if (tok_is(token, "JMP_FALSY")) {
            write_byte(a, I_JMP_FALSY);
            Tok operand = read_token(source, &pos);
            uint16_t offset = parse_number(token);
            write_uint16_t(a, offset);
        } else if (tok_is(token, "LOOP")) {
            write_byte(a, I_LOOP);
            Tok operand = read_token(source, &pos);
            uint16_t offset = parse_number(operand);
            write_uint16_t(a, offset);
        } else {
            printf("Unknown instruction: '%d'\n", token.start[0]);
            exit(1);
        }
    }
    
    return 1;
}

//lobj asm_get_entry(Assembler* a) {
//    Label* addr = labels_find(&a->labels, "main"); 
//    if(addr == NULL) {
//        printf("Could not find entrypoint?\n");
//        exit(0);
//    }
//
//    uint8_t* code = malloc(addr->code.size * sizeof(uint8_t));
//    memcpy(code, addr->code.item, addr->code.size * sizeof(uint8_t));
//
//
//    lobj* constants = malloc(addr->constants.size * sizeof(lobj));
//    memcpy(constants, addr->constants.item, (addr->constants.size * sizeof(lobj)));
//
//    vm_push(a->vm, lobj_str("__main__"));
//
//    vm_function* fn = vm_function_create(
//        code,
//        addr->code.size,
//
//        constants,
//        addr->constants.size,
//
//        addr->arity,
//        a->vm->stack_top[-1],
//        0);
//    vm_push(a->vm, into_lobj(fn));
//    lobj closure = into_lobj(vm_closure_create(AS_FUNC(a->vm->stack_top[-1])));
//
//    // main's fn->values now roots every LOAD :label closure, so drop the stack
//    // roots. Nothing allocates before vm_exec pushes main into slot 0.
//    
//    //a->vm->stack_top = a->vm->stack;
//    return closure;
//}

void asm_free(Assembler* a) {
    // Free label names
    Label** labl;
    darray_foreach(labl, a->labels) {
        darray_free((*labl)->code);
        darray_free((*labl)->constants);
        free(*labl);
    }
    darray_free(a->labels);
}
int main(int argc, char** argv) {
    if (argc != 3 || strcmp(argv[1], "-e") != 0) {
        fprintf(stderr, "usage: %s -e <file.um>\n", argv[0]);
        return 1;
    }
    size_t read;
    char* program = read_file(argv[2], &read);
    if (program == NULL) return 1;



    Assembler assembler;
    asm_init(&assembler);
    printf("Compiling...\n");
    asm_compile(&assembler, program);
    
    //VM vm;
    //gc_init(&vm);
    //vm_create(&vm);
   
    //printf("Finding main entry...\n");
    //lobj main = asm_get_entry(&assembler);
    //printf("Found main entry...\n");

    //int result = vm_exec(&vm, &main, 0);

    asm_free(&assembler);
    //vm_free(&vm);
    //gc_shutdown();
    free(program);
    return 0;
}
