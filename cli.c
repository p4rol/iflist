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
 * cli.c: options, selection, output and exit status, shared by iflist and
 * iflist-fixture, so that fixture cases test the command line too. Only
 * reading the interfaces differs: the caller passes a loader and, for -w,
 * a stepper.
 *
 *	iflist [-HhruVw] [-c count] [-i seconds] [interface ...]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "iflist.h"

#define USAGE	"usage: iflist [-HhruVw] [-c count] [-i seconds] " \
		"[interface ...]\n"

/*
 * -u on a terminal: the ANSI (VT100) codes that move the cursor up N lines
 * to the start of the line, clear to the end of a line, and clear from
 * the cursor to the end of the screen.
 */
#define CURSOR_UP	"\r\033[%zuA"
#define CLEAR_EOL	"\033[K\n"
#define CLEAR_REST	"\033[J"

struct opts {
	int	  header;	/* -H clears it */
	int	  help;		/* -h */
	int	  rates;	/* -r, -w or -u */
	int	  inplace;	/* -u */
	int	  version;	/* -V */
	int	  watch;	/* -w, or -u */
	unsigned int interval;	/* -i; 0 when not given */
	unsigned long count;	/* -c; 0 when not given: no end */
	char	**names;	/* interfaces to show; all when none */
	int	  nnames;
};

static int
usage_error(FILE *err, const char *msg, int c)
{
	fprintf(err, "iflist: %s -- %c\n", msg, c);
	fputs(USAGE, err);
	return -1;
}

static int
value_error(FILE *err, const char *msg)
{
	fprintf(err, "iflist: %s\n", msg);
	fputs(USAGE, err);
	return -1;
}

/* A whole number from 1 to max, digits only; 0 if not. */
static unsigned long
parse_whole(const char *s, unsigned long max)
{
	unsigned long v = 0;

	if (*s == '\0')
		return 0;
	for (; *s != '\0'; s++) {
		if (*s < '0' || *s > '9')
			return 0;
		v = v * 10 + (unsigned long)(*s - '0');
		if (v > max)
			return 0;
	}
	return v;
}

/*
 * Flags may be grouped (-Hr); "--" ends them; the first argument that
 * does not start with "-" ends them too. -c and -i take the rest of their
 * argument (-i5, -ri5) or the next one (-i 5). Done by hand rather than
 * with getopt(3), which differs between systems in ways that matter here
 * (resetting, reordering arguments).
 */
static int
parse_opts(int argc, char *argv[], struct opts *o, FILE *err)
{
	const char *p, *val;
	char msg[80];
	int i;

	memset(o, 0, sizeof(*o));
	o->header = 1;
	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--") == 0) {
			i++;
			break;
		}
		if (argv[i][0] != '-' || argv[i][1] == '\0')
			break;
		for (p = argv[i] + 1; *p != '\0'; p++) {
			switch (*p) {
			case 'H':
				o->header = 0;
				break;
			case 'h':
				o->help = 1;
				break;
			case 'c':
			case 'i':
				if (p[1] != '\0')
					val = p + 1;
				else if (i + 1 < argc)
					val = argv[++i];
				else
					return usage_error(err,
					    "option requires an argument", *p);
				if (*p == 'i' && (o->interval = (unsigned int)
				    parse_whole(val, IFL_INTERVAL_MAX)) == 0) {
					snprintf(msg, sizeof(msg), "-i needs whole "
					    "seconds from 1 to %d",
					    IFL_INTERVAL_MAX);
					return value_error(err, msg);
				}
				if (*p == 'c' && (o->count =
				    parse_whole(val, IFL_COUNT_MAX)) == 0) {
					snprintf(msg, sizeof(msg), "-c needs a whole "
					    "number from 1 to %d", IFL_COUNT_MAX);
					return value_error(err, msg);
				}
				/* The value ends this argument. */
				p += strlen(p) - 1;
				break;
			case 'r':
				o->rates = 1;
				break;
			case 'u':
				o->inplace = o->watch = o->rates = 1;
				break;
			case 'V':
				o->version = 1;
				break;
			case 'w':
				o->watch = o->rates = 1;
				break;
			default:
				return usage_error(err, "unknown option", *p);
			}
		}
	}
	if (o->interval != 0 && !o->rates)
		return value_error(err, "-i needs -r, -u or -w");
	if (o->count != 0 && !o->watch)
		return value_error(err, "-c needs -u or -w");
	if (o->rates && o->interval == 0)
		o->interval = 1;
	o->names = argv + i;
	o->nnames = argc - i;
	return 0;
}

/* Interfaces named but not in l; each one gets a message. */
static int
missing_names(const struct ifl_list *l, const struct opts *o, FILE *err)
{
	int m, missing = 0;

	for (m = 0; m < o->nnames; m++) {
		if (ifl_find(l, o->names[m]) == NULL) {
			fprintf(err, "iflist: %s: no such interface\n",
			    o->names[m]);
			missing = 1;
		}
	}
	return missing;
}

static int
flush_out(FILE *out, FILE *err)
{
	if (fflush(out) == EOF || ferror(out)) {
		fputs("iflist: cannot write the output\n", err);
		return -1;
	}
	return 0;
}

/*
 * -w: one traffic table for each reading the stepper gives, with the rates
 * since the reading before it, so that the intervals join up: each one
 * starts where the one before ended. The rows are base's interfaces that
 * the reading still has, with their kind, parents and speed from base,
 * and the interfaces made since, as the reading has them.
 * A named interface must be in base: one that is not ends the run before
 * the first table. With -u on a terminal (rd->tty) each table is written
 * over the one before; otherwise, as with -w, it scrolls.
 */
