/*
 * Copyright © 2012 Philipp Brüschweiler
 *
 * Permission to use, copy, modify, distribute, and sell this software and its
 * documentation for any purpose is hereby granted without fee, provided that
 * the above copyright notice appear in all copies and that both that copyright
 * notice and this permission notice appear in supporting documentation, and
 * that the name of the copyright holders not be used in advertising or
 * publicity pertaining to distribution of the software without specific,
 * written prior permission.  The copyright holders make no representations
 * about the suitability of this software for any purpose.  It is provided "as
 * is" without express or implied warranty.
 *
 * THE COPYRIGHT HOLDERS DISCLAIM ALL WARRANTIES WITH REGARD TO THIS SOFTWARE,
 * INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS, IN NO
 * EVENT SHALL THE COPYRIGHT HOLDERS BE LIABLE FOR ANY SPECIAL, INDIRECT OR
 * CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE,
 * DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER
 * TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE
 * OF THIS SOFTWARE.
 */

/*
 * This is a small, hacky tool to extract cursors from a .pcf file.
 * The information about the file format has been gathered from
 * http://fontforge.org/pcf-format.html
 */

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))

struct glyph {
	char *name;
	int16_t left_bearing, right_bearing, ascent, descent;

	int16_t width, height;
	int16_t hotx, hoty;

	int32_t data_format;
	const char *data;
};

static struct {
	int32_t count;
	struct glyph *glyphs;
} extracted_font = {0, NULL};

#define PCF_PROPERTIES (1 << 0)
#define PCF_ACCELERATORS (1 << 1)
#define PCF_METRICS (1 << 2)
#define PCF_BITMAPS (1 << 3)
#define PCF_INK_METRICS (1 << 4)
#define PCF_BDF_ENCODINGS (1 << 5)
#define PCF_SWIDTHS (1 << 6)
#define PCF_GLYPH_NAMES (1 << 7)
#define PCF_BDF_ACCELERATORS (1 << 8)

#define PCF_DEFAULT_FORMAT 0x00000000
#define PCF_INKBOUNDS 0x00000200
#define PCF_ACCEL_W_INKBOUNDS 0x00000100
#define PCF_COMPRESSED_METRICS 0x00000100

#define PCF_FORMAT_MASK 0xffffff00
#define PCF_GLYPH_PAD_MASK 0x00000003
#define PCF_BYTE_MASK (1 << 2)
#define PCF_BIT_MASK (1 << 3)
#define PCF_GLYPH_PAD_4BYTE 2

struct pcf_header {
	unsigned char header[4];
	int32_t table_count;
	struct toc_entry {
		int32_t type;
		int32_t format;
		int32_t size;
		int32_t offset;
	} tables[];
};

struct compressed_metrics {
	uint8_t left_sided_bearing;
	uint8_t right_side_bearing;
	uint8_t character_width;
	uint8_t character_ascent;
	uint8_t character_descent;
};

struct uncompressed_metrics {
	int16_t left_sided_bearing;
	int16_t right_side_bearing;
	int16_t character_width;
	int16_t character_ascent;
	int16_t character_descent;
	uint16_t character_attributes;
};

struct metrics {
	int32_t format;
	union {
		struct {
			uint16_t count;
			struct compressed_metrics compressed_metrics[];
		} compressed;
		struct {
			int32_t count;
			struct uncompressed_metrics uncompressed_metrics[];
		} uncompressed;
	};
};

struct glyph_names {
	int32_t format;
	int32_t glyph_count;
	int32_t offsets[];
};

struct bitmaps {
	int32_t format;
	int32_t glyph_count;
	int32_t offsets[];
};

