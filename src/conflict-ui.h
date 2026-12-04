/* SPDX-License-Identifier: BSD-2-Clause */
/* Included by nnn.c: UI adapter, deliberately separate from the POSIX engine. */
#if defined(NNN_CONFLICT_UI_IMPLEMENTATION) && !defined(NNN_CONFLICT_UI_INCLUDED)
#define NNN_CONFLICT_UI_INCLUDED

static const char *cm_type(mode_t mode)
{
	return S_ISDIR(mode) ? "directory" : S_ISREG(mode) ? "file"
	       : S_ISLNK(mode) ? "symlink" : "special";
}

/* Escape control characters so filenames cannot alter the dialog layout. */
static void cm_ui_path(WINDOW *win, int row, int width, const char *label, const char *path)
{
	wmove(win, row, 2);
	waddstr(win, label);
	char escaped[PATH_MAX * 2];
	size_t used = 0;
	for (const unsigned char *p = (const unsigned char *)path; *p && used + 2 < sizeof(escaped); ++p) {
		if (*p < 32 || *p == 127) {
			escaped[used++] = '^';
			escaped[used++] = *p == 127 ? '?' : (char)(*p + 64);
		} else {
			escaped[used++] = (char)*p;
		}
	}
	escaped[used] = '\0';
	waddnstr(win, escaped, width - 4 - (int)strlen(label));
}

/* delwin() releases a window; it does not erase that window from the terminal.
 * Composite each modal frame over a clean canvas, forcing a physical repaint
 * after resize because terminal reflow may disagree with curses' screen cache. */
static void cm_canvas(bool repaint)
{
	getmaxyx(stdscr, xlines, xcols);
	erase();
	if (repaint) {
		clearok(stdscr, TRUE);
		refresh();
	} else
		wnoutrefresh(stdscr);
}

static void cm_restore_browser(void)
{
	getmaxyx(stdscr, xlines, xcols);
	erase();
	clearok(stdscr, TRUE);
	if (xlines >= 4 && xcols > MIN_DISPLAY_COL) {
		g_state.move = 0; /* A partial cursor redraw cannot clear a former modal. */
		redraw(g_ctx[cfg.curctx].c_path);
	}
	refresh();
}

static struct Decision cm_dialog(const struct ConflictItem *item, void *userdata)
{
	(void)userdata;
	struct Decision result = {CM_CANCEL, false};
	const enum cm_action actions[] = {CM_REPLACE, CM_MERGE, CM_SKIP, CM_CANCEL};
	const char *labels[] = {"[R] Replace", "[M] Merge", "[S] Skip", "[Esc] Cancel"};
	int selected = 3; /* Enter alone must never overwrite anything. */
	bool confirm = false;
	bool repaint = true;

