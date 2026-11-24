#include <assert.h>
#include <stdio.h>
#include "p10_internal.h"

int main(void)
{
    p10sim_t *s = p10_create();
    assert(s != NULL);

    assert(s->pc == 0xFF);
    assert(s->status == 0x18);
    assert(s->fsr == 0xE0);
    assert(s->osccal == 0xFE);
    assert(s->option == 0xFF);
    assert(s->tris == 0x0F);
    assert(s->cycles == 0);
    assert(p10_reset(NULL) == P10_ERR_ARG);

    p10_destroy(s);
    printf("test_reset : OK\n");
    return 0;
}