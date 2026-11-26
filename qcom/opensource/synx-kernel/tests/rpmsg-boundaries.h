/* SPDX-License-Identifier: GPL-2.0-only */
/* HOST-ONLY checked transport boundaries, no actual RPMSG connection. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint32_t u32;
typedef uint64_t u64;
#define GFP_KERNEL 0
#define IPCC_CLIENT_CDSP 6
#define __rcu
#define pr_info(...) ((void)0)
#define dev_info(...) ((void)0)
#define IS_ERR_OR_NULL(p) (!(p) || (uintptr_t)(p) >= (uintptr_t)-4095)
struct mutex { bool held; };
typedef int spinlock_t;
void mutex_lock(struct mutex *m) { assert(!m->held); m->held=true; }
void mutex_unlock(struct mutex *m) { assert(m->held); m->held=false; }
#define lockdep_is_held(m) ((m)->held)
static unsigned allocations;
static bool fail_allocation;
void *host_alloc(size_t size)
{ if (fail_allocation) return NULL; void *p=calloc(1,size); assert(p); allocations++; return p; }
#define kzalloc(s,g) host_alloc(s)
void kfree(void *p) { assert(p && allocations); free(p); allocations--; }
#define rcu_access_pointer(p) (p)
#define rcu_assign_pointer(p,v) ((p)=(v))
#define RCU_INIT_POINTER(p,v) ((p)=(v))
#define rcu_dereference_protected(p,c) (assert(c),(p))
static unsigned readers, sync_calls;
int srcu_read_lock(int *srcu) { assert(srcu); readers++; return 0; }
void srcu_read_unlock(int *srcu,int idx) { assert(srcu && idx==0 && readers); readers--; }
#define srcu_dereference(p,s) (assert((s) && readers),(p))
void synchronize_srcu(int *srcu) { assert(srcu && !readers); sync_calls++; }
struct rpmsg_endpoint { unsigned id; };
struct rpmsg_device { struct rpmsg_endpoint *ept; int dev; };
static struct rpmsg_endpoint endpoint={42};
static unsigned sends, trysends;
static int send_result;
static u64 sent;
int rpmsg_send(struct rpmsg_endpoint *ept,void *data,int len)
{ assert(ept==&endpoint && data && len==8); sends++; memcpy(&sent,data,8); return send_result; }
int rpmsg_trysend(struct rpmsg_endpoint *ept,void *data,int len)
{ assert(ept==&endpoint && data && len==8); trysends++; memcpy(&sent,data,8); return send_result; }