	for (;;) {
		if (g_state.interrupt)
			break;
		cm_canvas(repaint);
		repaint = false;
		int height = 19, width = MIN(xcols, 100);
		if (xlines < height || width < 64) {
			/* Stay on the first row and leave the last column unused to avoid
			 * wrapping/scrolling even in a one-row terminal. */
			const char *notice = xcols >= 48 ? "Conflict: enlarge terminal to 64x19; Esc cancels"
				: xcols >= 30 ? "Enlarge to 64x19; Esc cancels" : "Resize; Esc cancels";
			if (xcols > 1)
				mvaddnstr(0, 0, notice, xcols - 1);
			refresh();
			cleartimeout();
			int key = getch();
			settimeout();
			if (key == ESC || key == 'q' || key == CONTROL('C'))
				break;
			if (key == KEY_RESIZE) {
				repaint = true;
				confirm = false;
			}
			continue;
		}
		WINDOW *win = newwin(height, width, (xlines - height) / 2, (xcols - width) / 2);
		if (!win)
			break;
		keypad(win, TRUE);
		box(win, 0, 0);
		mvwprintw(win, 1, 2, "Conflict Manager | %s | conflict #%zu",
			  item->moving ? "MOVE" : "COPY", item->conflicts);
		cm_ui_path(win, 3, width, "Source: ", item->src);
		cm_ui_path(win, 4, width, "Target: ", item->dst);
		mvwprintw(win, 6, 2, "%-15s %-20s %s", "", "Source", "Target");
		mvwprintw(win, 7, 2, "%-15s %-20s %s", "Type", cm_type(item->source.st_mode), cm_type(item->target.st_mode));
		mvwprintw(win, 8, 2, "%-15s %-20lld %lld", "Bytes (stat)",
			  (long long)item->source.st_size, (long long)item->target.st_size);
		char a[32] = "unavailable", b[32] = "unavailable";
		struct tm tm;
		if (localtime_r(&item->source.st_mtime, &tm))
			strftime(a, sizeof(a), "%Y-%m-%d %H:%M", &tm);
		if (localtime_r(&item->target.st_mtime, &tm))
			strftime(b, sizeof(b), "%Y-%m-%d %H:%M", &tm);
		mvwprintw(win, 9, 2, "%-15s %-20s %s", "Modified", a, b);
		int col = 2;
		for (int i = 0; i < 4; ++i) {
			if (i == selected)
				wattron(win, A_REVERSE);
			if (i == 1 && !item->merge_allowed)
				wattron(win, A_DIM);
			mvwaddstr(win, 11, col, labels[i]);
			wattroff(win, A_REVERSE | A_DIM);
			col += (int)strlen(labels[i]) + 2;
		}
		mvwprintw(win, 12, 2, "[%c] All remaining conflicts of the same types (Space)", result.apply_all ? 'x' : ' ');
		const char *hint = selected == 0 ? "Replace removes the target, including target-only children."
			: selected == 1 ? "Merge keeps target-only children; nested conflicts ask again."
			: selected == 2 ? "Skip keeps this target and leaves the source unchanged."
			: "Cancel stops remaining work; completed work is not undone.";
		mvwaddnstr(win, 14, 2, hint, width - 4);
		mvwprintw(win, 15, 2, "Done: %zu  Skipped: %zu | sizes are not recursive",
			  item->completed, item->skipped);
		mvwaddnstr(win, 17, 2, confirm ? "Replace target? Y confirms; any other key returns."
			  : "Tab / arrows: choose | Enter: confirm | R M S: choose", width - 4);
		wrefresh(win);
		int key = wgetch(win);
		delwin(win);
		touchwin(stdscr);
		if (key == KEY_RESIZE) {
			confirm = false;
			repaint = true;
			continue;
		}
		if (confirm) {
			confirm = false;
			if (key == 'y' || key == 'Y') {
				result.action = CM_REPLACE;
				break;
			}
			if (key == ESC) {
				result.action = CM_CANCEL;
				break;
			}
			continue;
		}
		if (key == ESC || key == 'q' || key == CONTROL('C'))
			break;
		if (key == ' ')
			result.apply_all = !result.apply_all;
		else if (key == '\t' || key == KEY_RIGHT || key == KEY_LEFT || key == KEY_BTAB) {
			int step = (key == KEY_LEFT || key == KEY_BTAB) ? 3 : 1;
			do {
				selected = (selected + step) % 4;
			} while (selected == 1 && !item->merge_allowed);
		} else if (key == 'r' || key == 'R')
			selected = 0;
		else if ((key == 'm' || key == 'M') && item->merge_allowed)
			selected = 1;
		else if (key == 's' || key == 'S')
			selected = 2;
		else if (key == '\n' || key == '\r' || key == KEY_ENTER) {
			if (selected == 0)
				confirm = true;
			else {
				result.action = actions[selected];
				break;
			}
		}
	}
	cm_restore_browser();
	return result;
}

static bool cm_ui_interrupted(void *userdata)
{
	(void)userdata;
	return g_state.interrupt != 0;
}

static void cm_result_key(WINDOW *win)
{
	wtimeout(win, -1);
	int key;
	do {
		key = wgetch(win);
	} while ((key == ERR || key == KEY_RESIZE) && !g_state.interrupt);
	g_state.interrupt = 0;
	if (win == stdscr)
		settimeout();
}

