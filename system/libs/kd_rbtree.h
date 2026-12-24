// SPDX-License-Identifier: MIT
/*
 * Project Ariel - an intrusive, augmented red-black tree for kernel_direct.c's tables (header only).
 *
 * Why: the direct-memory tables (g_blocks, g_maps, g_resv) are linear arrays; at about 10,000 live
 * entries and 5,000-10,000 calls a second (titles D and E) each call costs 60-110 us under the
 * memory lock. The decided design (sdk/PROPOSAL-direct-memory-pool.md, note of 2026-12-02, S2) is
 * FreeBSD's vm_map shape: the entries ordered by address in a binary tree, each node carrying the
 * free gap before it and the largest such gap in its subtree (max_free), so a first fit descends
 * left first and skips every subtree whose max_free is too small. The PS5's own allocator
 * structure is not documented anywhere we have; this is the FreeBSD kernel's (the PS5's base).
 *
 * Deviation from FreeBSD: vm_map balances by splaying (every lookup rotates the found entry to the
 * root: amortised O(log n), a single walk can be O(n), and a lookup writes the tree). This tree is
 * red-black: every operation is worst-case O(log n) (height <= 2 log2(n + 1)) and the read-only
 * calls (first, last, next, prev, the bounds, a caller's descent) never write a node.
 *
 * Intrusive: a struct kd_rb_node is embedded in the caller's entry (container_of style); the tree
 * never allocates (the entries come from the caller's fixed pools), never compares (the caller
 * descends with its own comparisons and links at the place it found) and knows nothing of the
 * augmented fields (the caller's callback computes them).
 *
 * Inserting (the caller's descent, then the link):
 *
 *	struct kd_rb_node **link = &root->node, *parent = NULL;
 *	while (*link) {
 *		parent = *link;
 *		link = key < KEY(parent) ? &parent->left : &parent->right;
 *	}
 *	kd_rb_insert(root, &e->rb, parent, link, aug);
 *
 * THE AUGMENTATION CONTRACT. aug(n) recomputes n's augmented fields from n's own fields and the
 * augmented fields of n->left and n->right (either may be NULL); it reads nothing else (not the
 * parent, not a neighbour), writes only n's augmented fields, and never touches the tree's links
 * or colours. The tree re-runs aug, bottom up, on every node whose subtree changed:
 *   - kd_rb_insert: the new node (after the link) and every ancestor up to the root, before any
 *     rotation;
 *   - kd_rb_erase: the lowest node whose children changed and every ancestor up to the root,
 *     before any rotation: the removed node's parent when it had at most one child; with two
 *     children its successor y takes its place, so the walk starts at y itself when y was the
 *     node's right child, else at y's old parent (whose left child changed), which passes through
 *     y in its new place;
 *   - every rotation, in insert's and erase's fixup: the node that went down, then the node that
 *     came up (the subtree of the rotated pair holds the same entries, so the ancestors stay
 *     right);
 *   - kd_rb_aug_path(n): n and every ancestor up to the root, for the caller.
 * Recolouring never runs aug (colour is not an input). So: if every node was right before the
 * call, every node is right after it. What the tree cannot know is the caller's job: when the
 * caller changes a field that is an input of aug (an entry's own gap, its end) on a node already
 * in the tree, it calls kd_rb_aug_path on that node. An augmented field that depends on a
 * neighbour (FreeBSD's gap to the predecessor) is such an own field: an insert or erase changes
 * the successor's gap, so the caller sets it and calls kd_rb_aug_path(successor) after the insert
 * or erase. aug may be NULL (no augmentation).
 *
 * A caller that keys a node by a field must not change that field while the node is in the tree
 * (erase, change, insert again). Not thread safe: the caller locks.
 *
 * KD_RB_VISIT(n), if the includer defines it before the include, is evaluated on each node the
 * tree's own loops step through (descents, the fixup climbs, next / prev); aug calls are not
 * counted there. test_rbtree.c counts visits with it; by default it is empty.
 *
 * Header only (static inline: an includer that uses a few calls gets no unused-function warning);
 * kernel_direct.c is built into several programs; the test includes it too.
 *
 * KD_RB_MUTATION (test_rbtree.c's controls only, never in a real build): 1 no augment after a
 * rotation, 2 erase's successor case starting the augment walk at the successor, 3 the uncle's
 * recolour skipped in insert, 5 no augment walk when the successor is the erased node's right
 * child, 6 a rotation augmenting the upper node before the lower, 7 insert augmenting the whole
 * tree (right answers, O(n)). 4 is in the test (its first fit).
 */
