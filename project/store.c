/*
 * store.c: ECE 361, Fall 2026, project - the record store, tree form.
 *
 * The inside of store_t, and the only place that inside exists:
 *
 *      struct store_node {
 *          record_t            rec;
 *          struct store_node  *left;
 *          struct store_node  *right;
 *      };
 *
 *      struct store {
 *          struct store_node *root;
 *          int                count;
 *          int                next_free;
 *          struct store_node  nodes[STORE_RECORDS];
 *      };
 *
 * The shape and the algorithms come from the hw08 bst ADT. One thing is
 * different: the nodes live in a fixed array inside the store instead
 * of on the heap. STORE_RECORDS is small (256) and known in advance,
 * so the tree needs no malloc, cannot leak, and store_destroy has
 * nothing to free. A store hands out its nodes from nodes[] in order;
 * next_free says which slot is next.
 *
 * Ordering: record_compare puts state first and timestamp second. A
 * new record walks down from the root, left when it sorts before the
 * node, right when it sorts after, and is attached where the walk falls
 * off. An in-order walk (left, node, right) therefore visits all
 * LOCKED records first, each group in chronological order.
 */

#include "store.h"

#include <stddef.h> /* NULL */

/* One node of the tree. */
struct store_node {
    record_t           rec;   /* the record kept at this node */
    struct store_node *left;  /* keys that sort before rec */
    struct store_node *right; /* keys that sort after rec */
};

/* The completed type. store.h calls it opaque; these members are named
   here and nowhere else. */
struct store {
    struct store_node *root;                   /* top of the tree, NULL when empty */
    int                count;                  /* how many records are held */
    int                next_free;              /* next unused slot of nodes[] */
    struct store_node  nodes[STORE_RECORDS];   /* the fixed node pool */
};

/*
 * The pool. STORE_MAX stores exist at the same time, no more. Slot i is
 * handed out when g_in_use[i] is 1 and free when it is 0.
 */
static store_t g_pool[STORE_MAX];
static int     g_in_use[STORE_MAX]; /* 0 = free, 1 = handed out */

/*
 * record_compare - order two records: state first, timestamp second.
 *
 * Each field gets its own check: if the field differs, that decides and
 * we return; if it ties, fall through to the next field. Both fields
 * tie only when the two records really are equal on the key.
 */
int record_compare(const record_t *a, const record_t *b)
{
    /* The states are enum values 0..3, so plain < and > order them the
       way the states were declared: LOCKED before UNLOCKED before
       PASSING before VIOLATION. */
    if (a->state < b->state)
    {
        return -1;
    }
    if (a->state > b->state)
    {
        return 1;
    }

    /* Same state: the timestamps decide. time_t compares with < and >
       like any integer, and a negative difference would be wrong to
       write, so both directions are checked separately. */
    if (a->reading.stamp < b->reading.stamp)
    {
        return -1;
    }
    if (a->reading.stamp > b->reading.stamp)
    {
        return 1;
    }

    return 0; /* same state, same timestamp: equal on the key */
}

/*
 * store_create - hand out the first free slot of the pool.
 *
 * The loop scans for a slot nobody is using, marks it in use, and
 * empties it: no root, no records, and the node pool starts again at
 * slot 0. Leftover data from the last owner is not anybody's business.
 */
store_t *store_create(void)
{
    int i;

    for (i = 0; i < STORE_MAX; i++)
    {
        if (!g_in_use[i])
        {
            g_in_use[i] = 1;
            g_pool[i].root = NULL;
            g_pool[i].count = 0;
            g_pool[i].next_free = 0;
            return &g_pool[i];
        }
    }

    return NULL; /* every slot is spoken for */
}

/*
 * store_destroy - mark the slot free again.
 *
 * A pointer that matches no slot (NULL, or a caller bug) is ignored:
 * there is nothing to un-mark. The nodes are inside the store, so
 * there is nothing to free either.
 */
void store_destroy(store_t *s)
{
    int i;

    if (s == NULL)
    {
        return; /* the interface says NULL does nothing */
    }

    for (i = 0; i < STORE_MAX; i++)
    {
        if (s == &g_pool[i])
        {
            g_in_use[i] = 0;
            s->root = NULL;
            s->count = 0;
            s->next_free = 0;
            return;
        }
    }
}

