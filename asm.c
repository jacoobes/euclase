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

static void label_init(Label* l, char* name, int arity) { 
    l->arity = arity;

    darray_init(l->code);
    darray_init(l->constants);
    l->name = name;
}


static void labels_write(Assembler* assembler, char* name, int arity) {
    Label* l = malloc(sizeof(Label) * 1);
    label_init(l, name, arity);
    assembler->current_label = l;
    //printf("setting current label to %s\n", name);
    darray_push(assembler->labels, l);
}

static Label* labels_find(LabelArray* array, const char* name) {
    Label** labl;
    darray_foreach(labl, *array) {
        if (strcmp((*labl)->name, name) == 0) {
            return *labl;
        }
    }
    return NULL;
}

void asm_init(Assembler* a, VM* vm) {
    a->current_label = NULL;
    a->vm=vm;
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

static int add_constant(Assembler* a, lobj value) {
    Label* cur = a->current_label;
    if (darray_size(cur->constants) >= ASM_CHUNK_SIZE) {
        printf("Too many constants in one chunk.\n");
        exit(1);
    }
    size_t size = darray_size(cur->constants);
    darray_append(cur->constants, value);
    return size;
}

static long parse_number(const char* token) {
    char* end;
    long value = strtol(token, &end, 10);
    if (*end != '\0') {
        printf("Invalid number: %s\n", token);
        exit(1);
    }
    return value;
}

static char skip_whitespace(const char* source, int* pos) {
    while (isspace(source[*pos])) (*pos)++;
    return source[*pos];
}

//todo, can i turn this into slices to avoid allocation?
static char* read_token(const char* source, int* pos) {
    char cur = skip_whitespace(source, pos);
    //accumulate next token
    char* token = calloc(ASM_CHUNK_SIZE, sizeof(char));
    int len = 0;
    while(len < ASM_CHUNK_SIZE-1 && !isspace(cur) && cur != '\0') {
        token[len] = cur;
        cur=source[++(*pos)];
        len++;
    }

    if(len == 0) {
        free(token);
        return NULL;
    }

    //printf("%s %llu\n", token, strlen(token));
    return token;
}

// https://github.com/rustyrussell/ccan/blob/161fe383533c12b95d9117a7ab75b5d3513287b0/ccan/json/json.c#L38C1-L45C2
static char *asm_strdup(const char *str)
{
	char *ret = (char*) malloc(strlen(str) + 1);
	if (ret == NULL){
            fprintf(stderr, "out of memory");
	    exit(1);
        }
	strcpy(ret, str);
	return ret;
}

// Read the operand that must follow `what` (an instruction or label name).
// read_token returns NULL at end of input; report that instead of crashing.
static char* read_operand(const char* source, int* pos, const char* what) {
    char* operand = read_token(source, pos);
    if (operand == NULL) {
        fprintf(stderr, "Expected operand after %s, reached end of input\n", what);
        exit(1);
    }
    return operand;
}

int asm_compile(Assembler* a, const char* source) {
    int pos = 0;

    while (pos < strlen(source) && source[pos] != '\0') {
        while(isspace(source[pos])) { pos++; }
        if (source[pos] == ';') {
            while(source[pos] != '\0' && source[pos] != '\n') pos++;
            continue;
        }
        
        char* token = read_token(source, &pos);
        if(token == NULL) {
            continue;
        }
        // Check if it's a label definition
        if (token[0] == ':') {
            if (strlen(token) == 1) {
                fprintf(stderr, "Label must have alphanumeric characters greater than length one\n");
                exit(1);
            }
            char* tokname = asm_strdup(token + 1);
            char* arity = read_operand(source, &pos, "label");
            labels_write(a, tokname, parse_number(arity));
            free(token); free(arity);
            continue;
        }
#if DEBUG
        printf("token: %s, len: %zu\n", token, strlen(token));
#endif
        // Parse instruction
        if (strcmp(token, "HALT") == 0) {
            write_byte(a, I_HALT);
        } else if (strcmp(token, "LOAD") == 0) {
            write_byte(a, I_LOAD);
            char* operand = read_operand(source, &pos, "LOAD");
            if(operand[0] == ':') {
                char* tokname = operand+1;
                Label* addr = labels_find(&a->labels, tokname);
                if(!addr) {
                    printf("Could not find label %s", tokname);
                    exit(1);
                }
                 
                uint8_t* code = malloc(addr->code.size * sizeof(uint8_t));
                memcpy(code, addr->code.item, addr->code.size * sizeof(uint8_t));


                lobj* constants = malloc((addr->constants.size * sizeof(lobj)));
                memcpy(constants, addr->constants.item, (addr->constants.size * sizeof(lobj)));
                
                vm_push(a->vm, lobj_str(tokname));
                    

                vm_function* fn = vm_function_create( // ALLOCATE can trigger a collection on fn name.
                    code,
                    addr->code.size,

                    constants,
                    addr->constants.size,

                    addr->arity,
                    a->vm->stack_top[-1],  // pointer to where the string is currently 
                    0);
                vm_push(a->vm, into_lobj(fn));

                vm_push(a->vm, into_lobj(vm_closure_create(AS_FUNC(a->vm->stack_top[-1]))));

                lobj closure = vm_pop(a->vm);
                vm_pop(a->vm); // fn: the closure holds it now
                vm_pop(a->vm); // name: the fn holds it now
                // label constants are a plain darray the GC never walks, so the
                // closure stays rooted on the VM stack until asm_get_entry
                // ponytail: one stack slot per LOAD :label, root the labels in mark_roots if programs outgrow the 256-slot stack
                vm_push(a->vm, closure);
                int constant = add_constant(a, closure);
                write_byte(a, constant);
            } else {
                int value = parse_number(operand);
                int constant = add_constant(a, lobj_num(value));
                write_byte(a, constant);
            }
            free(operand);
        } else if (strcmp(token, "ADD") == 0) {
            write_byte(a, I_ADD);
        } else if (strcmp(token, "SUB") == 0) {
            write_byte(a, I_SUB);
        } else if (strcmp(token, "MUL") == 0) {
            write_byte(a, I_MUL);
        } else if (strcmp(token, "DIV") == 0) {
            write_byte(a, I_DIV);
        } else if (strcmp(token, "MOD") == 0) {
            write_byte(a, I_MOD);
        } else if (strcmp(token, "NEG") == 0) {
            write_byte(a, I_NEGATE);
        } else if (strcmp(token, "POP") == 0) {
            write_byte(a, I_POP);
        } else if (strcmp(token, "RETURN") == 0) {
            write_byte(a, I_RETURN);
        } else if (strcmp(token, "CALL") == 0) {
            write_byte(a, I_CALL);
            char* operand = read_operand(source, &pos, "CALL");
            write_byte(a, parse_number(operand));
            free(operand);
        } else if (strcmp(token, "GET_LOCAL") == 0) {
            write_byte(a, I_GET_LOCAL);
            free(token);
            token = read_operand(source, &pos, "GET_LOCAL");
            write_byte(a, parse_number(token));
        } else if (strcmp(token, "SET_LOCAL") == 0) {
            write_byte(a, I_SET_LOCAL);
            free(token);
            token = read_operand(source, &pos, "SET_LOCAL");
            write_byte(a, parse_number(token));
        } else if (strcmp(token, "JMP") == 0) {
            write_byte(a, I_JMP);
            free(token); // old token gets freed 
            token = read_operand(source, &pos, "JMP");
            int offset = parse_number(token);
            write_uint16_t(a, offset);
        } else if (strcmp(token, "JMP_FALSY") == 0) {
            write_byte(a, I_JMP_FALSY);
            free(token);
            token = read_operand(source, &pos, "JMP_FALSY");
            uint16_t offset = parse_number(token);
            write_uint16_t(a, offset);

        } else if (strcmp(token, "LOOP") == 0) {
            write_byte(a, I_LOOP);
            free(token);
            token = read_operand(source, &pos, "LOOP");
            uint16_t offset = parse_number(token);
            write_uint16_t(a, offset);

        } else {
            printf("Unknown instruction: '%d'\n", token[0]);
            exit(1);
        }
        //Token is freed after creation
        free(token);
    }
    
    return 1;
}

lobj asm_get_entry(Assembler* a) {
    Label* addr = labels_find(&a->labels, "main"); 
    if(addr == NULL) {
        printf("Could not find entrypoint?\n");
        exit(0);
    }

    uint8_t* code = malloc(addr->code.size * sizeof(uint8_t));
    memcpy(code, addr->code.item, addr->code.size * sizeof(uint8_t));


    lobj* constants = malloc(addr->constants.size * sizeof(lobj));
    memcpy(constants, addr->constants.item, (addr->constants.size * sizeof(lobj)));

    vm_push(a->vm, lobj_str("__main__"));

    vm_function* fn = vm_function_create(
        code,
        addr->code.size,

        constants,
        addr->constants.size,

        addr->arity,
        a->vm->stack_top[-1],
        0);
    vm_push(a->vm, into_lobj(fn));
    lobj closure = into_lobj(vm_closure_create(AS_FUNC(a->vm->stack_top[-1])));

    // main's fn->values now roots every LOAD :label closure, so drop the stack
    // roots. Nothing allocates before vm_exec pushes main into slot 0.
    a->vm->stack_top = a->vm->stack;
    return closure;
}

void asm_free(Assembler* a) {
    // Free label names
    Label** labl;
    darray_foreach(labl, a->labels) {
        free((*labl)->name);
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

    

    VM vm;
    gc_init(&vm);
    vm_create(&vm);

    Assembler assembler;
    asm_init(&assembler, &vm);
    printf("Compiling...\n");
    asm_compile(&assembler, program);
    
    
    printf("Finding main entry...\n");
    lobj main = asm_get_entry(&assembler);
    printf("Found main entry...\n");

    int result = vm_exec(&vm, &main, 0);

    asm_free(&assembler);
    vm_free(&vm);
    gc_shutdown();
    free(program);
    return result;
}
