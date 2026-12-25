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
 * failalloc.h: forced into every source of the allocation-failure test
 * build (cc -include tests/failalloc.h). malloc, calloc and realloc go
 * through counters in tests/failalloc.c, which can fail the Nth call.
 */
#ifndef IFL_FAILALLOC_H
#define IFL_FAILALLOC_H

#include <stddef.h>
#include <stdlib.h>

void	*ifl_fa_malloc(size_t);
void	*ifl_fa_calloc(size_t, size_t);
void	*ifl_fa_realloc(void *, size_t);

#define malloc(n)	ifl_fa_malloc(n)
#define calloc(n, m)	ifl_fa_calloc(n, m)
#define realloc(p, n)	ifl_fa_realloc(p, n)

#endif
