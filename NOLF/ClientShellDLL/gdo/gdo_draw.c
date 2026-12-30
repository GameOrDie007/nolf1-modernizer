/* Game Or Die Options: the menu's picture (see gdo.h).  From SWE1R N64's menu.c drawing (21 Oct 2026), with a narrow
 * layout for a small picture (a console's 256 columns) and a painter in the house font for ports with nothing else. */
#include <stdio.h>
#include <string.h>

#include "gdo.h"
#include "gdo_internal.h"
#include "gdo_font.h"
#include "gdo_art.h"

static gdo_ops *s_o;
#define GDO_HITS 64
static gdo_hit s_hit[GDO_HITS];
static int s_nhit;

static void hit(int x, int y, int w, int h, int kind, int a, int value_x)
{
	gdo_hit *t;
	if (s_nhit >= GDO_HITS || w <= 0 || h <= 0)
		return;
	t = &s_hit[s_nhit++];
	t->x = x; t->y = y; t->w = w; t->h = h; t->kind = kind; t->a = a; t->value_x = value_x;
}

const gdo_hit *gdo_hit_at(int x, int y)
{
	int i;
	for (i = s_nhit - 1; i >= 0; i--)
		if (x >= s_hit[i].x && y >= s_hit[i].y && x < s_hit[i].x + s_hit[i].w && y < s_hit[i].y + s_hit[i].h)
			return &s_hit[i];
	return NULL;
}

static void rect(int x, int y, int w, int h, uint32_t c)
{
	gdo_op *op;
	if (s_o->count >= GDO_OPS || w <= 0 || h <= 0)
		return;
	op = &s_o->op[s_o->count++];
	op->x = x;
	op->y = y;
	op->w = w;
	op->h = h;
	op->rgba = c;
	op->scale = 1;
	op->text = -1;
	op->len = 0;
	op->style = op->size = 0;
}

static void text(int x, int y, int s, uint32_t c, const char *t, int max_chars)
{
	gdo_op *op;
	int n = (int)strlen(t);
	if (max_chars >= 0 && n > max_chars)
		n = max_chars;
	if (n <= 0 || s_o->count >= GDO_OPS || s_o->used + n > GDO_TEXT)
		return;
	op = &s_o->op[s_o->count++];
	op->x = x;
	op->y = y;
	op->w = op->h = 0;
	op->rgba = c;
	op->scale = s;
	op->text = s_o->used;
	op->len = n;
	op->style = op->size = 0;
	memcpy(s_o->text + s_o->used, t, (size_t)n);
	s_o->used += n;
}

/* the text broken into lines of at most cols characters at spaces; how many lines it took (draws when draw is set) */
static int wrapped(int x, int y, int s, int row, uint32_t c, const char *t, int cols, int max_lines, int draw)
{
	int lines = 0;
	if (cols < 1)
		cols = 1;
	while (*t && lines < max_lines) {
		int n = (int)strlen(t), cut = n;
		if (n > cols) {
			for (cut = cols; cut > 0 && t[cut] != ' '; cut--)
				;
			if (cut == 0)
				cut = cols;
		}
		if (draw)
			text(x, y + lines * row, s, c, t, cut);
		lines++;
		t += cut;
		while (*t == ' ')
			t++;
	}
	return lines > 0 ? lines : 1;
}

static const char *buttons_line(void)	/* the narrow layout's */
{
	const int plat = gdo_host_now()->platform;
	return plat == GDO_PLAT_VR ? "Stick: move  A: choose  B: back" : plat == GDO_PLAT_ANDROID ? "D-pad: move  A: choose  B: back" :
		"Arrows: move  A: choose  B: back";
}

/* a note from a row just chosen ("Saves backed up", or that it could not) takes the help line's place until it has been
 * up three seconds or the player does something else (Gretzky 3D Hockey found it never showed, 16 Dec 2026) */
static int note_now(const gdo_entry *sel)
{
	const gdo_view *v = gdo_view_now();
	return v->note_frames > 0 && !v->capture && !(sel && v->confirm == sel);
}

static const char *help_now(const gdo_entry *sel)
{
	const gdo_view *v = gdo_view_now();
	const int plat = gdo_host_now()->platform;
	if (v->capture && sel) {
		if (sel->kind == GDO_KEY)
			return plat == GDO_PLAT_ANDROID ? "Press the key to use for this. Back: cancel." : "Press the key to use for this. Esc: cancel.";
		if (sel->kind == GDO_VR)
			return "Press the controller's button to use for this. Menu held: cancel.";
		return plat == GDO_PLAT_ANDROID ? "Press the gamepad button to use for this. Back: cancel."
			: "Press the gamepad button to use for this. Back or Esc: cancel.";
	}
	if (sel)
		return v->confirm == sel && sel->opts ? sel->opts : sel->help ? sel->help : "";
	if (v->focus == 0 && !v->narrow && gdo_page_opens(v->page))
		return "A / Enter: open the book.";
	if (v->focus == 0)
		return v->narrow ? (gdo_selectable_count(v->page) > 0 ? "Left/Right: page. Down or A: its options." : "Left/Right: page.")
			: gdo_selectable_count(v->page) > 0 ? "Up/Down: page. Right or A: its options." : "Up/Down: page.";
	return "";
}

/* The first row of a page to draw, so the chosen one (at; -1 none) shows whole.  high: how many lines each row takes, as a
 * wrapped text takes several.  On the first or last row that can be chosen, the texts above or below it come along. */
