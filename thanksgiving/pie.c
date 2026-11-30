/*
 * pie.c -- ECE 361 Thanksgiving contest, Fall 2026.
 *
 * Who gets the last slice of pie?  The guests sit at one ring; the pie is
 * held by a guest who counts 1, the pie moves on and the next guest counts
 * 2, and so on.  The guest who counts k takes a slice and leaves, the next
 * guest still seated counts 1 again, and the ring closes up.  The last
 * guest left gets the last slice.  (A k-th removal problem, otherwise
 * known as Josephus.)
 *
 * The structure: an implicit treap.  That is a binary search tree whose
 * in-order walk is the seating order -- but instead of keying the tree on
 * a value it keys it on the position, so a node never stores its own
 * index.  Every node also stores how many guests are still seated in its
 * subtree, which makes "the guest at position j" one walk down from the
 * root: go left if j is smaller than the left subtree's count, otherwise
 * subtract that count and go right.  A removal therefore costs about
 * log2(guests) steps no matter how big k is.
 *
 * Why a treap instead of a plain binary search tree: the guests arrive in
 * seating order, which is the very order that turns a plain BST into one
 * long chain (hw08 measured it: 1023 keys inserted in order, height 1023).
 * Each node gets a fixed pseudo-random priority, and the tree is kept as a
 * heap on those priorities, which keeps the height near 2*log2(guests)
 * whatever the input order is.
 *
 * Why not the circle of the problem picture: every removal there means
 * walking up to k seats forward (or k seats backward, with a second
 * pointer), and k goes up to 2,000,000,000, so the walks dominate.  Here
 * the whole lap shortcut is built in: the tree index is taken modulo the
 * guests still seated, so a big k costs exactly as much as a small one.
 *
 * Rules kept: one malloc per guest (the name is glued to the end of the
 * node, so the node is that guest's one and only allocation), no array
 * that holds the guests, no global variables, and every node is freed.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The largest k the problem defines.  Anything bigger is a usage error. */
#define MAX_K 2000000000ULL

/* Longest name the problem allows, in characters. */
#define MAX_NAME 40

/*
 * One guest: a tree node with the name glued onto the end of it.
 *
 * The name is a C99 flexible array member, so the node and the name are
 * one malloc.  `name[]` must stay the last member, and nothing can follow
 * it in the struct.
 */
typedef struct guest {
    struct guest *left;    /* subtree of guests seated before this one */
    struct guest *right;   /* subtree of guests seated after this one */
    uint32_t priority;     /* fixed pseudo-random value, keeps the tree short */
    uint32_t seated;       /* guests still seated here, this one included */
    char name[];           /* the name, NUL terminated, follows the node */
} guest_t;

/*
 * seated_in: how many guests are still seated in a subtree.  A missing
 * subtree (NULL) seats nobody, which lets the callers skip the NULL test.
 */
static uint32_t seated_in(const guest_t *node)
{
    if (node == NULL) {
        return 0;
    }
    return node->seated;
}

/*
 * recount: the subtree count of a node is itself plus both subtrees.  Any
 * function that changes a child calls this on the way back up.
 */
static void recount(guest_t *node)
{
    node->seated = 1 + seated_in(node->left) + seated_in(node->right);
}

/*
 * treap_priority: a fresh pseudo-random priority for each new guest.
 *
 * This is SplitMix64 (Steele, Lea and Flood): a counter is scrambled into
 * a well-spread value.  We want the same tree on every run, so a fixed
 * formula is better than rand(), which is slow and differs between C
 * libraries.  `counter` starts at 0 and is bumped once per guest, so a
 * guest's priority depends on nothing but how many guests came before it.
 */
static uint32_t treap_priority(uint64_t *counter)
{
    uint64_t z = (*counter += 0x9E3779B97F4A7C15ULL);

    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z = z ^ (z >> 31);

    return (uint32_t)(z >> 32);
}

/*
 * treap_merge: join two trees where every guest in `first` is seated
 * before every guest in `second`, and return the joined tree.
 *
 * The node with the higher priority wins the root.  If it comes from
 * `first`, its right subtree and all of `second` are merged and become
 * its new right subtree; the mirror image handles `second`.  The recursion
 * is as deep as the tree is tall (about 2*log2(guests)), not as deep as
 * there are guests.
 */
static guest_t *treap_merge(guest_t *first, guest_t *second)
{
    if (first == NULL) {
        return second;
    }
    if (second == NULL) {
        return first;
    }

    if (first->priority > second->priority) {
        first->right = treap_merge(first->right, second);
        recount(first);
        return first;
    }

    second->left = treap_merge(first, second->left);
    recount(second);
    return second;
}

/*
 * treap_remove_at: unlink the guest at 0-based position `position` of the
 * in-order walk.  The unlinked node comes back through `gone` (still with
 * its name, so the caller can print it and then free it), and the return
 * value is the tree without it.
 *
 * The walk is guided by the subtree counts, so it visits at most one node
 * per level.  When the guest is found, its left and right subtrees are
 * already a valid treap split -- everything on the left is seated before
 * everything on the right -- so merging the two replaces the guest in one
 * step.
 */
