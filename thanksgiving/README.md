# thanksgiving — who gets the last slice of pie

The guests live in an **implicit treap**: a binary tree whose in-order walk is
the seating order, where every node also counts the guests still seated in its
subtree, so "the guest at position *j*" is one walk down from the root and
removing them costs about log₂(guests) steps no matter how large k is (whole
laps are skipped with `(k - 1) mod seated`). I optimized for **time**, which
costs 24 bytes of tree bookkeeping per guest on top of the name (1,000,000
guests run in roughly 2.5 s and 48 MB, one `malloc` per guest); what I gave up
is the leanest possible memory — a singly linked circle needs about a third of
that, but it has to walk up to k seats per slice, which is hopeless at
k = 2,000,000,000.