static bool
handle_compressed_metrics(const char *path, int32_t count,
                          const struct compressed_metrics *m, size_t table_size)
{
#if ENABLE_DEBUG
	fprintf(stderr, "metrics count: %d\n", count);
#endif
	size_t header_bytes = offsetof(struct metrics, compressed.compressed_metrics);
	if (count <= 0) {
		fprintf(stderr, "convert_font: %s: invalid compressed metrics count %d\n",
		        path, count);
		return false;
	}
	if ((size_t)count > (table_size - header_bytes) / sizeof(*m)) {
		fprintf(stderr, "convert_font: %s: compressed metrics table truncated\n",
		        path);
		return false;
	}

	extracted_font.glyphs = calloc((size_t)count, sizeof(struct glyph));
	if (!extracted_font.glyphs) {
		fprintf(stderr, "convert_font: %s: out of memory allocating %d glyphs\n",
		        path, count);
		return false;
	}
	extracted_font.count = count;

	for (int32_t i = 0; i < count; ++i) {
		struct glyph *glyph = &extracted_font.glyphs[i];
		glyph->left_bearing = ((int16_t)m[i].left_sided_bearing) - 0x80;
		glyph->right_bearing = ((int16_t)m[i].right_side_bearing) - 0x80;
		glyph->width = ((int16_t)m[i].character_width) - 0x80;
		glyph->ascent = ((int16_t)m[i].character_ascent) - 0x80;
		glyph->descent = ((int16_t)m[i].character_descent) - 0x80;

		/* computed stuff */
		glyph->height = glyph->ascent + glyph->descent;

		glyph->hotx = -glyph->left_bearing;
		glyph->hoty = glyph->ascent;
	}
	return true;
}

static bool
handle_metrics(const char *path, const void *metricbuf, size_t table_size)
{
	const struct metrics *metrics = metricbuf;
	if (table_size < sizeof(metrics->format)) {
		fprintf(stderr, "convert_font: %s: metrics table truncated\n", path);
		return false;
	}
#if ENABLE_DEBUG
	fprintf(stderr, "metric format: %x\n", metrics->format);
#endif
	if (metrics->format & PCF_BYTE_MASK) {
		fprintf(stderr, "convert_font: %s: MSBFirst metrics format 0x%x not supported\n",
		        path, (unsigned)metrics->format);
		return false;
	}

	if ((metrics->format & PCF_FORMAT_MASK) == PCF_DEFAULT_FORMAT) {
		fprintf(stderr, "convert_font: %s: uncompressed metrics format not yet supported\n",
		        path);
		return false;
	} else if ((metrics->format & PCF_FORMAT_MASK) == PCF_COMPRESSED_METRICS) {
		if (table_size < offsetof(struct metrics, compressed.compressed_metrics)) {
			fprintf(stderr, "convert_font: %s: compressed metrics header truncated\n",
			        path);
			return false;
		}
		return handle_compressed_metrics(path, (int32_t)metrics->compressed.count,
		                                 &metrics->compressed.compressed_metrics[0],
		                                 table_size);
	} else {
		fprintf(stderr, "convert_font: %s: incompatible metrics format 0x%x\n",
		        path, (unsigned)metrics->format);
		return false;
	}
}

static bool
handle_glyph_names(const char *path, const struct glyph_names *names,
                   size_t table_size)
{
	if (table_size < sizeof(*names)) {
		fprintf(stderr, "convert_font: %s: glyph names table truncated\n", path);
		return false;
	}
#if ENABLE_DEBUG
	fprintf(stderr, "glyph count %d\n", names->glyph_count);
	fprintf(stderr, "glyph names format %x\n", names->format);
#endif
	if (names->format & PCF_BYTE_MASK) {
		fprintf(stderr, "convert_font: %s: MSBFirst glyph names format 0x%x not supported\n",
		        path, (unsigned)names->format);
		return false;
	}

	if (!extracted_font.glyphs || names->glyph_count != extracted_font.count) {
		fprintf(stderr, "convert_font: %s: glyph names count %d does not match metrics count %d\n",
		        path, names->glyph_count, extracted_font.count);
		return false;
	}

	size_t offsets_count = (size_t)names->glyph_count + 1;
	if (offsets_count > (table_size - sizeof(*names)) / sizeof(int32_t)) {
		fprintf(stderr, "convert_font: %s: glyph names offsets table truncated\n",
		        path);
		return false;
	}
	size_t header_bytes = sizeof(*names) + offsets_count * sizeof(int32_t);
	size_t strings_size = table_size - header_bytes;
	const char *names_start = ((const char *)names) + header_bytes;

	for (int32_t i = 0; i < names->glyph_count; ++i) {
		int32_t start = names->offsets[i];
		int32_t end = names->offsets[i + 1];
		if (start < 0 || end < start || (size_t)end > strings_size) {
			fprintf(stderr, "convert_font: %s: invalid glyph name offset range [%d, %d] (strings size %zu)\n",
			        path, start, end, strings_size);
			return false;
		}
		size_t len = (size_t)(end - start);
		char *copy = calloc(1, len + 1);
		if (!copy) {
			fprintf(stderr, "convert_font: %s: out of memory allocating glyph name\n",
			        path);
			return false;
		}
		if (len > 0) {
			memcpy(copy, names_start + start, len);
		}
		free(extracted_font.glyphs[i].name);
		extracted_font.glyphs[i].name = copy;
	}
	return true;
}

