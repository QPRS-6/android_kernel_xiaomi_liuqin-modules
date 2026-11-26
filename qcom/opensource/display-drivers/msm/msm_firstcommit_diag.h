/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __MSM_FIRSTCOMMIT_DIAG_H__
#define __MSM_FIRSTCOMMIT_DIAG_H__

#include <linux/atomic.h>

extern atomic_t msm_firstcommit_diag_armed;

/* Per-callsite boot budget: no reset knob, unbounded logging or ABI changes. */
static inline bool msm_firstcommit_diag_take(atomic_t *count)
{
	if (!atomic_read(&msm_firstcommit_diag_armed))
		return false;

	return atomic_add_unless(count, 1, 4);
}

#endif
