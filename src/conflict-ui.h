/* SPDX-License-Identifier: BSD-2-Clause */
/* Included by nnn.c: UI adapter, deliberately separate from the POSIX engine. */
#if defined(NNN_CONFLICT_UI_IMPLEMENTATION) && !defined(NNN_CONFLICT_UI_INCLUDED)
#define NNN_CONFLICT_UI_INCLUDED

static const char *cm_type(mode_t mode)
{
	return S_ISDIR(mode) ? "directory" : S_ISREG(mode) ? "file"
	       : S_ISLNK(mode) ? "symlink" : "special";
}

/* Render paths in terminal cells: escape controls and retain the useful end. */
static void cm_ui_fit(WINDOW *win, int row, int col, int width,
		      const char *text, bool tail)
{
	char escaped[PATH_MAX * 2 + MB_LEN_MAX + 3];
	size_t used = 0, remaining = strlen(text);
	int cells = 0;

	while (remaining && used + MB_LEN_MAX + 2 < sizeof(escaped)) {
		wchar_t wc;
		mbstate_t state = {0};
		size_t len = mbrtowc(&wc, text, remaining, &state);
		int span;
		if ((unsigned char)*text < 32 || (unsigned char)*text == 127) {
			escaped[used++] = '^';
			escaped[used++] = *text == 127 ? '?' : (char)(*text + 64);
			len = 1;
			span = 2;
		} else if (len == (size_t)-1 || len == (size_t)-2 || !len || (span = wcwidth(wc)) < 0) {
			escaped[used++] = '?';
			len = 1;
			span = 1;
		} else {
			memcpy(escaped + used, text, len);
			used += len;
		}
		cells += span;
		text += len;
		remaining -= len;
	}
	escaped[used] = '\0';
	if (width <= 0)
		return;

	const char *visible = escaped;
	wmove(win, row, col);
	if (tail && cells > width && width > 3) {
		while (cells > width - 3 && *visible) {
			wchar_t wc;
			mbstate_t state = {0};
			size_t len = mbrtowc(&wc, visible, used - (size_t)(visible - escaped), &state);
			if (len == (size_t)-1 || len == (size_t)-2 || !len)
				break;
			cells -= MAX(0, wcwidth(wc));
			visible += len;
		}
		waddstr(win, "...");
		width -= 3;
	}
	size_t bytes = 0;
	cells = 0;
	while (visible[bytes]) {
		wchar_t wc;
		mbstate_t state = {0};
		size_t len = mbrtowc(&wc, visible + bytes,
				    used - (size_t)(visible - escaped) - bytes, &state);
		if (len == (size_t)-1 || len == (size_t)-2 || !len)
			break;
		int span = MAX(0, wcwidth(wc));
		if (cells + span > width)
			break;
		cells += span;
		bytes += len;
	}
	waddnstr(win, visible, (int)bytes);
}

static void cm_ui_path(WINDOW *win, int row, int width, const char *label, const char *path)
{
	mvwaddstr(win, row, 2, label);
	cm_ui_fit(win, row, 2 + (int)strlen(label), width - 4 - (int)strlen(label), path, true);
}

static void cm_ui_size(const struct stat *sb, char *size, size_t len)
{
	if (!S_ISREG(sb->st_mode)) {
		snprintf(size, len, "--");
		return;
	}
	const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};
	double value = (double)sb->st_size;
	size_t unit = 0;
	while (value >= 1024 && unit + 1 < ELEMENTS(units)) {
		value /= 1024;
		++unit;
	}
	if (unit)
		snprintf(size, len, "%.1f %s", value, units[unit]);
	else
		snprintf(size, len, "%lld B", (long long)sb->st_size);
}

