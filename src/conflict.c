/* SPDX-License-Identifier: BSD-2-Clause */
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
#if !defined(_POSIX_C_SOURCE) || _POSIX_C_SOURCE < 200809L
#undef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#if !defined(_XOPEN_SOURCE) || _XOPEN_SOURCE < 700
#undef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#include "conflict.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#define CM_DEPTH_MAX 128

static int cm_fail(struct cm_context *ctx, const char *path)
{
	ctx->error = errno ? errno : EIO;
	snprintf(ctx->error_path, sizeof(ctx->error_path), "%s", path);
	return -1;
}

static bool cm_stop(struct cm_context *ctx)
{
	if (ctx->interrupted && ctx->interrupted(ctx->userdata))
		ctx->cancelled = true;
	return ctx->cancelled;
}

static char *cm_strdup(const char *text)
{
	char *copy = strdup(text);
	if (!copy)
		errno = ENOMEM;
	return copy;
}

static char *cm_join(const char *parent, const char *name)
{
	size_t a = strlen(parent), b = strlen(name);
	char *path = malloc(a + b + 2);

	if (path)
		snprintf(path, a + b + 2, "%s/%s", parent, name);
	else
		errno = ENOMEM;
	return path;
}

static int cm_kind(mode_t mode)
{
	return S_ISDIR(mode) ? 0 : S_ISREG(mode) ? 1 : S_ISLNK(mode) ? 2 : 3;
}

static bool cm_same(const struct stat *a, const struct stat *b)
{
	return a->st_dev == b->st_dev && a->st_ino == b->st_ino;
}

static bool cm_unchanged(const struct stat *a, const struct stat *b)
{
#ifdef __APPLE__
	bool times = a->st_mtimespec.tv_nsec == b->st_mtimespec.tv_nsec
		     && a->st_ctimespec.tv_nsec == b->st_ctimespec.tv_nsec;
#else
	bool times = a->st_mtim.tv_nsec == b->st_mtim.tv_nsec
		     && a->st_ctim.tv_nsec == b->st_ctim.tv_nsec;
#endif
	return cm_same(a, b) && a->st_mode == b->st_mode && a->st_size == b->st_size
	       && a->st_mtime == b->st_mtime && a->st_ctime == b->st_ctime && times;
}

static int cm_revalidate(const char *path, const struct stat *snapshot, bool existed)
{
	struct stat now;
	int ret = lstat(path, &now);

	if (!existed && ret < 0 && errno == ENOENT)
		return 0;
	if (existed && ret == 0 && cm_unchanged(snapshot, &now))
		return 0;
	errno = EAGAIN;
	return -1;
}

/* Only called for private staging trees or explicitly replaced/moved entries.
 * lstat means a symlink is unlinked; its referent is never traversed. */
/* NOLINTNEXTLINE(misc-no-recursion): Traversal depth is bounded by CM_DEPTH_MAX. */
static int cm_remove(const char *path, unsigned int depth, bool private_tree)
{
	struct stat sb;
	int ret = 0;

	if (depth > CM_DEPTH_MAX) {
		errno = ELOOP;
		return -1;
	}
	if (lstat(path, &sb) < 0)
		return -1;
	if (!S_ISDIR(sb.st_mode))
		return unlink(path);
	if (private_tree && chmod(path, (sb.st_mode & 0777) | 0700) < 0)
		return -1;
	DIR *dir = opendir(path);
	if (!dir)
		return -1;
	struct dirent *entry;
	for (;;) {
		errno = 0;
		entry = readdir(dir);
		if (!entry) {
			if (errno)
				ret = -1;
			break;
		}
		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
			continue;
		char *child = cm_join(path, entry->d_name);
		if (!child || cm_remove(child, depth + 1, private_tree) < 0)
			ret = -1;
		free(child);
		if (ret)
			break;
	}
	int saved = errno;
	closedir(dir);
	if (!ret)
		return rmdir(path);
	errno = saved;
	return ret;
}

static int cm_metadata(const char *path, const struct stat *sb, bool symlink)
{
#ifdef __APPLE__
	struct timespec times[2] = {sb->st_atimespec, sb->st_mtimespec};
#else
	struct timespec times[2] = {sb->st_atim, sb->st_mtim};
#endif
	/* Never propagate setuid/setgid bits to a newly owned copy. */
	if (!symlink && chmod(path, sb->st_mode & 0777) < 0)
		return -1;
	return utimensat(AT_FDCWD, path, times, symlink ? AT_SYMLINK_NOFOLLOW : 0);
}