static int first_shown(const int *high, int n, int at, int first, int last, int scroll, int list_rows)
{
	int i, rows, end = last ? n - 1 : at;
	if (at < 0)
		return 0;
	if (first)
		scroll = 0;
	if (scroll > at)
		scroll = at;
	for (;; scroll++) {
		for (rows = 0, i = scroll; i <= end; i++)
			rows += high[i];
		if (rows <= list_rows || scroll >= at)
			break;
	}
	for (rows = 0, i = scroll; i < n; i++)
		rows += high[i];
	while (scroll > 0 && rows + high[scroll - 1] <= list_rows)	/* no empty lines under the last row */
		rows += high[--scroll];
	return scroll;
}

/* the narrow layout's rows; the selected one scrolled into view */
static void draw_rows(int ex, int ew, int y0, int s, int cw, int row, int list_rows, int narrow)
{
	const gdo_view *v = gdo_view_now();
	static int scroll;
	const int ecols = ew / cw;
	int sel_idx = v->focus == 1 ? gdo_nth_selectable(v->page, v->sel) : -1, i, rows = 0, n = 0;
	char buf[160], words[1024];
	int list[256], high[256], count = 0, at = -1, first = 0;
	for (i = 0; i < gdo_entry_count() && count < 256; i++) {
		const gdo_entry *e = gdo_entry_at(i);
		if (!gdo_on_page(e, v->page))
			continue;
		high[count] = 1;
		if (e->kind == GDO_INFO) {
			const int label = e->label[0] != 0;
			high[count] = (label && narrow) + wrapped(0, 0, s, row, 0, gdo_words(e->text ? e->text() : e->opts ? e->opts : "", words,
				sizeof(words)), ecols - 2 - (label && !narrow ? 17 : 0), list_rows, 0);
		}
		if (i == sel_idx)
			at = count;
		list[count++] = i;
	}
	first = first_shown(high, count, at, v->sel == 0, v->sel == gdo_selectable_count(v->page) - 1, scroll, list_rows);
	scroll = first;
	rows = 0;
	for (i = first < count ? list[first] : gdo_entry_count(); i < gdo_entry_count() && rows < list_rows; i++) {
		const gdo_entry *e = gdo_entry_at(i);
		const int y = y0 + rows * row;
		if (!gdo_on_page(e, v->page))
			continue;
		n++;
		if (e->kind != GDO_INFO) {	/* the mouse: this row is the k-th one that can be chosen */
			int k = 0, j;
			for (j = 0; j < i; j++)
				k += gdo_on_page(gdo_entry_at(j), v->page) && gdo_entry_at(j)->kind != GDO_INFO;
			hit(ex, y - 2 * s, ew, row, GDO_HIT_ROW, k, ex + ew / 2);
		}
		if (e->kind == GDO_INFO) {
			const char *t = gdo_words(e->text ? e->text() : e->opts ? e->opts : "", words, sizeof(words));
			const int lcols = e->label[0] ? (narrow ? 0 : 17) : 0;
			if (e->label[0] && narrow) {
				text(ex + cw, y, s, GDO_C_ACCENT, e->label, ecols - 2);
				rows++;
				if (rows >= list_rows)
					break;
			} else if (lcols)
				text(ex + cw, y, s, GDO_C_ACCENT, e->label, lcols - 1);
			rows += wrapped(ex + cw + lcols * cw, y0 + rows * row, s, row, GDO_C_TEXT, t, ecols - 2 - lcols, list_rows - rows, 1);
			continue;
		}
		if (i == sel_idx)
			rect(ex, y - 2 * s, ew, row, GDO_C_SEL);
		{	/* the value at the right; the label gives way to a long one (bound keys) */
			const char *val = gdo_value_text(e, buf, sizeof(buf));
			const int adj = i == sel_idx && (e->kind == GDO_TOGGLE || e->kind == GDO_CHOICE || e->kind == GDO_SLIDER);
			char shown[96];
			int room;
			snprintf(shown, sizeof(shown), adj ? "< %s >" : "%s", gdo_sub_of(e) ? ">" : val);
			room = ecols - 3 - (int)strlen(shown);
			text(ex + cw, y, s, GDO_C_TEXT, e->label, room < ecols - 12 ? room : ecols - 12);
			text(ex + ew - ((int)strlen(shown) + 1) * cw, y, s, i == sel_idx ? GDO_C_TEXT : GDO_C_ACCENT, shown, -1);
		}
		rows++;
	}
	if (n == 0)
		text(ex + cw, y0, s, GDO_C_SOFT, "Nothing here yet.", -1);
}

static void frame_box(int x0, int y0, int w, int h, int s)
{
	rect(x0, y0, w, h, GDO_C_PANEL);
	rect(x0, y0, w, s, GDO_C_EDGE);
	rect(x0, y0 + h - s, w, s, GDO_C_EDGE);
	rect(x0, y0, s, h, GDO_C_EDGE);
	rect(x0 + w - s, y0, s, h, GDO_C_EDGE);
}

/* --- the wide layout: the arcade frame, the pages down the left, the page's options at the right ------------- */
/* Measured on a screen 1080 high and scaled to any other; the lettering is Chakra Petch (gdo_art.h), at any size. */
#define UNIT_ONE 1024
static int s_unit = UNIT_ONE;

static int px(int v)
{
	const int n = (v * s_unit + UNIT_ONE / 2) / UNIT_ONE;
	return v > 0 && n < 1 ? 1 : n;
}

static const gdo_glyph *glyph(int bold, unsigned char ch)
{
	const unsigned i = ch >= 32 && ch <= 126 ? ch - 32u : '?' - 32u;
	return bold ? &k_bold[i] : &k_medium[i];
}

