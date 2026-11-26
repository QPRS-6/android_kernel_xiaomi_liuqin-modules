/* SPDX-License-Identifier: GPL-2.0-only */
/* HOST-ONLY checked kernel boundaries. Not a driver, transport or runtime test. */
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;
typedef uint64_t u64;
typedef int32_t __s32;
typedef uint32_t __u32;
typedef uint64_t __u64;
#define IS_REACHABLE(x) (x)
#define CONFIG_MSM_GLOBAL_SYNX 1
#define CONFIG_MSM_GLOBAL_SYNX_V2 0
#define GFP_KERNEL 0
#define GFP_ATOMIC 1
#define THIS_MODULE ((void *)1)
#define IPCC_CLIENT_CDSP 6
#define MAX_ERRNO 4095
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define container_of(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
#define pr_err(...) ((void)0)
#define pr_info(...) ((void)0)
#define pr_warn(...) ((void)0)
#define pr_debug(...) ((void)0)
#define BIT(n) (1UL << (n))
struct mutex { unsigned held; };
typedef struct { unsigned held; } spinlock_t;
void mutex_init(struct mutex *m) { m->held = 0; }
void mutex_lock(struct mutex *m) { assert(!m->held); m->held = 1; }
void mutex_unlock(struct mutex *m) { assert(m->held); m->held = 0; }
void mutex_destroy(struct mutex *m) { assert(!m->held); }
void spin_lock_init(spinlock_t *s) { s->held = 0; }
void spin_lock_bh(spinlock_t *s) { assert(!s->held); s->held = 1; }
void spin_unlock_bh(spinlock_t *s) { assert(s->held); s->held = 0; }
#define spin_lock_irqsave(s,f) do { (f) = 0; spin_lock_bh(s); } while (0)
#define spin_unlock_irqrestore(s,f) do { (void)(f); spin_unlock_bh(s); } while (0)
void cond_resched(void) {}
struct kref { unsigned refs; };
void kref_init(struct kref *r) { r->refs = 1; }
unsigned kref_read(const struct kref *r) { return r->refs; }
void kref_get(struct kref *r) { assert(r->refs && r->refs < UINT_MAX); r->refs++; }
bool kref_get_unless_zero(struct kref *r) { if (!r->refs) return false; kref_get(r); return true; }
int kref_put(struct kref *r, void (*release)(struct kref *))
{ assert(r->refs); if (--r->refs) return 0; release(r); return 1; }
static unsigned module_refs;
bool try_module_get(void *m) { assert(m == THIS_MODULE); module_refs++; return true; }
void __module_get(void *m) { assert(try_module_get(m)); }
void module_put(void *m) { assert(m == THIS_MODULE && module_refs); module_refs--; }
static unsigned alloc_calls, live_allocs, fail_alloc_at;
void *host_alloc(size_t n, size_t size)
{
    alloc_calls++;
    if (fail_alloc_at && alloc_calls == fail_alloc_at) return NULL;
    void *p = calloc(n, size); assert(p); live_allocs++; return p;
}
#define kzalloc(n,g) host_alloc(1,n)
#define kcalloc(n,s,g) host_alloc(n,s)
#define vzalloc(n) host_alloc(1,n)
void kfree(void *p) { if (p) { assert(live_allocs); live_allocs--; free(p); } }
#define vfree kfree
size_t strlcpy(char *d, const char *s, size_t n)
{ size_t len = strlen(s); if (n) { size_t k = len < n - 1 ? len : n - 1; memcpy(d,s,k); d[k] = 0; } return len; }
static u32 rng = 0x51769327;
u32 get_random_u32(void) { rng = rng * 1664525U + 1013904223U; return rng; }
void get_random_bytes(void *p, size_t n)
{ u32 value = get_random_u32(); assert(n <= sizeof(value)); memcpy(p, &value, n); }
struct task_struct { int pid; } host_current = { 42 };
#define current (&host_current)
#define DECLARE_BITMAP(n,s) unsigned long n[((s) + 63) / 64]
bool test_and_set_bit(unsigned n, unsigned long *b)
{ bool old = !!(b[n / 64] & BIT(n % 64)); b[n / 64] |= BIT(n % 64); return old; }
void set_bit(unsigned n, unsigned long *b) { (void)test_and_set_bit(n,b); }
void clear_bit(unsigned n, unsigned long *b) { b[n / 64] &= ~BIT(n % 64); }
long find_first_zero_bit(unsigned long *b, unsigned size)
{ for (unsigned n=0; n<size; n++) if (!(b[n / 64] & BIT(n % 64))) return n; return size; }
struct list_head { struct list_head *next, *prev; };
void INIT_LIST_HEAD(struct list_head *h) { h->next = h->prev = h; }
bool list_empty(const struct list_head *h) { return h->next == h; }
void list_add(struct list_head *n, struct list_head *h)
{ n->next = h->next; n->prev = h; h->next->prev = n; h->next = n; }
void list_add_tail(struct list_head *n, struct list_head *h) { list_add(n,h->prev); }
void list_del(struct list_head *n) { n->next->prev = n->prev; n->prev->next = n->next; }
void list_del_init(struct list_head *n) { list_del(n); INIT_LIST_HEAD(n); }
#define list_for_each_entry_safe(p,t,h,m) \
    for ((p)=container_of((h)->next,__typeof__(*(p)),m), \
         (t)=container_of((p)->m.next,__typeof__(*(p)),m); \
         &(p)->m != (h); (p)=(t),(t)=container_of((t)->m.next,__typeof__(*(t)),m))
struct hlist_node { struct hlist_node *next, **pprev; };
struct hlist_head { struct hlist_node *first; };
#define DECLARE_HASHTABLE(n,b) struct hlist_head n[1U << (b)]
#define hash_init(t) memset((t),0,sizeof(t))
void host_hash_add(struct hlist_head *h, struct hlist_node *n)
{ n->next=h->first; if (n->next) n->next->pprev=&n->next; h->first=n; n->pprev=&h->first; }
#define hash_add(t,n,k) host_hash_add(&(t)[(u32)(k) % ARRAY_SIZE(t)],n)
void hash_del(struct hlist_node *n)
{ assert(n->pprev); *n->pprev=n->next; if (n->next) n->next->pprev=n->pprev; n->next=NULL; n->pprev=NULL; }
#define hash_for_each_possible(t,p,m,k) \
    for (struct hlist_node *hn=(t)[(u32)(k) % ARRAY_SIZE(t)].first; \
         hn && ((p)=container_of(hn,__typeof__(*(p)),m),1); hn=hn->next)
#define hash_for_each_safe(t,b,tmp,p,m) \
    for ((b)=0; (b)<(int)ARRAY_SIZE(t); (b)++) \
        for (struct hlist_node *hn=(t)[b].first; \
             hn && ((p)=container_of(hn,__typeof__(*(p)),m),(tmp)=hn->next,1); hn=(tmp))
struct work_struct { void (*fn)(struct work_struct *); bool pending; };
struct workqueue_struct { unsigned dummy; } host_queue;
static struct work_struct *pending_work[4096];
static unsigned queued;
#define INIT_WORK(w,f) do { (w)->fn=(f); (w)->pending=false; } while (0)
bool queue_work(struct workqueue_struct *q, struct work_struct *w)
{
    assert(q == &host_queue && w->fn);
    if (w->pending) return false;
    assert(queued < ARRAY_SIZE(pending_work)); w->pending=true; pending_work[queued++]=w; return true;
}
void drain_work(void)
{
    while (queued) {
        struct work_struct *w=pending_work[0];
        memmove(pending_work,pending_work+1,(--queued)*sizeof(*pending_work));
        assert(w->pending); w->pending=false; w->fn(w);
    }
}
typedef unsigned wait_queue_head_t;
void init_waitqueue_head(wait_queue_head_t *q) { *q=0; }
void wake_up_all(wait_queue_head_t *q) { (*q)++; }
struct cdev { unsigned dummy; };
struct device;
struct class;
struct dentry;
struct dma_fence;
struct dma_fence_cb { struct list_head node; void (*func)(struct dma_fence *, struct dma_fence_cb *); };
struct dma_fence_ops {
    long (*wait)(struct dma_fence *,bool,long);
    bool (*enable_signaling)(struct dma_fence *);
    const char *(*get_driver_name)(struct dma_fence *);
    const char *(*get_timeline_name)(struct dma_fence *);
    void (*release)(struct dma_fence *);
};
struct dma_fence {
    spinlock_t *lock;
    struct kref refcount;
    const struct dma_fence_ops *ops;
    struct list_head callbacks;
    bool signaled;
    int error;
    u64 context, seqno;
};
struct dma_fence_array { struct dma_fence base; unsigned num_fences; struct dma_fence **fences; };
struct dma_fence_array *to_dma_fence_array(struct dma_fence *f) { return (void *)f; }
bool dma_fence_is_array(struct dma_fence *f) { (void)f; return false; }
u64 dma_fence_context_alloc(unsigned n) { static u64 ctx=1; u64 old=ctx; assert(n); ctx+=n; return old; }
void dma_fence_init(struct dma_fence *f, struct dma_fence_ops *ops, spinlock_t *lock, u64 ctx, u64 seq)
{ assert(f && ops && lock); f->ops=ops; f->lock=lock; f->context=ctx; f->seqno=seq; kref_init(&f->refcount); INIT_LIST_HEAD(&f->callbacks); }
void dma_fence_free(struct dma_fence *f) { kfree(f); }
void host_fence_release(struct kref *r)
{ struct dma_fence *f=container_of(r,struct dma_fence,refcount); assert(list_empty(&f->callbacks)); f->ops->release(f); }
void dma_fence_put(struct dma_fence *f) { if (f) kref_put(&f->refcount,host_fence_release); }
struct dma_fence *dma_fence_get(struct dma_fence *f) { if (f) kref_get(&f->refcount); return f; }
int dma_fence_add_callback(struct dma_fence *f,struct dma_fence_cb *cb,void (*fn)(struct dma_fence *,struct dma_fence_cb *))
{ if (f->signaled) return -ENOENT; cb->func=fn; list_add_tail(&cb->node,&f->callbacks); return 0; }
bool dma_fence_remove_callback(struct dma_fence *f,struct dma_fence_cb *cb)
{
    struct dma_fence_cb *p,*tmp;
    list_for_each_entry_safe(p,tmp,&f->callbacks,node) if (p==cb) { list_del_init(&p->node); return true; }
    return false;
}
int dma_fence_get_status(struct dma_fence *f) { return !f->signaled ? 0 : f->error ? f->error : 1; }
int dma_fence_get_status_locked(struct dma_fence *f) { assert(f->lock->held); return dma_fence_get_status(f); }
void dma_fence_set_error(struct dma_fence *f,int error)
{ assert(f->lock->held && !f->signaled && error<0 && error>=-MAX_ERRNO); f->error=error; }
int dma_fence_signal_locked(struct dma_fence *f)
{
    assert(f->lock->held); if (f->signaled) return -EINVAL; f->signaled=true;
    struct dma_fence_cb *p,*tmp;
    list_for_each_entry_safe(p,tmp,&f->callbacks,node) { list_del_init(&p->node); p->func(f,p); }
    return 0;
}
void dma_fence_enable_sw_signaling(struct dma_fence *f) { assert(f && f->ops->enable_signaling(f)); }
static long injected_wait=LONG_MAX;
static unsigned wait_calls;
static unsigned long waited_jiffies;
long msecs_to_jiffies(u64 ms) { return ms > INT_MAX ? INT_MAX : (long)ms; }
long dma_fence_wait_timeout(struct dma_fence *f,bool intr,long timeout)
{ assert(!intr); wait_calls++; waited_jiffies=timeout; return injected_wait!=LONG_MAX ? injected_wait : f->signaled ? 1 : 0; }
long dma_fence_default_wait(struct dma_fence *f,bool intr,long timeout)
{ return dma_fence_wait_timeout(f,intr,timeout); }
static unsigned ipc_calls;
static int ipc_result;
static u64 ipc_last;
int ipc_lite_msg_send(int32_t client,u64 data,int wait)
{ assert(client==IPCC_CLIENT_CDSP && wait==1); ipc_calls++; ipc_last=data; return ipc_result; }