static bool
handle_bitmaps(const char *path, const struct bitmaps *bitmaps,
               size_t table_size)
{
	if (table_size < sizeof(*bitmaps)) {
		fprintf(stderr, "convert_font: %s: bitmaps table truncated\n", path);
		return false;
	}
#if ENABLE_DEBUG
	fprintf(stderr, "bitmaps count %d\n", bitmaps->glyph_count);
	fprintf(stderr, "format %x\n", bitmaps->format);
#endif

	if (!extracted_font.glyphs || bitmaps->glyph_count != extracted_font.count) {
		fprintf(stderr, "convert_font: %s: bitmaps count %d does not match metrics count %d\n",
		        path, bitmaps->glyph_count, extracted_font.count);
		return false;
	}

	if ((bitmaps->format & PCF_FORMAT_MASK) != PCF_DEFAULT_FORMAT ||
	    (bitmaps->format & PCF_BYTE_MASK) ||
	    (bitmaps->format & PCF_BIT_MASK) ||
	    (bitmaps->format & PCF_GLYPH_PAD_MASK) != PCF_GLYPH_PAD_4BYTE) {
		fprintf(stderr, "convert_font: %s: bitmap format 0x%x not supported (requires LSBFirst, 4-byte row pad)\n",
		        path, (unsigned)bitmaps->format);
		return false;
	}

	size_t offsets_count = (size_t)bitmaps->glyph_count + 4;
	if (offsets_count > (table_size - sizeof(*bitmaps)) / sizeof(int32_t)) {
		fprintf(stderr, "convert_font: %s: bitmaps offsets table truncated\n",
		        path);
		return false;
	}
	size_t header_bytes = sizeof(*bitmaps) + offsets_count * sizeof(int32_t);
	size_t bitmaps_size = table_size - header_bytes;
	const char *bitmaps_start = ((const char *)bitmaps) + header_bytes;

	for (int32_t i = 0; i < bitmaps->glyph_count; ++i) {
		int32_t offset = bitmaps->offsets[i];
		struct glyph *glyph = &extracted_font.glyphs[i];
		if (offset < 0 || (size_t)offset > bitmaps_size) {
			fprintf(stderr, "convert_font: %s: invalid bitmap offset %d (table data size %zu)\n",
			        path, offset, bitmaps_size);
			return false;
		}
		if (glyph->width > 0 && glyph->height > 0) {
			size_t stride = ((size_t)glyph->width + 31) / 32 * 4;
			if ((size_t)glyph->height > (bitmaps_size - (size_t)offset) / stride) {
				fprintf(stderr, "convert_font: %s: bitmap data for glyph %d exceeds table bounds\n",
				        path, i);
				return false;
			}
		}
		glyph->data_format = bitmaps->format;
		glyph->data = bitmaps_start + offset;
	}
	return true;
}