/* how far a text of n letters goes, at a letter height of size pixels */
static int face_width(const char *t, int n, int size, int bold)
{
	int i, w = 0;
	for (i = 0; i < n; i++)
		w += glyph(bold, (unsigned char)t[i])->adv;
	return (w * size / GDO_FACE_EM + 15) / 16;
}

int gdo_text_width(const char *text, int len, int size, int bold)
{
	return text && size > 0 ? face_width(text, len < 0 ? (int)strlen(text) : len, size, bold) : 0;
}

static int face_fit(const char *t, int size, int bold, int room)	/* the letters that fit */
{
	int n = (int)strlen(t);
	while (n > 0 && face_width(t, n, size, bold) > room)
		n--;
	return n;
}

/* text in the house lettering, its line's middle at mid */
static void face(int x, int mid, int size, int bold, uint32_t c, const char *t, int n)
{
	const int before = s_o->count;
	text(x, mid - GDO_CELL_H * size / 30 / 2, size >= 15 ? size / 15 : 1, c, t, n);
	if (s_o->count > before) {
		gdo_op *op = &s_o->op[before];
		op->style = bold ? GDO_OP_BOLD : GDO_OP_FACE;
		op->size = size;
		op->y = mid - size * GDO_FACE_H / GDO_FACE_EM / 2;
	}
}

static void shape(int x, int y, int w, int h, uint32_t c, int style)
{
	const int before = s_o->count;
	rect(x, y, w, h, c);
	if (s_o->count > before)
		s_o->op[before].style = style;
}

/* broken at spaces into lines no wider than room; how many */
static int face_wrapped(int x, int mid, int size, int pitch, uint32_t c, const char *t, int room, int max_lines)
{
	int lines = 0;
	while (*t && lines < max_lines) {
		int n = face_fit(t, size, 0, room), cut = n;
		if (t[n]) {
			for (; cut > 0 && t[cut] != ' '; cut--)
				;
			if (cut == 0)
				cut = n > 0 ? n : 1;
		}
		face(x, mid + lines * pitch, size, 0, c, t, cut);
		lines++;
		t += cut;
		while (*t == ' ')
			t++;
	}
	return lines > 0 ? lines : 1;
}

/* an outlined box of line width b */
static void outline(int x, int y, int w, int h, int b, uint32_t c)
{
	rect(x, y, w, b, c);
	rect(x, y + h - b, w, b, c);
	rect(x, y + b, b, h - 2 * b, c);
	rect(x + w - b, y + b, b, h - 2 * b, c);
}

/* a button's name in its box and what it does, ending at right; the x it starts at */
static int keycap(int right, int mid, const char *key, const char *does)
{
	const int size = px(23), pad = px(11), wd = face_width(does, (int)strlen(does), size, 0), wk = face_width(key, (int)strlen(key), size, 0);
	const int x = right - wd - px(10) - wk - 2 * pad, h = px(36);
	outline(x, mid - h / 2, wk + 2 * pad, h, px(2), GDO_C_SOFT);
	face(x + pad, mid, size, 0, GDO_C_TEXT, key, -1);
	face(right - wd, mid, size, 0, GDO_C_SOFT, does, -1);
	return x;
}

static int s_area[4], s_rows_end;

int gdo_page_area(int *x, int *y, int *w, int *h)
{
	*x = s_area[0]; *y = s_area[1]; *w = s_area[2]; *h = s_area[3];
	return s_area[2] > 0;
}

int gdo_page_rows_end(void)
{
	return s_rows_end;
}

/* a slider as ten blocks, filled by how far along it is */
static void blocks(int x, int mid, const gdo_entry *e, int v, int sel)
{
	int lo = 0, hi = 100, step = 1, i, full;
	const int b = px(18), gap = px(6), h = px(22);
	if (e->opts)
		sscanf(e->opts, "%d %d %d", &lo, &hi, &step);
	full = hi > lo ? (v - lo) * 10 * b / (hi - lo) : 0;
	for (i = 0; i < 10; i++) {
		int on = full - i * b;
		on = on < 0 ? 0 : on > b ? b : on;
		rect(x + i * (b + gap), mid - h / 2, on, h, sel ? GDO_C_GOLD : GDO_C_ACCENT);
		rect(x + i * (b + gap) + on, mid - h / 2, b - on, h, sel ? 0xFFFFFF40u : 0x333844FFu);
	}
}

static int info_indent(const gdo_entry *e, int size)	/* a text's place after its label */
{
	const int lw = e->label[0] ? face_width(e->label, (int)strlen(e->label), size, 0) + px(24) : 0;
	return lw == 0 || lw > px(270) ? lw : px(270);
}