#ifndef ARIEL_KD_RBTREE_H
#define ARIEL_KD_RBTREE_H

#include <stddef.h>

#ifndef KD_RB_VISIT
#define KD_RB_VISIT(n) ((void)0)
#endif

struct kd_rb_node {
	struct kd_rb_node *parent, *left, *right;
	unsigned char red;          /* 1 red, 0 black */
};

struct kd_rb_root {
	struct kd_rb_node *node;    /* NULL: empty */
};

typedef void (*kd_rb_aug_fn)(struct kd_rb_node *n);

/* the entry that embeds node n as its member `member` */
#define kd_rb_entry(n, type, member) ((type *)((char *)(n) - offsetof(type, member)))

/* ---- rotations: x goes down, its child y comes up; then aug(x), aug(y) ---- */

static inline void kd_rb_replace_child(struct kd_rb_root *root, struct kd_rb_node *parent,
				       struct kd_rb_node *old, struct kd_rb_node *repl)
{
	if (!parent)
		root->node = repl;
	else if (parent->left == old)
		parent->left = repl;
	else
		parent->right = repl;
}

static inline void kd_rb_rotate_left(struct kd_rb_root *root, struct kd_rb_node *x, kd_rb_aug_fn aug)
{
	struct kd_rb_node *y = x->right;
	x->right = y->left;
	if (y->left)
		y->left->parent = x;
	y->parent = x->parent;
	kd_rb_replace_child(root, x->parent, x, y);
	y->left = x;
	x->parent = y;
#if KD_RB_MUTATION == 6                 /* control 6: the upper node first (from the lower's old fields) */
	if (aug) {
		aug(y);
		aug(x);
	}
#elif KD_RB_MUTATION != 1               /* control 1: the augment not re-run after a rotation */
	if (aug) {
		aug(x);
		aug(y);
	}
#endif
}

static inline void kd_rb_rotate_right(struct kd_rb_root *root, struct kd_rb_node *x, kd_rb_aug_fn aug)
{
	struct kd_rb_node *y = x->left;
	x->left = y->right;
	if (y->right)
		y->right->parent = x;
	y->parent = x->parent;
	kd_rb_replace_child(root, x->parent, x, y);
	y->right = x;
	x->parent = y;
#if KD_RB_MUTATION == 6
	if (aug) {
		aug(y);
		aug(x);
	}
#elif KD_RB_MUTATION != 1
	if (aug) {
		aug(x);
		aug(y);
	}
#endif
}

/* aug on n and every ancestor up to the root (n may be NULL: nothing) */
static inline void kd_rb_aug_path(struct kd_rb_node *n, kd_rb_aug_fn aug)
{
	if (!aug)
		return;
	for (; n; n = n->parent)
		aug(n);
}

#if KD_RB_MUTATION == 7
/* control 7: every node of the subtree, bottom up (the right fields, at O(n) a call) */
static inline void kd_rb_aug_all(struct kd_rb_node *n, kd_rb_aug_fn aug)
{
	if (!n)
		return;
	kd_rb_aug_all(n->left, aug);
	kd_rb_aug_all(n->right, aug);
	aug(n);
}
#endif

/* ---- insert: link n at *link under parent (the place the caller's descent ended), then balance ---- */