static bool conflict_selection(enum action action, const char *path)
{
	FILE *file = fopen(selpath, "rb");
	if (!file) {
		printwarn(NULL);
		return FALSE;
	}
	struct cm_context ctx = {.decide = cm_dialog, .interrupted = cm_ui_interrupted,
		.moving = action == SEL_MV};
	char *source = NULL;
	char *remaining = NULL;
	size_t capacity = 0, remaining_len = 0;
	ssize_t len;
	int ret = 0;
	bool read_error = false;
	g_state.interrupt = 0;
	/* Read the NUL-delimited file, including external-instance selections. */
	while ((len = getdelim(&source, &capacity, '\0', file)) > 0) {
		if (source[len - 1] == '\0')
			--len;
		if (!len)
			continue;
		size_t skipped = ctx.skipped;
		if (!ret)
			ret = cm_transfer(&ctx, source, path);
		if (ret || skipped != ctx.skipped) {
			struct stat sb;
			/* A move may commit before reporting a backup-cleanup error. */
			if (ctx.moving && lstat(source, &sb) < 0 && errno == ENOENT)
				continue;
			if ((size_t)len + 1 > UINT_MAX - remaining_len) {
				read_error = true;
				ctx.error = EOVERFLOW;
				ret = -1;
				break;
			}
			char *grown = realloc(remaining, remaining_len + (size_t)len + 1);
			if (!grown) {
				read_error = true;
				ctx.error = ENOMEM;
				ret = -1;
				break;
			}
			remaining = grown;
			memcpy(remaining + remaining_len, source, (size_t)len + 1);
			remaining_len += (size_t)len + 1;
		}
	}
	if (ferror(file)) {
		read_error = true;
		ctx.error = errno ? errno : EIO;
		ret = -1;
	}
	free(source);
	fclose(file);
	/* Retain only skipped, unfinished, and unprocessed roots for a useful retry. */
	if (!read_error) {
		clearselection();
		resetselind();
		if (remaining_len) {
			selbufrealloc(remaining_len);
			memcpy(pselbuf, remaining, remaining_len);
			selbufpos = remaining_len;
			for (size_t i = 0; i < remaining_len; ++i)
				nselected += !remaining[i];
			g_state.selmode = 1;
			writesel(remaining, remaining_len - 1);
		}
	}
	free(remaining);
	/* Consume this operation's interrupt before the browser repopulates entries. */
	g_state.interrupt = 0;
	char summary[256];
	if (ret < 0)
		snprintf(summary, sizeof(summary), "Failed: %s | done %zu, skipped %zu | press any key",
			 strerror(ctx.error), ctx.completed, ctx.skipped);
	else
		snprintf(summary, sizeof(summary), "%s: done %zu, skipped %zu; %s | press any key",
			 ret ? "Cancelled" : "Finished", ctx.completed, ctx.skipped,
			 ret || ctx.skipped ? "selection retained" : "selection cleared");
	printmsg(summary);
	refresh();
	if (ret < 0 && LINES >= 9 && COLS >= 40) {
		int width = MIN(COLS, 100);
		WINDOW *win = newwin(9, width, (LINES - 9) / 2, (COLS - width) / 2);
		if (win) {
			box(win, 0, 0);
			snprintf(summary, sizeof(summary), "Failed: %s", strerror(ctx.error));
			mvwaddnstr(win, 1, 2, summary, width - 4);
			cm_ui_path(win, 3, width, "Path: ", ctx.error_path);
			snprintf(summary, sizeof(summary), "Done %zu, skipped %zu; completed work remains.", ctx.completed, ctx.skipped);
			mvwaddnstr(win, 5, 2, summary, width - 4);
			mvwaddstr(win, 7, 2, "Press any key to return");
			wrefresh(win);
			cm_result_key(win);
			delwin(win);
			touchwin(stdscr);
		} else
			cm_result_key(stdscr);
	} else
		cm_result_key(stdscr);
	/* The caller must refresh the listing even after partial completion. */
	return TRUE;
}

#endif /* NNN_CONFLICT_UI_IMPLEMENTATION */
