#include <stdlib.h>

#include "istack.h"

struct istack{
    int *data;
    size_t count;
    size_t capacity;
};


istack_t istack_create(void)
{
    istack_t *s;

    s = malloc (sizeof *s);
    if (s == NULL){
        return NULL;
    }


    s->data = malloc((ISTACK_START) * (sizeof(*s->data)));
    if (s->data == NULL){
        free(s);
        return NULL;
    }

    s->count = 0;
    s->capacity = ISTACK_START;

    return s;

}