static void wide_rows(int x, int w, int y, int row, int list_rows, int size)
{
	static int scroll;
	const gdo_view *v = gdo_view_now();
	const int pad = px(22), sel_idx = v->focus == 1 ? gdo_nth_selectable(v->page, v->sel) : -1;
	int list[256], high[256], n = 0, at = -1, i, rows = 0, k = 0, total = 0, pass;
	char buf[160], words[1024];
	if (v->sub) {	/* where this is: "Controls > Keyboard" */
		const char *in = gdo_page_name(v->page);
		const int lw = face_width(in, (int)strlen(in), size, 0);
		face(x + pad, y + row / 2, size, 0, GDO_C_SOFT, in, -1);
		shape(x + pad + lw + px(14), y + row / 2 - px(14) / 2, px(14), px(14), GDO_C_SOFT, GDO_OP_RIGHT);
		face(x + pad + lw + px(42), y + row / 2, size, 1, GDO_C_GOLD, v->sub, -1);
		hit(x, y, w, row, GDO_HIT_UP, 0, 0);
		y += row;
		list_rows--;
	}
	for (i = 0; i < gdo_entry_count() && n < 256; i++)
		if (gdo_on_page(gdo_entry_at(i), v->page)) {
			if (i == sel_idx)
				at = n;
			list[n++] = i;
		}
	for (pass = 0; pass < 2; pass++) {	/* (again when the scroll bar takes some of the width) */
		for (total = 0, i = 0; i < n; i++) {
			const gdo_entry *e = gdo_entry_at(list[i]);
			high[i] = 1;
			if (e->kind == GDO_INFO) {
				const int before = s_o->count, used = s_o->used;
				high[i] = face_wrapped(0, 0, size, row, 0, gdo_words(e->text ? e->text() : e->opts ? e->opts : "", words, sizeof(words)),
					w - 2 * pad - info_indent(e, size), list_rows);
				s_o->count = before;	/* only measured */
				s_o->used = used;
			}
			total += high[i];
		}
		if (pass || total <= list_rows)
			break;
		w -= px(20);
	}
	scroll = first_shown(high, n, at, v->sel == 0, v->sel == gdo_selectable_count(v->page) - 1, scroll, list_rows);
	if (pass) {	/* more than shows: how far down this is */
		const int h = list_rows * row, th = h * list_rows / total;
		int above = 0, ty;
		for (i = 0; i < scroll; i++)
			above += high[i];
		ty = h * above / total < h - th ? h * above / total : h - th;
		rect(x + w + px(12), y, px(8), h, 0x333844FFu);
		rect(x + w + px(12), y + ty, px(8), th, GDO_C_ACCENT);
	}
	s_area[0] = x; s_area[1] = y; s_area[2] = w; s_area[3] = list_rows * row;
	for (i = 0; i < scroll; i++)
		k += gdo_entry_at(list[i])->kind != GDO_INFO;
	for (i = scroll; i < n && rows < list_rows; i++) {
		const gdo_entry *e = gdo_entry_at(list[i]);
		const int mid = y + rows * row + row / 2, sel = list[i] == sel_idx;
		const int adj = e->kind == GDO_TOGGLE || e->kind == GDO_CHOICE || e->kind == GDO_SLIDER;
		const char *val;
		int right = x + w - pad, vw, len, room;
		if (e->kind == GDO_INFO) {
			const char *t = gdo_words(e->text ? e->text() : e->opts ? e->opts : "", words, sizeof(words));
			const int lx = x + pad + info_indent(e, size);
			if (e->label[0])
				face(x + pad, mid, size, 0, GDO_C_ACCENT, e->label, -1);
			rows += face_wrapped(lx, mid, size, row, GDO_C_TEXT, t, right - lx, list_rows - rows);
			continue;
		}
		hit(x, y + rows * row, w, row, GDO_HIT_ROW, k++, x + w / 2);
		if (sel) {
			rect(x, y + rows * row, w, row, GDO_C_SEL);
			outline(x, y + rows * row, w, row, px(4), GDO_C_EDGE);
		}
		val = gdo_value_text(e, buf, sizeof(buf));
		if (sel && adj)
			shape(right - px(16), mid - px(16) / 2, px(16), px(16), GDO_C_EDGE, GDO_OP_RIGHT);
		if (gdo_sub_of(e))	/* opens a page */
			shape(right - px(16), mid - px(16) / 2, px(16), px(16), sel ? GDO_C_EDGE : GDO_C_ACCENT, GDO_OP_RIGHT);
		right -= px(30);	/* the arrow's place on every row, so a value stays put as its row is chosen */
		room = w * 11 / 20;		/* a long value (bound keys) leaves the name its place */
		len = face_fit(val, size, sel, room);
		vw = face_width(val, len, size, sel);
		face(right - vw, mid, size, sel, sel ? GDO_C_GOLD : GDO_C_ACCENT, val, len);
		right -= vw;
		if (e->kind == GDO_SLIDER) {
			const int bw = 10 * px(18) + 9 * px(6), most = face_width("100 fps", 7, size, 1);
			right -= (most > vw ? most - vw : 0) + px(18) + bw;	/* the blocks of every slider in one line */
			blocks(right, mid, e, gdo_value(e), sel);
		}
		if (sel && adj) {
			const int a = px(16);
			right -= a + px(14);
			shape(right, mid - a / 2, a, a, GDO_C_EDGE, GDO_OP_LEFT);
		}
		face(x + pad, mid, size, sel, GDO_C_TEXT, e->label, face_fit(e->label, size, sel, right - x - pad - px(12)));
		rows++;
	}
	if (n == 0)
		face(x + pad, y + row / 2, size, 0, GDO_C_SOFT, "Nothing here yet.", -1);
	s_rows_end = y + (n == 0 ? 1 : rows) * row;
}

