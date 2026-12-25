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
 * replay_main.c: run fuzz_fixture's checks on files, without libFuzzer.
 *
 *	fuzz-replay file ...
 *
 * Used by "make test" on every fixture case, and to replay inputs the
 * fuzzer found on a system without libFuzzer, such as OpenBSD.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int	LLVMFuzzerTestOneInput(const uint8_t *, size_t);

int
main(int argc, char *argv[])
{
	unsigned char *buf;
	size_t len, cap;
	FILE *fp;
	int i;

	for (i = 1; i < argc; i++) {
		if ((fp = fopen(argv[i], "rb")) == NULL) {
			perror(argv[i]);
			return 1;
		}
		buf = NULL;
		len = cap = 0;
		for (;;) {
			if (len == cap) {
				unsigned char *nbuf;

				cap = cap ? cap * 2 : 4096;
				if ((nbuf = realloc(buf, cap)) == NULL) {
					perror("realloc");
					free(buf);
					fclose(fp);
					return 1;
				}
				buf = nbuf;
			}
			len += fread(buf + len, 1, cap - len, fp);
			if (feof(fp) || ferror(fp))
				break;
		}
		fclose(fp);
		LLVMFuzzerTestOneInput(buf, len);
		free(buf);
	}
	printf("fuzz checks: %d file%s\n", argc - 1, argc == 2 ? "" : "s");
	return 0;
}