static bool
table_entry_in_bounds(const char *path, const struct toc_entry *entry,
                      size_t file_size)
{
	if (entry->offset < 0 || entry->size < 0 ||
	    (size_t)entry->offset > file_size ||
	    (size_t)entry->size > file_size - (size_t)entry->offset) {
		fprintf(stderr, "convert_font: %s: table type 0x%x (offset=%d size=%d) out of bounds (file size %zu)\n",
		        path, (unsigned)entry->type, entry->offset, entry->size,
		        file_size);
		return false;
	}
	return true;
}

static bool
handle_pcf(const char *path, const void *fontbuf, size_t file_size)
{
	const struct pcf_header *header = fontbuf;
	static const unsigned char pcf_magic[4] = {0x01, 'f', 'c', 'p'};

	if (file_size < sizeof(*header)) {
		fprintf(stderr, "convert_font: %s: file too small to be a PCF (%zu bytes)\n",
		        path, file_size);
		return false;
	}
	if (header->header[0] == 0x1f &&
	    (header->header[1] == 0x8b || header->header[1] == 0x9d)) {
		fprintf(stderr, "convert_font: %s: compressed PCF files are not supported\n",
		        path);
		return false;
	}
	if (memcmp(header->header, pcf_magic, sizeof(pcf_magic)) != 0) {
		fprintf(stderr, "convert_font: %s: invalid PCF magic\n", path);
		return false;
	}
#if ENABLE_DEBUG
	fprintf(stderr, "tablecount %d\n", header->table_count);
#endif
	if (header->table_count <= 0 ||
	    (size_t)header->table_count >
	        (file_size - sizeof(*header)) / sizeof(struct toc_entry)) {
		fprintf(stderr, "convert_font: %s: invalid or truncated PCF table count %d\n",
		        path, header->table_count);
		return false;
	}

	bool got_metrics = false, got_names = false, got_bitmaps = false;

	/* Parse metrics first so glyph count/dimensions are ready regardless of TOC order. */
	for (int32_t i = 0; i < header->table_count; ++i) {
		const struct toc_entry *entry = &header->tables[i];
#if ENABLE_DEBUG
		fprintf(stderr, "type: %d\n", entry->type);
#endif
		if (entry->type == PCF_METRICS) {
			if (!table_entry_in_bounds(path, entry, file_size)) {
				return false;
			}
			if (entry->format & PCF_BYTE_MASK) {
				fprintf(stderr, "convert_font: %s: MSBFirst metrics table not supported\n",
				        path);
				return false;
			}
			if (!handle_metrics(path,
			                    (const char *)fontbuf + (size_t)entry->offset,
			                    (size_t)entry->size)) {
				return false;
			}
			got_metrics = true;
		}
	}
	if (!got_metrics) {
		fprintf(stderr, "convert_font: %s: missing PCF_METRICS table\n", path);
		return false;
	}

	for (int32_t i = 0; i < header->table_count; ++i) {
		const struct toc_entry *entry = &header->tables[i];
		if (entry->type == PCF_GLYPH_NAMES) {
			if (!table_entry_in_bounds(path, entry, file_size)) {
				return false;
			}
			if (!handle_glyph_names(
			        path,
			        (const struct glyph_names *)((const char *)fontbuf +
			                                     (size_t)entry->offset),
			        (size_t)entry->size)) {
				return false;
			}
			got_names = true;
		} else if (entry->type == PCF_BITMAPS) {
			if (!table_entry_in_bounds(path, entry, file_size)) {
				return false;
			}
			if (!handle_bitmaps(
			        path,
			        (const struct bitmaps *)((const char *)fontbuf +
			                                 (size_t)entry->offset),
			        (size_t)entry->size)) {
				return false;
			}
			got_bitmaps = true;
		}
	}

	if (!got_names) {
		fprintf(stderr, "convert_font: %s: missing PCF_GLYPH_NAMES table\n",
		        path);
		return false;
	}
	if (!got_bitmaps) {
		fprintf(stderr, "convert_font: %s: missing PCF_BITMAPS table\n", path);
		return false;
	}
	return true;
}