static void draw_wide(int sw, int sh)
{
	const gdo_view *v = gdo_view_now();
	const int plat = gdo_host_now()->platform, pages = gdo_page_count();
	const int big = v->large ? 6 : 5, size = px(30 * big / 5), row = px(56 * big / 5);	/* Large: a fifth bigger */
	int w = sw - px(80), h = px(960), x0, y0, i, top, bottom, list_h, left, right, mid, prow, col = px(310);
	const gdo_entry *sel;
	char words[1024];
	if (w > px(1680))
		w = px(1680);
	if (h > sh - px(60))
		h = sh - px(60);
	x0 = (sw - w) / 2;
	y0 = (sh - h) / 2;
	rect(0, 0, sw, sh, GDO_C_DIM);
	/* the frame: white on black, the logo's teal shadow behind it */
	rect(x0 + w + px(6), y0 + px(8), px(14), h + px(12), GDO_C_ACCENT);
	rect(x0 + px(8), y0 + h + px(6), w - px(2), px(14), GDO_C_ACCENT);
	outline(x0 - px(6), y0 - px(6), w + 2 * px(6), h + 2 * px(6), px(6), 0x000000FFu);
	outline(x0, y0, w, h, px(6), GDO_C_EDGE);
	rect(x0 + px(6), y0 + px(6), w - 2 * px(6), h - 2 * px(6), GDO_C_PANEL);
	left = x0 + px(40);
	right = x0 + w - px(40);

	mid = y0 + px(72);
	i = px(100);
	shape(left, mid - i / 2, i * GDO_SKULL_W / GDO_SKULL_H, i, 0xFFFFFFFFu, GDO_OP_SKULL);
	i = px(42 * 5 / 4) / 10 > 0 ? px(42 * 5 / 4) / 10 : 1;	/* the title's letters are whole pixels, eight high */
	text(left + px(94), mid - 4 * i, i, GDO_C_EDGE, "GAME OR DIE OPTIONS", -1);
	s_o->op[s_o->count - 1].style = GDO_OP_TITLE;
	i = keycap(right, mid, gdo_menu_button(), "Close");
	hit(i, mid - px(24), right - i, px(48), GDO_HIT_CLOSE, 0, 0);

	top = y0 + px(142);
	bottom = y0 + h - px(134);
	list_h = bottom - top;
	prow = pages * px(54) > list_h ? list_h / pages : px(54);	/* more pages than fit: closer together */
	for (i = 0; i < pages; i++) {	/* a long name (Doom VR's "Hands and Weapons") makes the list as wide as it needs */
		const char *t = gdo_page_name(i);
		const int need = px(42) + face_width(t, (int)strlen(t), size, 1) + px(20);
		if (need > col)
			col = need;
	}
	for (i = 0; i < pages; i++) {
		const int y = top + i * prow, cur = i == v->page, psize = prow < size * 3 / 2 ? prow * 2 / 3 : size;
		if (cur && v->focus == 0) {
			rect(left, y, col, prow, GDO_C_SEL);
			outline(left, y, col, prow, px(4), GDO_C_EDGE);
		}
		if (cur)
			shape(left + px(14), y + prow / 2 - px(8), px(16), px(16), GDO_C_GOLD, GDO_OP_RIGHT);
		hit(left, y, col, prow, GDO_HIT_PAGE, i, 0);
		face(left + px(42), y + prow / 2, psize, cur, cur ? GDO_C_GOLD : GDO_C_SOFT, gdo_page_name(i), -1);
	}
	wide_rows(left + col + px(26), right - left - col - px(26), top, row, list_h / row, size);

	/* what the row does, and the buttons */
	sel = v->focus == 1 && gdo_nth_selectable(v->page, v->sel) >= 0 ? gdo_entry_at(gdo_nth_selectable(v->page, v->sel)) : NULL;
	rect(left, bottom + px(10), right - left, px(4), 0x333844FFu);
	mid = bottom + px(68);
	i = keycap(right, mid, plat == GDO_PLAT_VR ? gdo_back_button() : "B", "Back");
	if (sel && sel->kind == GDO_SLIDER)	/* A does nothing on it */
		i = keycap(i - px(26), mid, "Left / Right", "Change");
	else
		i = keycap(i - px(26), mid, plat == GDO_PLAT_PC ? "A / Enter" : plat == GDO_PLAT_VR ? gdo_ok_button() : "A", "Choose");
	{
		const int note = note_now(sel);
		const char *t = note ? v->note : gdo_words(help_now(sel), words, sizeof(words));
		const int hs = px(27), pitch = px(34), room = i - px(40) - left, before = s_o->count, used = s_o->used;
		const int lines = face_wrapped(left, 0, hs, pitch, GDO_C_TEXT, t, room, 3);
		s_o->count = before;	/* measured; now in the middle */
		s_o->used = used;
		face_wrapped(left, mid - (lines - 1) * pitch / 2, hs, pitch, note || (v->confirm == sel && sel) ? GDO_C_GOLD : GDO_C_TEXT, t, room, 3);
	}
}

/* the first start's hint and the notes, in the same frame */
static void wide_line(int sw, int mid, const char *t, unsigned a)
{
	const int size = px(28), w = face_width(t, (int)strlen(t), size, 0) + px(56), h = px(60), x = (sw - w) / 2;
	const uint32_t f = ~0xFFu;
	rect(x + w, mid - h / 2 + px(8), px(8), h, (GDO_C_ACCENT & f) | a);
	rect(x + px(8), mid + h / 2, w - px(8), px(8), (GDO_C_ACCENT & f) | a);
	rect(x, mid - h / 2, w, h, (GDO_C_PANEL & f) | a);
	outline(x, mid - h / 2, w, h, px(4), (GDO_C_EDGE & f) | a);
	face(x + px(28), mid, size, 0, (GDO_C_TEXT & f) | a, t, -1);
}