static inline void kd_rb_insert(struct kd_rb_root *root, struct kd_rb_node *n, struct kd_rb_node *parent,
			 struct kd_rb_node **link, kd_rb_aug_fn aug)
{
	n->parent = parent;
	n->left = n->right = NULL;
	n->red = 1;
	*link = n;
#if KD_RB_MUTATION == 7
	if (aug) {
		struct kd_rb_node *top = n;
		while (top->parent)
			top = top->parent;
		kd_rb_aug_all(top, aug);
	}
#else
	kd_rb_aug_path(n, aug);
#endif

	struct kd_rb_node *p;
	while ((p = n->parent) && p->red) {
		struct kd_rb_node *g = p->parent;   /* p is red, so not the root: g exists */
		KD_RB_VISIT(g);
		if (p == g->left) {
			struct kd_rb_node *u = g->right;
			if (u && u->red) {
				p->red = 0;
#if KD_RB_MUTATION != 3                    /* control 3: a recolour skipped (the uncle stays red) */
				u->red = 0;
#endif
				g->red = 1;
				n = g;
				continue;
			}
			if (n == p->right) {
				kd_rb_rotate_left(root, p, aug);
				n = p;
				p = n->parent;
			}
			p->red = 0;
			g->red = 1;
			kd_rb_rotate_right(root, g, aug);
		} else {
			struct kd_rb_node *u = g->left;
			if (u && u->red) {
				p->red = 0;
				u->red = 0;
				g->red = 1;
				n = g;
				continue;
			}
			if (n == p->left) {
				kd_rb_rotate_right(root, p, aug);
				n = p;
				p = n->parent;
			}
			p->red = 0;
			g->red = 1;
			kd_rb_rotate_left(root, g, aug);
		}
	}
	root->node->red = 0;
}

/* ---- navigation (read only) ---- */

static inline struct kd_rb_node *kd_rb_first(const struct kd_rb_root *root)
{
	struct kd_rb_node *n = root->node;
	if (n)
		while (n->left) {
			KD_RB_VISIT(n);
			n = n->left;
		}
	return n;
}

static inline struct kd_rb_node *kd_rb_last(const struct kd_rb_root *root)
{
	struct kd_rb_node *n = root->node;
	if (n)
		while (n->right) {
			KD_RB_VISIT(n);
			n = n->right;
		}
	return n;
}

static inline struct kd_rb_node *kd_rb_next(const struct kd_rb_node *n)
{
	if (n->right) {
		n = n->right;
		while (n->left) {
			KD_RB_VISIT(n);
			n = n->left;
		}
		return (struct kd_rb_node *)n;
	}
	struct kd_rb_node *p;
	while ((p = n->parent) && n == p->right) {
		KD_RB_VISIT(p);
		n = p;
	}
	return p;
}

static inline struct kd_rb_node *kd_rb_prev(const struct kd_rb_node *n)
{
	if (n->left) {
		n = n->left;
		while (n->right) {
			KD_RB_VISIT(n);
			n = n->right;
		}
		return (struct kd_rb_node *)n;
	}
	struct kd_rb_node *p;
	while ((p = n->parent) && n == p->left) {
		KD_RB_VISIT(p);
		n = p;
	}
	return p;
}

/* cmp(n, key) < 0, 0, > 0: n's key below, equal to, above key (the caller's order). */
typedef int (*kd_rb_cmp_fn)(const struct kd_rb_node *n, const void *key);

/* the first node whose key is >= key, or NULL */
static inline struct kd_rb_node *kd_rb_lower_bound(const struct kd_rb_root *root, const void *key,
						    kd_rb_cmp_fn cmp)
{
	struct kd_rb_node *n = root->node, *best = NULL;
	while (n) {
		KD_RB_VISIT(n);
		if (cmp(n, key) >= 0) {
			best = n;
			n = n->left;
		} else {
			n = n->right;
		}
	}
	return best;
}