static char
get_glyph_pixel(const struct glyph *glyph, int x, int y)
{
	int absx = glyph->hotx + x;
	int absy = glyph->hoty + y;

	if (!glyph->data || absx < 0 || absx >= glyph->width || absy < 0 ||
	    absy >= glyph->height) {
		return 0;
	}

	int stride = (glyph->width + 31) / 32 * 4;
	unsigned char block = (unsigned char)glyph->data[absy * stride + (absx / 8)];
	int idx = absx % 8;
	return (block >> idx) & 1;
}

static struct {
	uint32_t *data;
	size_t capacity, size;
} data_buffer;

static bool
init_data_buffer(void)
{
	data_buffer.data = malloc(sizeof(uint32_t) * 10);
	if (!data_buffer.data) {
		fprintf(stderr, "convert_font: out of memory initializing pixel buffer\n");
		return false;
	}
	data_buffer.capacity = 10;
	data_buffer.size = 0;
	return true;
}

static bool
add_pixel(uint32_t pixel)
{
	if (data_buffer.size == data_buffer.capacity) {
		if (data_buffer.capacity > SIZE_MAX / (2 * sizeof(uint32_t))) {
			fprintf(stderr, "convert_font: pixel buffer overflow\n");
			return false;
		}
		size_t new_capacity = data_buffer.capacity * 2;
		uint32_t *new_data =
		    realloc(data_buffer.data, sizeof(uint32_t) * new_capacity);
		if (!new_data) {
			fprintf(stderr, "convert_font: out of memory growing pixel buffer\n");
			return false;
		}
		data_buffer.capacity = new_capacity;
		data_buffer.data = new_data;
	}
	data_buffer.data[data_buffer.size++] = pixel;
	return true;
}

struct reconstructed_glyph {
	int32_t width, height;
	int32_t hotspot_x, hotspot_y;
	size_t offset;
	char *name;
};

static bool
reconstruct_glyph(const char *path, const struct glyph *cursor,
                  const struct glyph *mask, const char *name,
                  struct reconstructed_glyph *glyph)
{
	int minx = min(-cursor->hotx, -mask->hotx);
	int maxx = max(cursor->right_bearing, mask->right_bearing);

	int miny = min(-cursor->hoty, -mask->hoty);
	int maxy = max(cursor->height - cursor->hoty, mask->height - mask->hoty);

	int width = maxx - minx;
	int height = maxy - miny;

	if (width <= 0 || height <= 0) {
		fprintf(stderr, "convert_font: %s: cursor '%s' has non-positive size %dx%d\n",
		        path, name, width, height);
		return false;
	}

	glyph->name = strdup(name);
	if (!glyph->name) {
		fprintf(stderr, "convert_font: %s: out of memory copying cursor name\n",
		        path);
		return false;
	}
	glyph->width = width;
	glyph->height = height;
	glyph->hotspot_x = -minx;
	glyph->hotspot_y = -miny;
	glyph->offset = data_buffer.size;

	for (int y = miny; y < maxy; ++y) {
		for (int x = minx; x < maxx; ++x) {
			char alpha = get_glyph_pixel(mask, x, y);
			uint32_t pixel = 0;
			if (alpha) {
				char color = get_glyph_pixel(cursor, x, y);
				pixel = color ? 0xff000000 : 0xffffffff;
			}
			if (!add_pixel(pixel)) {
				free(glyph->name);
				glyph->name = NULL;
				return false;
			}
		}
	}
	return true;
}

/* From http://cgit.freedesktop.org/xorg/lib/libXfont/tree/src/builtins/fonts.c
 */