/* the narrow layout, for a small picture: one page at a time, "< Display >" over its options */
static void draw_narrow(int sw, int sh, int s)
{
	const gdo_view *v = gdo_view_now();
	const int cw = GDO_CELL_W * s, row = 12 * s;
	int cols = sw / cw - 2, w, h, x0, y0, list_rows;
	const gdo_entry *sel;
	char buf[96], words[1024];
	if (cols < 20)
		cols = 20;
	w = cols * cw;
	if (w > sw)
		w = sw;
	h = sh - 2 * row > 10 * row ? sh - 2 * row : sh;
	if (h > 20 * row)
		h = 20 * row;
	x0 = (sw - w) / 2;
	y0 = (sh - h) / 2;
	list_rows = (h - 7 * row) / row;
	if (list_rows < 3)
		list_rows = 3;
	rect(0, 0, sw, sh, GDO_C_DIM);
	frame_box(x0, y0, w, h, s);
	text(x0 + cw, y0 + row / 3, s, GDO_C_ACCENT, "GAME OR DIE OPTIONS", cols - 2);
	snprintf(buf, sizeof(buf), v->sub ? "%s > %s" : "< %s >", gdo_page_name(v->page), v->sub ? v->sub : "");
	if (v->focus == 0)
		rect(x0 + cw, y0 + row * 4 / 3 - 2 * s, w - 2 * cw, row, GDO_C_SEL);
	hit(x0 + cw, y0 + row * 4 / 3 - 2 * s, (w - 2 * cw) / 2, row, GDO_HIT_PREV_PAGE, 0, 0);
	hit(x0 + cw + (w - 2 * cw) / 2, y0 + row * 4 / 3 - 2 * s, (w - 2 * cw) / 2, row, GDO_HIT_NEXT_PAGE, 0, 0);
	text(x0 + (w - (int)strlen(buf) * cw) / 2, y0 + row * 4 / 3, s, GDO_C_TEXT, buf, cols - 2);
	draw_rows(x0, w, y0 + row * 5 / 2, s, cw, row, list_rows, 1);
	sel = v->focus == 1 && gdo_nth_selectable(v->page, v->sel) >= 0 ? gdo_entry_at(gdo_nth_selectable(v->page, v->sel)) : NULL;
	rect(x0 + cw, y0 + h - 4 * row, w - 2 * cw, s, GDO_C_SEL_DIM);
	wrapped(x0 + cw, y0 + h - 4 * row + row / 3, s, row, note_now(sel) ? GDO_C_GOLD : GDO_C_TEXT,
		note_now(sel) ? v->note : gdo_words(help_now(sel), words, sizeof(words)), cols - 2, 2, 1);
	text(x0 + cw, y0 + h - row - row / 3, s, GDO_C_SOFT, buttons_line(), cols - 2);
}

static void draw_hint(int sw, int sh, int s)
{
	const gdo_view *v = gdo_view_now();
	char t[96];
	const int cw = GDO_CELL_W * s;
	int n, w, h, x, y, fade;
	uint32_t a;
	snprintf(t, sizeof(t), "%s: Game Or Die Options", gdo_menu_button());
	n = (int)strlen(t);
	w = (n + 2) * cw;
	h = 15 * s;
	x = (sw - w) / 2;
	y = sh - h - 6 * s;
	fade = 300 - v->hint_frames;
	a = fade >= 60 ? 255u : (uint32_t)(fade * 255 / 60);
	rect(x, y, w, h, (GDO_C_PANEL & 0xFFFFFF00u) | (a * 0xD0u / 255u));
	rect(x, y, w, s, (GDO_C_EDGE & 0xFFFFFF00u) | a);
	text(x + cw, y + 3 * s, s, (GDO_C_TEXT & 0xFFFFFF00u) | a, t, -1);
}

static void draw_note(int sw, int s)
{
	const gdo_view *v = gdo_view_now();
	const int cw = GDO_CELL_W * s, row = GDO_CELL_H * s + 3 * s;
	const int w = ((int)strlen(v->note) + 2) * cw, x = (sw - w) / 2;
	rect(x, row, w, row + s * 2, GDO_C_PANEL);
	rect(x, row, w, s, GDO_C_EDGE);
	text(x + cw, row + s * 4, s, GDO_C_TEXT, v->note, -1);
}

static int s_still;	/* gdo_draw_notes: no time counted */

int gdo_draw_notes(int sw, int sh, gdo_ops *out)
{
	int n;
	out->count = 0;
	out->used = 0;
	if (gdo_view_now()->open)
		return 0;
	s_still = 1;
	n = gdo_draw(sw, sh, out);
	s_still = 0;
	return n;
}

int gdo_draw(int sw, int sh, gdo_ops *out)
{
	const gdo_view *v = gdo_view_now();
	int s, wide;
	out->count = 0;
	out->used = 0;
	if (sw <= 0 || sh <= 0)
		return 0;
	s_o = out;
	s_nhit = 0;
	memset(s_area, 0, sizeof(s_area));
	s_rows_end = 0;
	/* the wide layout where its lettering can be read (the size it was drawn for is 1080 high, and no narrower than 4:3);
	 * under that, the narrow one in the pixel font at a whole multiple, so its pixels stay sharp */
	s_unit = sh * UNIT_ONE / 1080 < sw * UNIT_ONE / 1400 ? sh * UNIT_ONE / 1080 : sw * UNIT_ONE / 1400;
	wide = sh >= 400 && sw >= 520;
	s = sh / (v->large ? 192 : 240) > 0 ? sh / (v->large ? 192 : 240) : 1;
	while (s > 1 && sw / (GDO_CELL_W * s) < 40)
		s--;
	if (v->open) {
		gdo_view_narrow(!wide);
		if (wide)
			draw_wide(sw, sh);
		else
			draw_narrow(sw, sh, s);
	} else {
		if (v->hint && v->hint_frames < 300) {
			if (wide) {
				char t[96];
				const int fade = 300 - v->hint_frames;
				snprintf(t, sizeof(t), "%s: Game Or Die Options", gdo_menu_button());
				wide_line(sw, sh - px(70), t, fade >= 60 ? 255u : (unsigned)(fade * 255 / 60));
			} else
				draw_hint(sw, sh, s);
			if (!s_still)
				gdo_hint_tick();
		}
		if (v->note_frames > 0) {
			if (wide)
				wide_line(sw, px(80), v->note, 255u);
			else
				draw_note(sw, s);
			if (!s_still)
				gdo_note_tick();
		}
	}
	return out->count;
}