static void cm_ui_metadata(WINDOW *win, int col, int width,
			   const struct stat *sb, const struct stat *other)
{
	char size[32], modified[32] = "unavailable";
	struct tm tm;
	cm_ui_size(sb, size, sizeof(size));
	if (localtime_r(&sb->st_mtime, &tm))
		strftime(modified, sizeof(modified), "%Y-%m-%d %H:%M", &tm);
	cm_ui_fit(win, 6, col, width, cm_type(sb->st_mode), false);
	if (S_ISREG(sb->st_mode) && (!S_ISREG(other->st_mode) || sb->st_size != other->st_size))
		wattron(win, A_BOLD);
	cm_ui_fit(win, 7, col, width, size, false);
	wattroff(win, A_BOLD);
	cm_ui_fit(win, 8, col, width, modified, false);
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
		int height = 17, width = MIN(xcols, 100);
		if (xlines < height || width < 64) {
			/* Stay on the first row and leave the last column unused to avoid
			 * wrapping/scrolling even in a one-row terminal. */
			const char *notice = xcols >= 48 ? "Conflict: enlarge terminal to 64x17; Esc cancels"
				: xcols >= 30 ? "Enlarge to 64x17; Esc cancels" : "Resize; Esc cancels";
			if (xcols > 1)
				mvaddnstr(0, 0, notice, xcols - 1);
			refresh();
			/* Poll so SIGINT during repaint cannot leave input blocked. */
			wtimeout(stdscr, 100);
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
		wtimeout(win, 100);
		box(win, 0, 0);
		wattron(win, A_BOLD);
		mvwprintw(win, 1, 2, "%s | conflict #%zu",
			  item->moving ? "MOVE" : "COPY", item->conflicts);
		int left = 12, column = (width - 16) / 2;
		int right = left + column + 2;
		mvwaddstr(win, 3, left, "Source");
		mvwaddstr(win, 3, right, "Target");
		wattroff(win, A_BOLD);
		cm_ui_fit(win, 4, left, column, item->src, true);
		cm_ui_fit(win, 4, right, column, item->dst, true);
		mvwaddstr(win, 6, 2, "Type");
		mvwaddstr(win, 7, 2, "Size");
		mvwaddstr(win, 8, 2, "Modified");
		cm_ui_metadata(win, left, column, &item->source, &item->target);
		cm_ui_metadata(win, right, column, &item->target, &item->source);
		wattron(win, A_DIM);
		mvwhline(win, 9, 2, ACS_HLINE, width - 4);
		wattroff(win, A_DIM);
		int slot = (width - 4) / 4;
		for (int i = 0; i < 4; ++i) {
			int col = 2 + slot * i;
			if (i == selected)
				wattron(win, A_REVERSE | A_BOLD);
			if (i == 1 && !item->merge_allowed)
				wattron(win, A_DIM);
			mvwhline(win, 10, col, ' ', slot - 1);
			int inset = (slot - 1 - (int)strlen(labels[i])) / 2;
			mvwaddstr(win, 10, col + inset, labels[i]);
			wattroff(win, A_REVERSE | A_BOLD | A_DIM);
		}
		const char *hint = selected == 0 ? "Replace target; target-only contents are removed."
			: selected == 1 ? "Keep both folders' contents; ask on nested conflicts."
			: selected == 2 ? "Keep this target; leave the source unchanged."
			: "Stop remaining work; completed files stay.";
		if (confirm)
			wattron(win, A_BOLD);
		cm_ui_fit(win, 11, 2, width - 4, confirm
			  ? "Replace target? Y confirms; any other key returns." : hint, false);
		wattroff(win, A_BOLD);
		char scope[96];
		const char *from = cm_type(item->source.st_mode), *to = cm_type(item->target.st_mode);
		if (!strcmp(from, to))
			snprintf(scope, sizeof(scope), "[%c] All remaining %s conflicts  (Space)",
				 result.apply_all ? 'x' : ' ', from);
		else
			snprintf(scope, sizeof(scope), "[%c] All remaining %s -> %s  (Space)",
				 result.apply_all ? 'x' : ' ', from, to);
		cm_ui_fit(win, 13, 2, width - 4, scope, false);
		if (item->completed || item->skipped)
			mvwprintw(win, 14, 2, "Done %zu   Skipped %zu", item->completed, item->skipped);
		cm_ui_fit(win, 15, 2, width - 4, confirm
			  ? "Y Replace   Any other key Back   Esc Cancel"
			  : "Tab/arrows Choose   Enter Confirm   Esc Cancel", false);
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
			if (key == ERR)
				continue;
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