static int
watch(const struct opts *o, const struct ifl_readings *rd, ifl_stepper step,
    void *ctx, FILE *out, FILE *err)
{
	struct ifl_list l;
	struct ifl_raw *prev, *cur, *merged;
	size_t nprev, ncur, nmerged;
	unsigned long tables;
	size_t lines = 0;
	uint64_t ns;
	int inplace = o->inplace && rd->tty;
	char when[IFL_WHENSIZ];
	int rc = IFL_EXIT_OK, missing;

	if (ifl_build(rd->raw, rd->n, &l) == -1) {
		fputs("iflist: out of memory\n", err);
		return IFL_EXIT_ERROR;
	}
	missing = missing_names(&l, o, err);
	ifl_list_free(&l);
	if (missing)
		return IFL_EXIT_NOTFOUND;

	prev = rd->raw;
	nprev = rd->n;
	for (tables = 0; o->count == 0 || tables < o->count; tables++) {
		cur = NULL;
		ncur = 0;
		rc = step(ctx, o->interval, &cur, &ncur, &ns, when,
		    sizeof(when));
		if (rc == IFL_STEP_END) {
			rc = IFL_EXIT_OK;
			break;
		}
		if (rc != IFL_EXIT_OK)
			break;
		if (ifl_refresh(rd->raw, rd->n, cur, ncur, &merged,
		    &nmerged) == -1) {
			ifl_raw_free(cur, ncur);
			goto nomem;
		}
		if (ifl_build(merged, nmerged, &l) == -1) {
			ifl_raw_free(merged, nmerged);
			ifl_raw_free(cur, ncur);
			goto nomem;
		}
		if (ifl_sort(&l) == -1 ||
		    ifl_select(&l, o->names, o->nnames) == -1) {
			ifl_list_free(&l);
			ifl_raw_free(merged, nmerged);
			ifl_raw_free(cur, ncur);
			goto nomem;
		}
		/* The rows index merged, not cur: its order is base's. */
		ifl_rates(&l, merged, nmerged, prev, nprev, ns);
		ifl_raw_free(merged, nmerged);
		if (inplace) {
			/* Back over the table before; clear what is left. */
			if (lines > 0)
				fprintf(out, CURSOR_UP, lines);
			fprintf(out, "%s" CLEAR_EOL, when);
			lines = 1 + ifl_render_traffic(out, &l, o->header,
			    IFL_RATE_STEADY, CLEAR_EOL);
			fputs(CLEAR_REST, out);
		} else {
			if (tables > 0)
				fputc('\n', out);
			fprintf(out, "%s\n", when);
			(void)ifl_render_traffic(out, &l, o->header,
			    IFL_RATE_STEADY, "\n");
		}
		ifl_list_free(&l);
		if (prev != rd->raw)
			ifl_raw_free(prev, nprev);
		prev = cur;
		nprev = ncur;
		if (flush_out(out, err) == -1) {
			rc = IFL_EXIT_ERROR;
			break;
		}
	}
	if (prev != rd->raw)
		ifl_raw_free(prev, nprev);
	return rc;

nomem:
	fputs("iflist: out of memory\n", err);
	if (prev != rd->raw)
		ifl_raw_free(prev, nprev);
	return IFL_EXIT_ERROR;
}

int
ifl_main(int argc, char *argv[], ifl_loader load, ifl_stepper step,
    void *ctx, FILE *out, FILE *err)
{
	struct ifl_readings rd;
	struct ifl_list l;
	struct opts o;
	int rc = IFL_EXIT_OK;

	if (parse_opts(argc, argv, &o, err) == -1)
		return IFL_EXIT_USAGE;
	if (o.help) {
		fputs(USAGE, out);
		return IFL_EXIT_OK;
	}
	if (o.version) {
		fprintf(out, "iflist %s\n", IFLIST_VERSION);
		return IFL_EXIT_OK;
	}

	memset(&rd, 0, sizeof(rd));
	if ((rc = load(ctx, o.inplace ? IFL_LOAD_INPLACE : o.watch ?
	    IFL_LOAD_WATCH : o.rates ? IFL_LOAD_TWO : IFL_LOAD_ONE,
	    o.interval, &rd)) != IFL_EXIT_OK)
		return rc;
	if (o.watch) {
		rc = watch(&o, &rd, step, ctx, out, err);
		ifl_readings_free(&rd);
		return rc;
	}
	if (ifl_build(rd.raw, rd.n, &l) == -1) {
		fputs("iflist: out of memory\n", err);
		ifl_readings_free(&rd);
		return IFL_EXIT_ERROR;
	}
	if (ifl_sort(&l) == -1)
		goto nomem;
	/* With one reading only, each interface is compared with itself. */
	if (o.rates)
		ifl_rates(&l, rd.raw, rd.n, rd.before ? rd.before : rd.raw,
		    rd.before ? rd.nbefore : rd.n, rd.elapsed_ns);

	if (missing_names(&l, &o, err))
		rc = IFL_EXIT_NOTFOUND;
	if (ifl_select(&l, o.names, o.nnames) == -1)
		goto nomem;

	if (l.n > 0 || o.nnames == 0) {
		if (o.rates)
			(void)ifl_render_traffic(out, &l, o.header, 0, "\n");
		else
			ifl_render_table(out, &l, o.header);
	}
	if (flush_out(out, err) == -1)
		rc = IFL_EXIT_ERROR;
	ifl_list_free(&l);
	ifl_readings_free(&rd);
	return rc;

nomem:
	fputs("iflist: out of memory\n", err);
	ifl_list_free(&l);
	ifl_readings_free(&rd);
	return IFL_EXIT_ERROR;
}
