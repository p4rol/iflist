/*
 * Copyright (c) 2024-2026 p4rol
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/*
 * render.c: print the rows as an aligned table, in one of two views: the
 * normal table, and the traffic view of iflist -r.
 */
#include <stdio.h>
#include <string.h>

#include "iflist.h"

/* Every column either view shows; headers[] is in this order. */
enum {
	C_NAME, C_MAC, C_IP, C_MASK, C_SIZE, C_SPEED, C_ADMIN, C_LINK,
	C_TYPE, C_IN_PPS, C_OUT_PPS, C_IN_RATE, C_OUT_RATE, NCOLS
};

static const char *headers[NCOLS] = {
	"Interface", "MAC-Address", "IPv4-Address", "Netmask",
	"Network-Size", "Link-Speed", "Admin", "Link", "Type",
	"In-Pkt/s", "Out-Pkt/s", "In-Rate", "Out-Rate"
};

/* The columns of a view, in order; the rate columns are right-aligned. */
struct view {
	int	 n;
	int	 col[NCOLS];
};

static const struct view table_view = {
	9, { C_NAME, C_MAC, C_IP, C_MASK, C_SIZE, C_SPEED, C_ADMIN, C_LINK,
	    C_TYPE }
};

static const struct view traffic_view = {
	9, { C_NAME, C_SPEED, C_ADMIN, C_LINK, C_IN_PPS, C_OUT_PPS,
	    C_IN_RATE, C_OUT_RATE, C_TYPE }
};

static int
right_aligned(int c)
{
	return c >= C_IN_PPS && c <= C_OUT_RATE;
}

/* "N/A" prints as "-". */
static const char *
shown(const char *s)
{
	return strcmp(s, "N/A") == 0 ? "-" : s;
}

#define FIELDSIZ	40	/* longer than any field of struct ifl_iface */

/*
 * The text printed in each column of a row, in buf. A byte outside
 * printable ASCII prints as "?", so that a name cannot send control
 * sequences to the terminal or throw the columns out of line. (Kernel
 * names are ASCII; fixtures and the fuzzer need not be.)
 */
static void
row_fields(const struct ifl_iface *f, char buf[NCOLS][FIELDSIZ])
{
	const char *col[NCOLS];
	char *d;
	const unsigned char *s;
	int c;

	col[C_NAME] = f->name;
	/* A VLAN or PPPoE child shows its parent in the MAC column. */
	col[C_MAC] = f->parent != NULL ? f->parent->name : f->mac;
	col[C_IP] = f->ip;
	col[C_MASK] = f->netmask;
	col[C_SIZE] = f->netsize_text;
	col[C_SPEED] = f->speed;
	col[C_ADMIN] = f->admin;
	col[C_LINK] = f->link;
	col[C_TYPE] = f->type;
	col[C_IN_PPS] = f->in_pps;
	col[C_OUT_PPS] = f->out_pps;
	col[C_IN_RATE] = f->in_rate;
	col[C_OUT_RATE] = f->out_rate;
	for (c = 0; c < NCOLS; c++) {
		s = (const unsigned char *)(c == C_NAME ? col[c] :
		    shown(col[c]));
		for (d = buf[c]; *s != '\0' && d < buf[c] + FIELDSIZ - 1; s++)
			*d++ = *s >= 0x20 && *s < 0x7f ? (char)*s : '?';
		*d = '\0';
	}
}

/* One line: the cells of view v, padded to their widths, then eol. */
static void
line(FILE *fp, const struct view *v, const int *width,
    char text[NCOLS][FIELDSIZ], const char *eol)
{
	int k, c;

	for (k = 0; k < v->n; k++) {
		c = v->col[k];
		if (right_aligned(c))
			fprintf(fp, "%*s", width[c], text[c]);
		else
			fprintf(fp, "%-*s", width[c], text[c]);
		if (k < v->n - 1)
			fputc(' ', fp);
	}
	fputs(eol, fp);
}

/*
 * The rows in view v, each line ended by eol. Without the header (header
 * 0) the columns keep the widths they would have with it, so they line up
 * the same way. The rate columns are at least minrate wide. Returns the
 * number of lines.
 */
static size_t
render(FILE *fp, const struct ifl_list *l, int header, const struct view *v,
    int minrate, const char *eol)
{
	char text[NCOLS][FIELDSIZ];
	int width[NCOLS], len, c, k;
	size_t i;

	for (c = 0; c < NCOLS; c++) {
		width[c] = (int)strlen(headers[c]);
		if (c >= C_IN_RATE && c <= C_OUT_RATE && width[c] < minrate)
			width[c] = minrate;
	}
	for (i = 0; i < l->n; i++) {
		row_fields(l->v[i], text);
		for (c = 0; c < NCOLS; c++)
			if ((len = (int)strlen(text[c])) > width[c])
				width[c] = len;
	}

	if (header) {
		for (c = 0; c < NCOLS; c++)
			snprintf(text[c], FIELDSIZ, "%s", headers[c]);
		line(fp, v, width, text, eol);
		/* Widths are below FIELDSIZ: fields are cut to fit. */
		for (c = 0; c < NCOLS; c++) {
			for (k = 0; k < width[c]; k++)
				text[c][k] = '-';
			text[c][k] = '\0';
		}
		line(fp, v, width, text, eol);
	}

	for (i = 0; i < l->n; i++) {
		row_fields(l->v[i], text);
		line(fp, v, width, text, eol);
	}
	return l->n + (header ? 2 : 0);
}

void
ifl_render_table(FILE *fp, const struct ifl_list *l, int header)
{
	(void)render(fp, l, header, &table_view, 0, "\n");
}

/* iflist -r: speed, state and the traffic over the interval. */
size_t
ifl_render_traffic(FILE *fp, const struct ifl_list *l, int header,
    int minrate, const char *eol)
{
	return render(fp, l, header, &traffic_view, minrate, eol);
}