/*
 * store_find - walk down the tree looking for one key.
 *
 * A temporary record carries the two key fields. record_compare ignores
 * the reading and status, so the empty ones do no harm. The walk is the
 * usual search: smaller goes left, greater goes right, equal is found.
 * current != NULL is tested first, so the loop never reads through a
 * missing node (the hw08 crash fix).
 */
const record_t *store_find(const store_t *s, turnstile_state_t state,
                           time_t stamp)
{
    const struct store_node *current;
    record_t key;
    int cmp;

    if (s == NULL)
    {
        return NULL;
    }

    key.reading.stamp = stamp;
    key.state = state;
    key.reading.temp_c = 0.0f;
    key.reading.rh = 0.0f;
    key.status = 0;

    current = s->root;
    while (current != NULL)
    {
        cmp = record_compare(&current->rec, &key);

        if (cmp == 0)
        {
            return &current->rec; /* found the exact state and timestamp */
        }
        if (cmp > 0)
        {
            current = current->left; /* the key is smaller: go left */
        }
        else
        {
            current = current->right; /* the key is greater: go right */
        }
    }

    return NULL; /* not in the store */
}

/*
 * store_insert - copy rec into the tree, keeping the key order.
 *
 * Every check runs before anything is changed, because a refused insert
 * must change nothing: NULL arguments, a full store, and a duplicate
 * key (find by key stays unambiguous only while keys are unique).
 *
 * The new node comes from the fixed pool. The walk keeps parent one
 * step behind current, so when current falls off the tree the parent
 * still knows where the new node belongs.
 */
int store_insert(store_t *s, const record_t *rec)
{
    struct store_node *node;
    struct store_node *current;
    struct store_node *parent;
    int cmp;

    if (s == NULL || rec == NULL)
    {
        return 1;
    }
    if (s->count >= STORE_RECORDS)
    {
        return 1; /* the node pool is full */
    }
    if (store_find(s, rec->state, rec->reading.stamp) != NULL)
    {
        return 1; /* duplicate key */
    }

    /* Take the next free node. count is below STORE_RECORDS, so
       next_free is a valid slot. */
    node = &s->nodes[s->next_free];
    node->rec = *rec;
    node->left = NULL;
    node->right = NULL;
    s->next_free = s->next_free + 1;

    /* Empty tree: the new node becomes the root. */
    if (s->root == NULL)
    {
        s->root = node;
        s->count = s->count + 1;
        return 0;
    }

    /* Walk down to the empty child where the record belongs. */
    current = s->root;
    parent = NULL;
    cmp = 0;
    while (current != NULL)
    {
        parent = current;
        cmp = record_compare(rec, &current->rec);

        if (cmp < 0)
        {
            current = current->left;
        }
        else
        {
            current = current->right;
        }
    }

    /* A duplicate key was ruled out above, so cmp is never 0 here. */
    if (cmp < 0)
    {
        parent->left = node;
    }
    else
    {
        parent->right = node;
    }

    s->count = s->count + 1;

    return 0;
}

/*
 * walk_node - the in-order walk: left subtree, this node, right subtree.
 *
 * Recursive on purpose: a tree is a recursive shape, so the code reads
 * like the definition of "in order". The callback sees a const pointer;
 * it cannot change the stored record.
 */
static void walk_node(const struct store_node *node, store_visit_fn fn,
                      void *arg)
{
    if (node == NULL)
    {
        return;
    }

    walk_node(node->left, fn, arg);
    fn(&node->rec, arg);
    walk_node(node->right, fn, arg);
}

void store_walk(const store_t *s, store_visit_fn fn, void *arg)
{
    if (s == NULL || fn == NULL)
    {
        return;
    }

    walk_node(s->root, fn, arg);
}

/*
 * store_count - how many records are held. 0 for NULL or empty.
 */
int store_count(const store_t *s)
{
    if (s == NULL)
    {
        return 0;
    }

    return s->count;
}

/*
 * height_of - nodes on the longest path from node down; 0 for NULL.
 *
 * Same recursive shape as the walk: the height of a node is one more
 * than the taller of its two subtrees.
 */
static int height_of(const struct store_node *node)
{
    int left;
    int right;

    if (node == NULL)
    {
        return 0;
    }

    left = height_of(node->left);
    right = height_of(node->right);

    if (left > right)
    {
        return left + 1;
    }

    return right + 1;
}

int store_height(const store_t *s)
{
    if (s == NULL)
    {
        return 0;
    }

    return height_of(s->root);
}
