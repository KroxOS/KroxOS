/* Ghost layers: a program sees the whole tree and may change all of it, but every change stays in memory, in a tree of its own that
   is thrown away when its last process ends. Nothing is copied beforehand: a name is taken over when it is first looked up, and a
   page of a file when it is first written.
     folder   its names come from here, else from the folder below (under); a name that was removed is kept as an empty entry
     file     its pages come from here, else from the file below, as far as usz
     others   devices, sockets, /proc and the terminals are the real ones */
#include "k.h"
static bool real_only(Node *n) { u32 t = n->mode & S_FMT; return n->dyn || n->lookup || n->gen || n->ops || n->live || (t != S_DIR && t != S_REG && t != S_LNK); }
/* The file below may have grown while nothing was changed here. */
void shade_fresh(Node *n) { if (n->under && !n->own && (n->mode & S_FMT) == S_REG) { n->size = n->usz = n->under->size; n->mt = n->under->mt; n->base = n->under->base; n->basesz = n->under->basesz; } }
static Node *shade(Node *low) {
    if (real_only(low)) return node_get(low); Node *n = node_new(low->mode); n->uid = low->uid; n->gid = low->gid; n->at = low->at; n->mt = low->mt; n->ct = low->ct; n->ino = low->ino | 1ul << 40;
    if ((low->mode & S_FMT) == S_LNK) { n->link = kstrdup(low->link ? low->link : ""); n->size = low->size; return n; } n->under = node_get(low); if ((low->mode & S_FMT) == S_REG) shade_fresh(n); return n;
}
/* A name in a folder of the layer that is not known here yet. */
Node *shade_find(Node *d, const char *s, size_t n) {
    if (d->full) return NULL; Node *low = dir_find(d->under, s, n); if (!low) return NULL; Node *x = shade(low); char nm[256]; memcpy(nm, s, n); nm[n] = 0; extern void dent_quiet(Node *, const char *, Node *, bool); dent_quiet(d, nm, x, x == low); node_put(low); return x;
}
void dir_fill(Node *d) { if (!d->under || d->full) return; if (d->under->under) dir_fill(d->under); EACH(i, &d->under->kids) { Dent *e = OF(i, Dent, sib); if (!e->n) continue; Node *x = dir_find(d, e->name, strlen(e->name)); if (x) node_put(x); } d->full = true; }
Node *ghost_new(void) { Node *r = shade(cur->p->fs->root); r->parent = r; return r; }
/* Children first, without going deeper on the stack. */
void ghost_free(Node *r) {
    Node *at = r; for (int k = 0;; k++) { if (!(k & 255)) breathe(); if (lempty(&at->kids)) { if (at == r) break; Node *up = at->dent->dir; extern void dent_drop(Dent *); dent_drop(at->dent); at = up; continue; }
        Dent *e = OF(at->kids.n, Dent, sib); if (e->n && !e->through && (e->n->mode & S_FMT) == S_DIR && !lempty(&e->n->kids)) { at = e->n; continue; } extern void dent_drop(Dent *); dent_drop(e); }
    node_put(r);
}
/* ".." out of a real folder that is seen through the layer: back to the same place in the layer. */
Node *ghost_up(Node *n, Node *top) { if (n->under || n == top || real_only(n)) return n == root ? top : n; if (n == root) return top; char b[1024], *p = node_path(n, b, sizeof b); if (!p) return top; Node *at = node_get(top); while (*p) { while (*p == '/') p++; size_t l = 0; while (p[l] && p[l] != '/') l++; if (!l) break; Node *x = dir_find(at, p, l); node_put(at); if (!x) return top; at = x; p += l; } at->ref--; return at; }
