/*
 * aux.c: ECE 361, Fall 2026, project - the FIFO queue of paid
 *        passages, as an array used as a ring.
 *
 * The inside of aux_t, and the only place that inside exists:
 *
 *      struct aux {
 *          long items[AUX_CAPACITY];
 *          int  head;      index of the oldest coin
 *          int  count;     how many slots are in use
 *          int  rejected;  coins refused because the queue was full
 *      };
 *
 * A ring means the queue never shifts its entries. Enqueue writes at
 * (head + count) % AUX_CAPACITY, dequeue reads items[head] and moves
 * head forward by one (wrapping at the end). Every operation is O(1):
 * no loop walks the entries.
 *
 * No malloc: the queues live in a static pool of AUX_MAX slots, each
 * marked in use or free. The array is small (5 entries), so keeping it
 * inside the queue is simpler than a linked list and cannot leak.
 */

#include "aux.h"

#include <stddef.h> /* NULL */

/* The completed type. */
struct aux {
    long items[AUX_CAPACITY]; /* the waiting coin ticks, oldest at head */
    int  head;                /* index of the oldest coin in items[] */
    int  count;               /* how many entries are in use */
    int  rejected;            /* coins refused while the queue was full */
};

/* The pool: AUX_MAX queues can exist at the same time. */
static aux_t g_pool[AUX_MAX];
static int   g_in_use[AUX_MAX]; /* 0 = free, 1 = handed out */

/*
 * aux_create - hand out the first free slot of the pool.
 *
 * The slot is emptied: no entries, head at 0, and no rejected coins
 * carried over from the previous owner.
 */
aux_t *aux_create(void)
{
    int i;

    for (i = 0; i < AUX_MAX; i++)
    {
        if (!g_in_use[i])
        {
            g_in_use[i] = 1;
            g_pool[i].head = 0;
            g_pool[i].count = 0;
            g_pool[i].rejected = 0;
            return &g_pool[i];
        }
    }

    return NULL; /* every slot is spoken for */
}

/*
 * aux_destroy - mark the slot free again.
 *
 * A pointer that matches no slot (NULL, or a caller bug) is ignored.
 */
void aux_destroy(aux_t *q)
{
    int i;

    if (q == NULL)
    {
        return; /* the interface says NULL does nothing */
    }

    for (i = 0; i < AUX_MAX; i++)
    {
        if (q == &g_pool[i])
        {
            g_in_use[i] = 0;
            q->head = 0;
            q->count = 0;
            q->rejected = 0;
            return;
        }
    }
}

/*
 * aux_enqueue - append one tick at the back of the ring.
 *
 * The back of the queue is at (head + count) modulo the array size.
 * A full queue refuses the coin: the rejected counter goes up and the
 * stored entries stay exactly as they were.
 */
int aux_enqueue(aux_t *q, long tick)
{
    int back;

    if (q == NULL)
    {
        return -1;
    }

    if (q->count == AUX_CAPACITY)
    {
        q->rejected = q->rejected + 1;
        return 1; /* full: the coin is returned and counted */
    }

    back = (q->head + q->count) % AUX_CAPACITY;
    q->items[back] = tick;
    q->count = q->count + 1;

    return 0;
}

/*
 * aux_dequeue - remove the entry at head and move head forward.
 *
 * The modulo makes the index wrap from AUX_CAPACITY - 1 back to 0,
 * which is the whole point of a ring: the freed slot at the front is
 * reused by a later enqueue without moving any other entry.
 */
int aux_dequeue(aux_t *q, long *tick)
{
    if (q == NULL)
    {
        return -1;
    }

    if (q->count == 0)
    {
        return -1; /* empty: *tick is left unchanged */
    }

    if (tick != NULL)
    {
        *tick = q->items[q->head];
    }

    q->head = (q->head + 1) % AUX_CAPACITY;
    q->count = q->count - 1;

    return 0;
}

/*
 * aux_peek - read the head entry without removing it.
 *
 * Same checks as dequeue, but head and count are never changed.
 */
int aux_peek(const aux_t *q, long *tick)
{
    if (q == NULL)
    {
        return -1;
    }

    if (q->count == 0)
    {
        return -1;
    }

    if (tick != NULL)
    {
        *tick = q->items[q->head];
    }

    return 0;
}

int aux_count(const aux_t *q)
{
    if (q == NULL)
    {
        return 0;
    }

    return q->count;
}

bool aux_is_empty(const aux_t *q)
{
    if (q == NULL)
    {
        return true; /* a queue that does not exist holds nothing */
    }

    return q->count == 0;
}

bool aux_is_full(const aux_t *q)
{
    if (q == NULL)
    {
        return false;
    }

    return q->count == AUX_CAPACITY;
}

int aux_rejected(const aux_t *q)
{
    if (q == NULL)
    {
        return 0;
    }

    return q->rejected;
}
