/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef NNN_CONFLICT_H
#define NNN_CONFLICT_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/stat.h>

enum cm_action { CM_CANCEL, CM_REPLACE, CM_MERGE, CM_SKIP };

struct ConflictItem {
	const char *src, *dst;
	struct stat source, target;
	bool moving, merge_allowed;
	size_t conflicts, completed, skipped;
};

struct Decision {
	enum cm_action action;
	bool apply_all;
};

struct cm_context {
	struct Decision (*decide)(const struct ConflictItem *, void *);
	bool (*interrupted)(void *);
	void *userdata;
	bool moving, cancelled;
	/* Policies are scoped by source/target type, never shared across operations. */
	enum cm_action policy[4][4];
	size_t conflicts, completed, skipped;
	int error;
	char error_path[4096];
};

/* 0: completed (possibly skipped), 1: cancelled, -1: error. */
int cm_transfer(struct cm_context *ctx, const char *source, const char *destination_dir);

#endif