/* Copy to a private, absent staging path. No shell parsing or symlink following. */
/* NOLINTNEXTLINE(misc-no-recursion): Traversal depth is bounded by CM_DEPTH_MAX. */
static int cm_copy(struct cm_context *ctx, const char *src, const char *dst, unsigned int depth)
{
	struct stat sb, after;
	int ret = -1;

	if (cm_stop(ctx)) {
		errno = ECANCELED;
		return -1;
	}
	if (depth > CM_DEPTH_MAX) {
		errno = ELOOP;
		return -1;
	}
	if (lstat(src, &sb) < 0)
		return -1;
	if (ctx->moving && S_ISDIR(sb.st_mode) && access(src, R_OK | W_OK | X_OK) < 0)
		return -1;
	if (S_ISREG(sb.st_mode)) {
		int input = open(src, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
		if (input < 0)
			return -1;
		if (fstat(input, &after) < 0 || !cm_unchanged(&sb, &after)) {
			close(input);
			errno = EAGAIN;
			return -1;
		}
		int output = open(dst, O_WRONLY | O_CREAT | O_EXCL, 0600);
		if (output >= 0) {
			char buffer[65536];
			ssize_t bytes;
			ret = 0;
			for (;;) {
				if (cm_stop(ctx)) {
					errno = ECANCELED;
					ret = -1;
					break;
				}
				bytes = read(input, buffer, sizeof(buffer));
				if (bytes < 0 && errno == EINTR)
					continue;
				if (bytes <= 0) {
					if (bytes < 0)
						ret = -1;
					break;
				}
				for (ssize_t written = 0; written < bytes;) {
					ssize_t count = write(output, buffer + written, (size_t)(bytes - written));
					if (count < 0 && errno == EINTR)
						continue;
					if (count <= 0) {
						ret = -1;
						break;
					}
					written += count;
				}
				if (ret)
					break;
			}
			if (!ret && fsync(output) < 0)
				ret = -1;
			int saved = errno;
			if (close(output) < 0 && !ret) {
				ret = -1;
				saved = errno;
			}
			errno = saved;
		}
		int saved = errno;
		close(input);
		errno = saved;
	} else if (S_ISLNK(sb.st_mode)) {
		size_t cap = (size_t)sb.st_size + 2;
		if (cap < 4096)
			cap = 4096;
		char *link = malloc(cap);
		if (!link) {
			errno = ENOMEM;
			return -1;
		}
		ssize_t len = readlink(src, link, cap - 1);
		if (len >= 0 && (size_t)len < cap - 1) {
			link[len] = '\0';
			ret = symlink(link, dst);
		} else if (len >= 0)
			errno = ENAMETOOLONG;
		int saved = errno;
		free(link);
		errno = saved;
	} else if (S_ISDIR(sb.st_mode)) {
		if (mkdir(dst, 0700) < 0)
			return -1;
		DIR *dir = opendir(src);
		if (!dir)
			return -1;
		struct dirent *entry;
		ret = 0;
		for (;;) {
			errno = 0;
			entry = readdir(dir);
			if (!entry) {
				if (errno)
					ret = -1;
				break;
			}
			if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
				continue;
			char *a = cm_join(src, entry->d_name), *b = cm_join(dst, entry->d_name);
			if (!a || !b || cm_copy(ctx, a, b, depth + 1) < 0)
				ret = -1;
			int saved = errno;
			free(a);
			free(b);
			errno = saved;
			if (ret)
				break;
		}
		int saved = errno;
		closedir(dir);
		errno = saved;
	} else {
		errno = ENOTSUP; /* Do not block on FIFOs or copy device nodes. */
		return -1;
	}
	if (!ret && cm_revalidate(src, &sb, true) < 0)
		ret = -1;
	if (!ret)
		ret = cm_metadata(dst, &sb, S_ISLNK(sb.st_mode));
	return ret;
}

static int cm_install(struct cm_context *ctx, const char *src, const char *dst,
		      const struct stat *source, const struct stat *target, bool exists)
{
	char *stage = NULL, *payload = NULL, *backup = NULL;
	int ret = -1, saved;
	bool backed_up = false, committed = false, staged = false;
	struct stat parent_before, parent_after;
	char *parent = cm_strdup(dst);
	if (!parent)
		return cm_fail(ctx, dst);
	char *slash = strrchr(parent, '/');
	if (slash == parent)
		slash[1] = '\0';
	else
		*slash = '\0';
	if (lstat(parent, &parent_before) < 0 || !S_ISDIR(parent_before.st_mode)) {
		free(parent);
		errno = EAGAIN;
		return cm_fail(ctx, dst);
	}
	/* Preserve inode/extended metadata for ordinary same-filesystem moves. */
	if (ctx->moving && (!exists || (!S_ISDIR(source->st_mode) && !S_ISDIR(target->st_mode)))) {
		if (cm_revalidate(src, source, true) < 0 || cm_revalidate(dst, target, exists) < 0) {
			free(parent);
			return cm_fail(ctx, dst);
		}
		if (rename(src, dst) == 0) {
			++ctx->completed;
			free(parent);
			return 0;
		}
		if (errno != EXDEV) {
			free(parent);
			return cm_fail(ctx, dst);
		}
	}
	stage = cm_join(*parent ? parent : "/", ".nnn-copy-XXXXXX");
	if (!stage || !mkdtemp(stage))
		goto finish;
	staged = true;
	payload = cm_join(stage, "new");
	backup = cm_join(stage, "old");
	if (!payload || !backup)
		goto finish;
	if (cm_copy(ctx, src, payload, 0) < 0)
		goto finish;
	if (cm_stop(ctx)) {
		errno = ECANCELED;
		goto finish;
	}
	/* Recheck after the user decision AND after potentially slow staging. */
	if (lstat(parent, &parent_after) < 0 || !S_ISDIR(parent_after.st_mode)
	    || !cm_same(&parent_before, &parent_after)) {
		errno = EAGAIN;
		goto finish;
	}
	if (cm_revalidate(src, source, true) < 0 || cm_revalidate(dst, target, exists) < 0)
		goto finish;
	if (exists) {
		if (rename(dst, backup) < 0)
			goto finish;
		backed_up = true;
	}
	if (rename(payload, dst) < 0) {
		saved = errno;
		if (backed_up && rename(backup, dst) < 0) {
			/* Keep the backup intact and report its recoverable location. */
			cm_fail(ctx, stage);
			free(parent);
			free(stage);
			free(payload);
			free(backup);
			return -1;
		}
		errno = saved;
		goto finish;
	}
	committed = true;
	++ctx->completed;
	if (ctx->moving) {
		/* The source remains until the destination has been installed. */
		if (cm_revalidate(src, source, true) < 0 || cm_remove(src, 0, false) < 0)
			goto finish;
	}
	ret = 0;
finish:
	saved = errno;
	if (ret && !ctx->cancelled)
		cm_fail(ctx, committed ? src : dst);
	if (staged) {
		/* An installed replacement's previous contents are removed only now. */
		if (cm_remove(stage, 0, true) < 0 && errno != ENOENT && !ret) {
			ret = cm_fail(ctx, stage);
		}
	}
	free(stage);
	free(parent);
	free(payload);
	free(backup);
	errno = saved;
	return ctx->cancelled ? 1 : ret;
}

/* NOLINTNEXTLINE(misc-no-recursion): Traversal depth is bounded by CM_DEPTH_MAX. */
static int cm_entry(struct cm_context *ctx, const char *src, const char *dst, unsigned int depth)
{
	struct stat source, target;
	bool exists;

	if (cm_stop(ctx))
		return 1;
	if (depth > CM_DEPTH_MAX) {
		errno = ELOOP;
		return cm_fail(ctx, src);
	}
	if (lstat(src, &source) < 0)
		return cm_fail(ctx, src);
	exists = lstat(dst, &target) == 0;
	if (!exists && errno != ENOENT)
		return cm_fail(ctx, dst);
	if (exists && cm_same(&source, &target)) {
		errno = EINVAL;
		return cm_fail(ctx, dst);
	}
	if (!S_ISDIR(source.st_mode) && !S_ISREG(source.st_mode) && !S_ISLNK(source.st_mode)) {
		errno = ENOTSUP;
		return cm_fail(ctx, src);
	}
	if (exists) {
		int a = cm_kind(source.st_mode), b = cm_kind(target.st_mode);
		bool merge = a == 0 && b == 0;
		struct ConflictItem item = {src, dst, source, target, ctx->moving, merge,
			++ctx->conflicts, ctx->completed, ctx->skipped};
		struct Decision choice = {ctx->policy[a][b], false};
		if (!choice.action && ctx->decide)
			choice = ctx->decide(&item, ctx->userdata);
		if (choice.action == CM_CANCEL) {
			ctx->cancelled = true;
			return 1;
		}
		if (choice.action == CM_SKIP) {
			if (choice.apply_all)
				ctx->policy[a][b] = CM_SKIP;
			++ctx->skipped;
			return 0;
		}
		if ((choice.action != CM_REPLACE && choice.action != CM_MERGE)
		    || (choice.action == CM_MERGE && !merge)) {
			errno = EINVAL;
			return cm_fail(ctx, dst);
		}
		if (cm_revalidate(src, &source, true) < 0 || cm_revalidate(dst, &target, true) < 0)
			return cm_fail(ctx, dst);
		if (choice.apply_all)
			ctx->policy[a][b] = choice.action;
		if (choice.action == CM_MERGE) {
			DIR *dir = opendir(src);
			if (!dir)
				return cm_fail(ctx, src);
			struct dirent *entry;
			int ret = 0;
			size_t skipped = ctx->skipped;
			for (;;) {
				errno = 0;
				entry = readdir(dir);
				if (!entry) {
					if (errno)
						ret = cm_fail(ctx, src);
					break;
				}
				if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
					continue;
				char *child = cm_join(src, entry->d_name), *dest = cm_join(dst, entry->d_name);
				if (!child || !dest)
					ret = cm_fail(ctx, src);
				else
					ret = cm_entry(ctx, child, dest, depth + 1);
				free(child);
				free(dest);
				if (ret)
					break;
			}
			closedir(dir);
			if (!ret && ctx->moving && skipped == ctx->skipped && rmdir(src) < 0)
				return cm_fail(ctx, src);
			return ret;
		}
	}
	return cm_install(ctx, src, dst, &source, &target, exists);
}

static bool cm_within(const char *path, const char *parent)
{
	size_t len = strlen(parent);
	return !strncmp(path, parent, len) && (path[len] == '/' || path[len] == '\0' || len == 1);
}

int cm_transfer(struct cm_context *ctx, const char *source, const char *destination_dir)
{
	struct stat sb, target;
	char *src = NULL, *parent = NULL, *dst = NULL, *canonical = NULL;
	int ret = -1;

	if (cm_stop(ctx))
		return 1;
	/* Canonicalize parents, not symlink entries. */
	src = cm_strdup(source);
	if (!src)
		goto error;
	size_t len = strlen(src);
	while (len > 1 && src[len - 1] == '/')
		src[--len] = '\0';
	char *name = strrchr(src, '/');
	name = name ? name + 1 : src;
	if (!*name || !strcmp(name, ".") || !strcmp(name, "..")) {
		errno = EINVAL;
		goto error;
	}
	parent = realpath(destination_dir, NULL);
	if (!parent)
		goto error;
	dst = cm_join(parent, name);
	if (!dst || lstat(src, &sb) < 0)
		goto error;
	if (!ctx->moving && !S_ISLNK(sb.st_mode)
	    && access(src, R_OK | (S_ISDIR(sb.st_mode) ? X_OK : 0)) < 0)
		goto error;
	if (ctx->moving) {
		char *source_parent = cm_strdup(src);
		if (!source_parent)
			goto error;
		char *last = strrchr(source_parent, '/');
		if (last == source_parent)
			last[1] = '\0';
		else if (last)
			*last = '\0';
		int writable = access(last ? source_parent : ".", W_OK | X_OK);
		free(source_parent);
		if (writable < 0)
			goto error;
	}
	if (access(parent, W_OK | X_OK) < 0)
		goto error;
	if (S_ISDIR(sb.st_mode)) {
		canonical = realpath(src, NULL);
		if (!canonical)
			goto error;
		if (cm_within(dst, canonical) || cm_within(canonical, dst)) {
			errno = EINVAL; /* self, descendants, or replacing an ancestor */
			goto error;
		}
	}
	if (!stat(parent, &target) && !S_ISDIR(target.st_mode)) {
		errno = ENOTDIR;
		goto error;
	}
	ret = cm_entry(ctx, src, dst, 0);
	goto finish;
error:
	cm_fail(ctx, dst ? dst : source);
finish:
	free(src);
	free(parent);
	free(dst);
	free(canonical);
	return ret;
}