/* --- painting ------------------------------------------------------------------------------------------------ */
static uint32_t pack(int order, unsigned r, unsigned g, unsigned b)
{
	return 0xFF000000u | (order == GDO_XBGR ? b << 16 | g << 8 | r : r << 16 | g << 8 | b);
}

static void blend(uint32_t *p, uint32_t rgba, unsigned a, int order)	/* a: 0-255, in place of rgba's own */
{
	const uint32_t c = pack(order, rgba >> 24, (rgba >> 16) & 0xFFu, (rgba >> 8) & 0xFFu), d = *p;
	uint32_t rb, g;
	a += a >> 7;		/* 0-256 */
	rb = ((c & 0xFF00FFu) * a + (d & 0xFF00FFu) * (256u - a) + 0x800080u) >> 8;
	g = ((c & 0x00FF00u) * a + (d & 0x00FF00u) * (256u - a) + 0x8000u) >> 8;
	*p = 0xFF000000u | (rb & 0xFF00FFu) | (g & 0x00FF00u);
}

static void fill(uint32_t *px, int w, int h, int pitch, int x, int y, int rw, int rh, uint32_t c, int order)
{
	int i, j;
	if (x < 0) { rw += x; x = 0; }
	if (y < 0) { rh += y; y = 0; }
	if (x + rw > w) rw = w - x;
	if (y + rh > h) rh = h - y;
	for (j = 0; j < rh; j++) {
		uint32_t *p = px + (y + j) * pitch + x;
		if ((c & 0xFFu) == 0xFFu) {
			const uint32_t solid = pack(order, c >> 24, (c >> 16) & 0xFFu, (c >> 8) & 0xFFu);
			for (i = 0; i < rw; i++)
				p[i] = solid;
		} else
			for (i = 0; i < rw; i++)
				blend(&p[i], c, c & 0xFFu, order);
	}
}

typedef struct canvas { uint32_t *px; int w, h, pitch, order; } canvas;

/* one letter, any size, from the big one in gdo_art.h: each pixel the average of what it covers there */
static void letter(const canvas *cv, int x16, int y, int size, int bold, unsigned char ch, uint32_t c)
{
	const gdo_glyph *g = glyph(bold, ch);
	const uint8_t *bits = (const uint8_t *)(bold ? k_bold_bits : k_medium_bits) + g->at;
	const int stride = (g->w + 1) / 2;
	const int step = GDO_FACE_EM * 256 / size;		/* source 1/256ths a pixel */
	const int span = step < 256 ? 256 : step;		/* bigger than baked: smoothed across one */
	const int x0 = (x16 * GDO_FACE_EM / size + g->x * 16) / 16;	/* (source pixels, for the range only) */
	int dx = (x16 + g->x * 16 * size / GDO_FACE_EM) / 16 - 1, dy = y + g->y * size / GDO_FACE_EM - 1, i, j;
	const int dx1 = (x16 + (g->x + g->w) * 16 * size / GDO_FACE_EM) / 16 + 2, dy1 = y + (g->y + g->h) * size / GDO_FACE_EM + 2;
	(void)x0;
	if (g->w <= 0)
		return;
	for (j = dy; j < dy1; j++) {
		const int sy = (j - y) * step + (step - span) / 2 - g->y * 256;
		if (j < 0 || j >= cv->h || sy + span <= 0 || sy >= g->h * 256)
			continue;
		for (i = dx; i < dx1; i++) {
			const int sx = (i * 16 - x16) * step / 16 + (step - span) / 2 - g->x * 256;
			unsigned sum = 0, a;
			int u, v;
			if (i < 0 || i >= cv->w || sx + span <= 0 || sx >= g->w * 256)
				continue;
			for (v = sy < 0 ? 0 : sy >> 8; v < g->h && v * 256 < sy + span; v++) {
				const int ya = v * 256 > sy ? v * 256 : sy, yb = (v + 1) * 256 < sy + span ? (v + 1) * 256 : sy + span;
				unsigned line = 0;
				for (u = sx < 0 ? 0 : sx >> 8; u < g->w && u * 256 < sx + span; u++) {
					const int xa = u * 256 > sx ? u * 256 : sx, xb = (u + 1) * 256 < sx + span ? (u + 1) * 256 : sx + span;
					line += ((bits[v * stride + u / 2] >> ((u & 1) * 4)) & 15u) * (unsigned)(xb - xa);
				}
				sum += (line >> 4) * (unsigned)(yb - ya);
			}
			a = (unsigned)((unsigned long long)sum * 16u * 255u / (15ull * (unsigned)span * (unsigned)span));
			a = (a > 255u ? 255u : a) * (c & 0xFFu) / 255u;
			if (a)
				blend(&cv->px[j * cv->pitch + i], c, a, cv->order);
		}
	}
}

