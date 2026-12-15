#ifndef ORRE_XD_LABEL_LAYOUT_H
#define ORRE_XD_LABEL_LAYOUT_H

// Both dimensions in the result are expressed in units of 1/rows pixels.
static inline unsigned orre_xd_label_vertical(unsigned box, unsigned glyph, unsigned space, unsigned rows) {
    if (!box || box > 80 || !glyph || glyph > 80 || !rows || rows > 4) return 0;
    const unsigned available = box > 4 ? box - 4 : box;
    if (available < rows * glyph) return (available << 16) | available;
    if (rows == 1) return glyph << 16;
    const unsigned max_step = (available - glyph) / (rows - 1);
    const unsigned step = space > max_step - glyph ? max_step : glyph + space;
    return ((glyph * rows) << 16) | (step * rows);
}

#endif