static const char cursor_licence[] =
    "/*\n"
    "* Copyright 1999 SuSE, Inc.\n"
    "*\n"
    "* Permission to use, copy, modify, distribute, and sell this software and "
    "its\n"
    "* documentation for any purpose is hereby granted without fee, provided "
    "that\n"
    "* the above copyright notice appear in all copies and that both that\n"
    "* copyright notice and this permission notice appear in supporting\n"
    "* documentation, and that the name of SuSE not be used in advertising or\n"
    "* publicity pertaining to distribution of the software without specific,\n"
    "* written prior permission.  SuSE makes no representations about the\n"
    "* suitability of this software for any purpose.  It is provided \"as "
    "is\"\n"
    "* without express or implied warranty.\n"
    "*\n"
    "* SuSE DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE, INCLUDING "
    "ALL\n"
    "* IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS, IN NO EVENT SHALL "
    "SuSE\n"
    "* BE LIABLE FOR ANY SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY "
    "DAMAGES\n"
    "* WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN "
    "ACTION\n"
    "* OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN\n"
    "* CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.\n"
    "*\n"
    "* Author:  Keith Packard, SuSE, Inc.\n"
    "*/\n";

static void
write_output_file(FILE *file, const struct reconstructed_glyph *glyphs, size_t n)
{
	size_t counter = 0;

	fprintf(file, "%s\n", cursor_licence);

	fprintf(file, "static uint32_t cursor_data[] = {\n\t");

	for (size_t i = 0; i < n; ++i) {
		const uint32_t *data = data_buffer.data + glyphs[i].offset;
		size_t size = (size_t)glyphs[i].width * (size_t)glyphs[i].height;

		for (size_t j = 0; j < size; ++j) {
			fprintf(file, "0x%08x, ", data[j]);
			if (++counter % 6 == 0) {
				fprintf(file, "\n\t");
			}
		}
	}
	fprintf(file, "\n};\n\n");

	fputs("enum cursor_type {\n", file);

	for (size_t i = 0; i < n; ++i) {
		fprintf(file, "\tcursor_%s,\n", glyphs[i].name);
	}

	fputs("};\n\n", file);

	fprintf(file,
	        "static struct cursor {\n"
	        "\tint width, height;\n"
	        "\tint hotspot_x, hotspot_y;\n"
	        "\tsize_t offset;\n"
	        "} cursor_metadata[] = {\n");

	for (size_t i = 0; i < n; ++i) {
		fprintf(file, "\t{ %d, %d, %d, %d, %zu }, /* %s */\n", glyphs[i].width,
		        glyphs[i].height, glyphs[i].hotspot_x, glyphs[i].hotspot_y,
		        glyphs[i].offset, glyphs[i].name);
	}

	fputs("};\n", file);
}

static void
find_cursor_and_mask(const char *name,
                     struct glyph **cursor,
                     struct glyph **mask)
{
	char mask_name[100];
	int len = snprintf(mask_name, sizeof(mask_name), "%s_mask", name);

	*cursor = *mask = NULL;
	if (len < 0 || (size_t)len >= sizeof(mask_name)) {
		return;
	}

	for (int32_t i = 0; i < extracted_font.count && (!*mask || !*cursor); ++i) {
		struct glyph *g = &extracted_font.glyphs[i];
		if (!g->name) {
			continue;
		}
		if (!strcmp(name, g->name)) {
			*cursor = g;
		} else if (!strcmp(mask_name, g->name)) {
			*mask = g;
		}
	}
}

static const struct {
	const char *target_name, *source_name;
} interesting_cursors[] = {{"bottom_left_corner", "bottom_left_corner"},
                           {"bottom_right_corner", "bottom_right_corner"},
                           {"bottom_side", "bottom_side"},
                           {"grabbing", "fleur"},
                           {"left_ptr", "left_ptr"},
                           {"left_side", "left_side"},
                           {"right_side", "right_side"},
                           {"top_left_corner", "top_left_corner"},
                           {"top_right_corner", "top_right_corner"},
                           {"top_side", "top_side"},
                           {"xterm", "xterm"},
                           {"hand1", "hand1"},
                           {"watch", "watch"}};

