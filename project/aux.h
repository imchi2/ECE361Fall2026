/*
 * aux.h: ECE 361, Fall 2026, project - the queue of pending paid
 *        passages (structure S2).
 *
 * The queue holds at most AUX_CAPACITY (5) coins that have been paid
 * but not yet used. It is first in, first out: the coin inserted first
 * is the first one a later passage uses. Each entry remembers the tick
 * at which its coin was inserted.
 *
 * A sixth coin while five are waiting is not stored: aux_enqueue
 * returns nonzero and increments the queue's rejected counter, so the
 * trace can show that the coin was returned.
 *
 * aux_t is opaque. aux.h says only "typedef struct aux aux_t;"; the
 * ring buffer, the head index, and the counters live in aux.c. The
 * inside is an array used as a ring, which is explained in SPEC.md.
 */
#ifndef AUX_H
#define AUX_H

#include <stdbool.h> /* bool - a C99 feature */

/* How many paid passages can wait at once, from the project sheet. */
#define AUX_CAPACITY 5

/* How many queues can exist at the same time (a fixed pool). */
#define AUX_MAX 4

/* The opaque type. */
typedef struct aux aux_t;

/*
 * aux_create - make a new, empty queue.
 *
 * Returns: a pointer to a fresh queue, or NULL when AUX_MAX queues are
 *          already in use.
 * Assumes: the caller will hand it back with aux_destroy.
 */
aux_t *aux_create(void);

/*
 * aux_destroy - give the queue back to the pool.
 *
 * Takes:   q, a queue from aux_create; NULL does nothing.
 * Returns: nothing.
 * Assumes: q is not used again afterwards.
 */
void aux_destroy(aux_t *q);

/*
 * aux_enqueue - append one coin tick at the back of the queue.
 *
 * Takes:   q, the queue; tick, the tick at which the coin arrived.
 * Returns: 0 when the coin was stored; nonzero when q is NULL or the
 *          queue is full. A full queue counts the rejected coin and
 *          changes nothing else.
 */
int aux_enqueue(aux_t *q, long tick);

/*
 * aux_dequeue - remove the oldest coin and report its tick.
 *
 * Takes:   q, the queue; tick, where to write the removed tick. tick
 *          may be NULL when the caller only wants to remove the coin.
 * Returns: 0 when a coin was removed; nonzero when q is NULL or empty,
 *          in which case *tick is left unchanged.
 */
int aux_dequeue(aux_t *q, long *tick);

/*
 * aux_peek - look at the oldest coin without removing it.
 *
 * Takes:   q, the queue; tick, where to write the oldest tick. tick may
 *          be NULL.
 * Returns: 0 when there is a coin; nonzero when q is NULL or empty.
 */
int aux_peek(const aux_t *q, long *tick);

/*
 * aux_count - how many coins are waiting.
 *
 * Returns: 0..AUX_CAPACITY, and 0 for NULL.
 */
int aux_count(const aux_t *q);

/*
 * aux_is_empty - true when nothing is waiting (also true for NULL).
 */
bool aux_is_empty(const aux_t *q);

/*
 * aux_is_full - true when AUX_CAPACITY coins are waiting (false for NULL).
 */
bool aux_is_full(const aux_t *q);

/*
 * aux_rejected - how many coins this queue has refused because it was
 *                full. 0 for NULL.
 */
int aux_rejected(const aux_t *q);

#endif /* AUX_H */
