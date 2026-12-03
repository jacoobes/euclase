#ifndef memoryy_h 
#define memoryy_h

#include <stddef.h>
#include "vm.h"
#include "table.h"
#include "gc.h"

#define FREE(type, ptr) reallocate(ptr, sizeof(type), 0)
void* reallocate (void* ptr, size_t old_size, size_t new_size); 
void mark_value(VM* vm, lobj lobj);
void mark_object(VM* vm, vm_object* object);
void collect_garbage(VM* vm);


#define FREE_ARRAY(type, pointer, oldCount) \
    reallocate(pointer, sizeof(type) * (oldCount), 0)

// MALLOC with casting
// allocating X can free any older object that isn't rooted, but never X itself
#define ALLOCATE(ty, count) \
    ((ty*)reallocate(NULL, 0, sizeof(ty) * (count)))



#endif