static guest_t *treap_remove_at(guest_t *root, uint32_t position, guest_t **gone)
{
    uint32_t before = seated_in(root->left);

    if (position < before) {
        root->left = treap_remove_at(root->left, position, gone);
    } else if (position > before) {
        /* Skip this node and its whole left subtree: -1 for the node
         * itself, and the subtraction is relative to the right subtree. */
        root->right = treap_remove_at(root->right, position - before - 1, gone);
    } else {
        *gone = root;
        return treap_merge(root->left, root->right);
    }

    recount(root);
    return root;
}

/*
 * read_guests: read one name per line from `in`, in seating order, and
 * build the treap.  `*count` is set to the number of guests read.
 *
 * Each name is copied into its node, so the node is that guest's one and
 * only allocation.  The merge at the end puts the new guest after every
 * guest already in the tree, which is exactly "the next seat".
 */
static guest_t *read_guests(FILE *in, uint32_t *count)
{
    /* Room for the longest name plus "\r\n" plus the NUL terminator. */
    char line[MAX_NAME + 4];
    uint64_t counter = 0;   /* seed of the priority generator */
    guest_t *root = NULL;

    while (fgets(line, sizeof line, in) != NULL) {
        size_t length = strlen(line);

        /*
         * Drop the line ending.  A line can end in "\n", or in "\r\n" from
         * a Windows editor, and the very last line can have neither or end
         * in a bare "\r".  All of those are trimmed here.
         */
        while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r')) {
            length = length - 1;
            line[length] = '\0';
        }

        if (length == 0) {
            continue;   /* an empty line is not a guest */
        }

        guest_t *node = malloc(sizeof *node + length + 1);
        if (node == NULL) {
            fprintf(stderr, "pie: out of memory\n");
            exit(EXIT_FAILURE);
        }

        node->left = NULL;
        node->right = NULL;
        node->priority = treap_priority(&counter);
        node->seated = 1;
        memcpy(node->name, line, length + 1);

        root = treap_merge(root, node);
        *count = *count + 1;
    }

    return root;
}

/*
 * parse_k: turn the command-line argument into the number k.  Accepts
 * digits only (no sign, no spaces, no empty string) and values from 1 to
 * MAX_K.  Returns 1 on success and stores the value in `*value`, otherwise
 * returns 0.
 */
static int parse_k(const char *text, unsigned long long *value)
{
    unsigned long long result = 0;
    size_t index;

    if (text[0] == '\0') {
        return 0;
    }

    for (index = 0; text[index] != '\0'; index = index + 1) {
        if (text[index] < '0' || text[index] > '9') {
            return 0;
        }

        result = result * 10 + (unsigned long long)(text[index] - '0');

        /* Bail out as soon as the number is out of range; this also means
         * the running value can never overflow. */
        if (result > MAX_K) {
            return 0;
        }
    }

    if (result < 1) {
        return 0;
    }

    *value = result;
    return 1;
}

int main(int argc, char **argv)
{
    unsigned long long k;
    unsigned long long step;
    uint32_t seated = 0;
    uint32_t holder = 0;
    guest_t *root;

    /* Exactly one argument, and it must be a k the problem defines. */
    if (argc != 2 || !parse_k(argv[1], &k)) {
        fputs("usage: ./pie k  (k >= 1)\n", stderr);
        return EXIT_FAILURE;
    }

    root = read_guests(stdin, &seated);

    if (root == NULL) {
        fputs("no guests: more pie for the cook.\n", stdout);
        return EXIT_SUCCESS;
    }

    /*
     * The pie starts with the guest at position 0 -- the first name in the
     * file -- and that guest counts 1.  Counting to k therefore reaches
     * position `holder + (k - 1)`, wrapped around the ring.
     *
     * Whole laps around the ring change nothing, so only (k - 1) modulo
     * the guests still seated matters.  That is what keeps k =
     * 2,000,000,000 as cheap as k = 1; without it the counting itself
     * would take hours on a big table.
     */
    step = k - 1;

    while (seated > 1) {
        uint32_t position = (uint32_t)((holder + step % seated) % seated);
        guest_t *gone = NULL;

        root = treap_remove_at(root, position, &gone);

        fputs("couch: ", stdout);
        fputs(gone->name, stdout);
        fputc('\n', stdout);
        free(gone);

        seated = seated - 1;

        /*
         * The guests after the one who left moved one position back, so
         * the guest now at `position` is the one who counts 1 next.  If
         * the guest who left was the last in the ring, the counting
         * wraps around to position 0.
         */
        if (position < seated) {
            holder = position;
        } else {
            holder = 0;
        }
    }

    fputs("last slice: ", stdout);
    fputs(root->name, stdout);
    fputc('\n', stdout);
    free(root);

    return EXIT_SUCCESS;
}