/* the title as the logo's letters are: blue to orange, a white edge, a teal shadow */
static void title(const canvas *cv, const gdo_op *op, const char *t)
{
	static const uint32_t ramp[8] = { 0x4326FFFFu, 0x5A2BDDFFu, 0x7630B8FFu, 0x92368FFFu, 0xAD3C70FFu, 0xC84552FFu, 0xE45030FFu, 0xFF5A0AFFu };
	const int s = op->scale, edge = (s + 1) / 3 > 0 ? (s + 1) / 3 : 1, drop = s;
	int pass, n, r, b;
	for (pass = 0; pass < 3; pass++)
		for (n = 0; n < op->len; n++) {
			const uint8_t *g = NULL;
			for (r = 0; r < (int)(sizeof(k_title) / sizeof(k_title[0])); r++)
				if (k_title[r].c == t[n])
					g = k_title[r].row;
			for (r = 0; g && r < 8; r++)
				for (b = 0; b < 8; b++) {
					const int x = op->x + (n * 8 + b) * s, y = op->y + r * s;
					if (!(g[r] & (0x80 >> b)))
						continue;
					if (pass == 2)
						fill(cv->px, cv->w, cv->h, cv->pitch, x, y, s, s, ramp[r], cv->order);
					else
						fill(cv->px, cv->w, cv->h, cv->pitch, x - edge + (pass ? 0 : drop), y - edge + (pass ? 0 : drop), s + 2 * edge,
							s + 2 * edge, pass ? GDO_C_EDGE : GDO_C_ACCENT, cv->order);
				}
		}
}

/* the skull, in its own colors, smaller (or bigger) by averaging */
static void skull(const canvas *cv, const gdo_op *op)
{
	const uint8_t *src = (const uint8_t *)k_skull;
	int i, j;
	for (j = 0; j < op->h; j++)
		for (i = 0; i < op->w; i++) {
			int x0 = i * GDO_SKULL_W / op->w, x1 = (i + 1) * GDO_SKULL_W / op->w, y0 = j * GDO_SKULL_H / op->h;
			int y1 = (j + 1) * GDO_SKULL_H / op->h, x, y;
			unsigned r = 0, g = 0, b = 0, a = 0, n = 0;
			x1 = x1 > x0 ? x1 : x0 + 1;
			y1 = y1 > y0 ? y1 : y0 + 1;
			for (y = y0; y < y1; y++)
				for (x = x0; x < x1; x++, n++) {
					const uint8_t *p = src + (y * GDO_SKULL_W + x) * 4;
					r += p[0] * (unsigned)p[3]; g += p[1] * (unsigned)p[3]; b += p[2] * (unsigned)p[3]; a += p[3];
				}
			if (a && op->x + i >= 0 && op->x + i < cv->w && op->y + j >= 0 && op->y + j < cv->h)
				blend(&cv->px[(op->y + j) * cv->pitch + op->x + i], r / a << 24 | g / a << 16 | b / a << 8, a / n, cv->order);
		}
}

static void arrow(const canvas *cv, const gdo_op *op)	/* a filled triangle, its edge smoothed */
{
	int i, j;
	for (j = 0; j < op->h; j++) {
		const int off = 2 * j + 1 > op->h ? 2 * j + 1 - op->h : op->h - 2 * j - 1;
		const int len = (op->h - off) * op->w * 256 / op->h;
		for (i = 0; i < op->w; i++) {
			int a = len - i * 256;
			const int x = op->x + (op->style == GDO_OP_RIGHT ? i : op->w - 1 - i), y = op->y + j;
			a = a < 0 ? 0 : a > 255 ? 255 : a;
			if (a && x >= 0 && x < cv->w && y >= 0 && y < cv->h)
				blend(&cv->px[y * cv->pitch + x], op->rgba, (unsigned)a * (op->rgba & 0xFFu) / 255u, cv->order);
		}
	}
}

void gdo_paint(const gdo_ops *ops, uint32_t *px, int w, int h, int pitch, int order)
{
	canvas cv;
	int k;
	cv.px = px; cv.w = w; cv.h = h; cv.pitch = pitch; cv.order = order;
	for (k = 0; k < ops->count; k++) {
		const gdo_op *op = &ops->op[k];
		int n;
		if (op->text < 0) {
			if (op->style == GDO_OP_SKULL)
				skull(&cv, op);
			else if (op->style == GDO_OP_LEFT || op->style == GDO_OP_RIGHT)
				arrow(&cv, op);
			else
				fill(px, w, h, pitch, op->x, op->y, op->w, op->h, op->rgba, order);
			continue;
		}
		if (op->style == GDO_OP_TITLE) {
			title(&cv, op, ops->text + op->text);
			continue;
		}
		if (op->style == GDO_OP_FACE || op->style == GDO_OP_BOLD) {
			const int bold = op->style == GDO_OP_BOLD;
			int x16 = op->x * 16;
			for (n = 0; n < op->len; n++) {
				const unsigned char ch = (unsigned char)ops->text[op->text + n];
				letter(&cv, x16, op->y, op->size, bold, ch, op->rgba);
				x16 += glyph(bold, ch)->adv * op->size / GDO_FACE_EM;
			}
			continue;
		}
		for (n = 0; n < op->len; n++) {
			unsigned char ch = (unsigned char)ops->text[op->text + n];
			int r, b;
			if (ch < 32 || ch > 127)
				ch = '?';
			for (r = 0; r < GDO_FONT_H; r++)
				for (b = 0; b < GDO_FONT_W; b++)
					if (kGdoFont[ch - 32][r] & (0x10 >> b))
						fill(px, w, h, pitch, op->x + (n * GDO_CELL_W + b) * op->scale, op->y + r * op->scale,
							op->scale, op->scale, op->rgba, order);
		}
	}
}