static bool
output_interesting_cursors(const char *path, FILE *file)
{
	size_t n = sizeof(interesting_cursors) / sizeof(interesting_cursors[0]);
	struct reconstructed_glyph *glyphs = calloc(n, sizeof(*glyphs));
	bool ok = true;

	if (!glyphs) {
		fprintf(stderr, "convert_font: %s: out of memory allocating cursors\n",
		        path);
		return false;
	}

	for (size_t i = 0; i < n; ++i) {
		struct glyph *cursor, *mask;
		find_cursor_and_mask(interesting_cursors[i].source_name, &cursor,
		                     &mask);
		if (!cursor) {
			fprintf(stderr, "convert_font: %s: no cursor for %s\n", path,
			        interesting_cursors[i].source_name);
			ok = false;
			goto out;
		}
		if (!mask) {
			fprintf(stderr, "convert_font: %s: no mask for %s\n", path,
			        interesting_cursors[i].source_name);
			ok = false;
			goto out;
		}
		if (!reconstruct_glyph(path, cursor, mask,
		                       interesting_cursors[i].target_name,
		                       &glyphs[i])) {
			ok = false;
			goto out;
		}
	}

	write_output_file(file, glyphs, n);
	if (ferror(file)) {
		fprintf(stderr, "convert_font: write error while generating output\n");
		ok = false;
	}

out:
	/* Nothing below this needs them, and a build tool that leaks trips the
	 * leak checker when the tree is built with sanitizers. */
	for (size_t i = 0; i < n; ++i)
		free(glyphs[i].name);
	free(glyphs);
	return ok;
}

static void
cleanup_font(void)
{
	if (extracted_font.glyphs) {
		for (int32_t i = 0; i < extracted_font.count; ++i) {
			free(extracted_font.glyphs[i].name);
		}
		free(extracted_font.glyphs);
		extracted_font.glyphs = NULL;
		extracted_font.count = 0;
	}
	free(data_buffer.data);
	data_buffer.data = NULL;
	data_buffer.capacity = 0;
	data_buffer.size = 0;
}

int
main(int argc, char *argv[])
{
	int status = EXIT_FAILURE;
	int fd = -1;
	void *fontbuf = MAP_FAILED;
	size_t file_size = 0;
	FILE *file = NULL;

	if (argc != 3) {
		fprintf(stderr, "Usage: %s input.pcf output.h\n",
		        argc > 0 ? argv[0] : "convert_font");
		return EXIT_FAILURE;
	}

	fd = open(argv[1], O_RDONLY);
	if (fd < 0) {
		fprintf(stderr, "convert_font: %s: %s\n", argv[1], strerror(errno));
		return EXIT_FAILURE;
	}

	struct stat filestat;
	if (fstat(fd, &filestat) != 0) {
		fprintf(stderr, "convert_font: %s: fstat failed: %s\n", argv[1],
		        strerror(errno));
		goto out;
	}
	if (!S_ISREG(filestat.st_mode) || filestat.st_size <= 0) {
		fprintf(stderr, "convert_font: %s: not a non-empty regular file\n",
		        argv[1]);
		goto out;
	}
	file_size = (size_t)filestat.st_size;

	fontbuf = mmap(NULL, file_size, PROT_READ, MAP_PRIVATE, fd, 0);
	if (fontbuf == MAP_FAILED) {
		fprintf(stderr, "convert_font: %s: mmap failed: %s\n", argv[1],
		        strerror(errno));
		goto out;
	}

	if (!handle_pcf(argv[1], fontbuf, file_size)) {
		goto out;
	}

	if (!init_data_buffer()) {
		goto out;
	}

	file = fopen(argv[2], "w");
	if (!file) {
		fprintf(stderr, "convert_font: %s: %s\n", argv[2], strerror(errno));
		goto out;
	}

	if (!output_interesting_cursors(argv[1], file)) {
		goto out;
	}

	if (fclose(file) != 0) {
		fprintf(stderr, "convert_font: %s: close failed: %s\n", argv[2],
		        strerror(errno));
		file = NULL;
		goto out;
	}
	file = NULL;
	status = EXIT_SUCCESS;

out:
	if (file) {
		fclose(file);
	}
	cleanup_font();
	if (fontbuf != MAP_FAILED) {
		munmap(fontbuf, file_size);
	}
	if (fd >= 0) {
		close(fd);
	}
	return status;
}