/* the last node whose key is <= key, or NULL (an address lookup: the entry starting at or below) */
static inline struct kd_rb_node *kd_rb_floor(const struct kd_rb_root *root, const void *key,
					      kd_rb_cmp_fn cmp)
{
	struct kd_rb_node *n = root->node, *best = NULL;
	while (n) {
		KD_RB_VISIT(n);
		if (cmp(n, key) <= 0) {
			best = n;
			n = n->right;
		} else {
			n = n->left;
		}
	}
	return best;
}

/* ---- erase ---- */

static inline void kd_rb_erase_fixup(struct kd_rb_root *root, struct kd_rb_node *x, struct kd_rb_node *xp,
			      kd_rb_aug_fn aug)
{
	/* x (maybe NULL) carries an extra black; xp is its parent */
	while (x != root->node && (!x || !x->red)) {
		KD_RB_VISIT(xp);
		if (x == xp->left) {
			struct kd_rb_node *w = xp->right;  /* exists: x's side is a black short */
			if (w->red) {
				w->red = 0;
				xp->red = 1;
				kd_rb_rotate_left(root, xp, aug);
				w = xp->right;
			}
			if ((!w->left || !w->left->red) && (!w->right || !w->right->red)) {
				w->red = 1;
				x = xp;
				xp = x->parent;
			} else {
				if (!w->right || !w->right->red) {
					w->left->red = 0;
					w->red = 1;
					kd_rb_rotate_right(root, w, aug);
					w = xp->right;
				}
				w->red = xp->red;
				xp->red = 0;
				w->right->red = 0;
				kd_rb_rotate_left(root, xp, aug);
				x = root->node;
				break;
			}
		} else {
			struct kd_rb_node *w = xp->left;
			if (w->red) {
				w->red = 0;
				xp->red = 1;
				kd_rb_rotate_right(root, xp, aug);
				w = xp->left;
			}
			if ((!w->left || !w->left->red) && (!w->right || !w->right->red)) {
				w->red = 1;
				x = xp;
				xp = x->parent;
			} else {
				if (!w->left || !w->left->red) {
					w->right->red = 0;
					w->red = 1;
					kd_rb_rotate_left(root, w, aug);
					w = xp->left;
				}
				w->red = xp->red;
				xp->red = 0;
				w->left->red = 0;
				kd_rb_rotate_right(root, xp, aug);
				x = root->node;
				break;
			}
		}
	}
	if (x)
		x->red = 0;
}

/* removes n from the tree; n's links are left stale (the caller may reuse n) */
static inline void kd_rb_erase(struct kd_rb_root *root, struct kd_rb_node *n, kd_rb_aug_fn aug)
{
	struct kd_rb_node *x, *xp, *from;
	unsigned char removed_red;

	if (!n->left || !n->right) {
		x = n->left ? n->left : n->right;
		xp = n->parent;
		if (x)
			x->parent = xp;
		kd_rb_replace_child(root, xp, n, x);
		removed_red = n->red;
		from = xp;
	} else {
		/* two children: the successor y (the leftmost of the right subtree) takes n's place */
		struct kd_rb_node *y = n->right;
		while (y->left) {
			KD_RB_VISIT(y);
			y = y->left;
		}
		removed_red = y->red;
		x = y->right;
		if (y->parent == n) {
			xp = y;
#if KD_RB_MUTATION == 5                 /* control 5: no walk when y was n's right child */
			from = NULL;
#else
			from = y;
#endif
		} else {
			xp = y->parent;
			xp->left = x;
			if (x)
				x->parent = xp;
			y->right = n->right;
			n->right->parent = y;
#if KD_RB_MUTATION == 2                    /* control 2: the old successor's path not re-augmented */
			from = y;
#else
			from = xp;              /* y's old parent: up through y in n's place */
#endif
		}
		y->left = n->left;
		n->left->parent = y;
		y->parent = n->parent;
		kd_rb_replace_child(root, n->parent, n, y);
		y->red = n->red;
	}
	kd_rb_aug_path(from, aug);
	if (!removed_red)
		kd_rb_erase_fixup(root, x, xp, aug);
}

#endif
