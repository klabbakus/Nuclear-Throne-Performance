#ifndef NT_GRID_COORDS_H
#define NT_GRID_COORDS_H

/* A bit means this type may have occupied this cell since grid creation.
 * Folded coordinates, type aliases and stale bits only cause extra probes.
 * A clear bit rules out the corresponding object cell, never a large item. */
static inline unsigned grid_type_index(int32_t x, int32_t y) {
    return (x & 63) | ((y & 63) << 6);
}

/* Each item in the cell buckets spans at most 16 cells on either axis.
 * Within that span the low nibble uniquely identifies its first column
 * or row, including when it crosses zero or a multiple of 16. */
_Static_assert(MAX_INLINE_CELLS <= 16, "grid_cell_tag needs wider coordinates");
static inline uint8_t grid_cell_tag(int32_t x, int32_t y) {
    return (uint8_t)((x & 15) | ((y & 15) << 4));
}

/* A cast truncates toward zero. Only a negative fractional coordinate needs
 * a correction. Guard the conversion before casting non-finite/outlier inputs. */
static inline int32_t grid_floor(float v) {
    if (!(v >= -1e7f && v <= 1e7f)) return 0;
    int32_t iv = (int32_t)v;
    return iv - (v < (float)iv);
}
static inline int32_t coord_to_cell(float v) { return grid_floor(v) >> CELL_SHIFT; }
static inline int32_t bbox_coord_to_cell(float v) { return grid_floor(v) >> BBOX_CELL_SHIFT; }

/* Reuse an existing grid slot when bounds, object identity, and solid layer
 * all still match (covers both coalesced Remove+Insert and direct upserts). */
static inline int reuse_existing_bounds(const FastGrid *g, uint32_t id, uint16_t oid, uint8_t solid,
                                        float l, float t, float r, float b) {
    const GridHot *prev = &g->items[id];
    if (!prev->alive || prev->obj_id != oid || prev->is_solid != solid ||
        prev->min_x != l || prev->min_y != t || prev->max_x != r || prev->max_y != b) return 0;
    GRID_COUNT(unchanged, 1);
    return 1;
}
#endif
