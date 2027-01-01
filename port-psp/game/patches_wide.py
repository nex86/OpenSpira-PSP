"""Part of patches.py: the interface in its right proportions on the PSP's 16:9 (game/include/port_wide.h says how)."""

SCISSOR = ("SCE_GS_SET_SCISSOR(x0, x1, y0, y1)", "SCE_GS_SET_SCISSOR(port_scissor(x0, 0), port_scissor(x1, 1), y0, y1)")
LINE_START = ("->box.x0 = x;", "->box.x0 = port_x(x);")


def moved(item, old, width):
    """the pen of a text goes on by a width of the game's"""
    return ("%s->box.x0 += %s;" % (item, old), "%s->box.x0 = text_pen(%s->box.x0, TEXT_W(%s));" % (item, item, width))


def letter(old):
    """a corner of a letter: its x is the pen's, which is in its place already"""
    head, rest = old.split("(", 1)
    return (old, "TOGsLetterXYZ(" + rest)


# where a shape's last corner is set
SHAPE_END = "        p = (Qword *)TOAdpXYZ2Offset((Quad32 *)p, x1, y1);\n    }\n    return p;\n}\n\nvoid *TOAddPktShapeXY("
CURSOR_END = "y + part->dy + part->h, 1);\n        }\n    }\n    return p;\n}"

PATCHES = {
    "include/ffx/message_text.h": [
        LINE_START,
        ("item->box.x0 += glyph->width + 2;", "item->box.x0 = text_pen(item->box.x0, TEXT_W(glyph->width) + 1);"),
        ("item->box.x0 += glyph->width + 4;", "item->box.x0 = text_pen(item->box.x0, TEXT_W(glyph->width) + 3);"),
    ],
    "src/game/menu/to/to_packet.c": [
        ("it->box.x0 += ci->width + 2;", "it->box.x0 = text_pen(it->box.x0, TEXT_W(ci->width) + 1);"),
        ("it->box.x0 += ci->width + 4;", "it->box.x0 = text_pen(it->box.x0, TEXT_W(ci->width) + 3);"),
        ("TOGsXYZOffset(it->box.x0, it->box.y0 + TO_GLYPH_OFFSET_Y(ci), 1); \\",
         "TOGsLetterXYZ(it->box.x0, it->box.y0 + TO_GLYPH_OFFSET_Y(ci), 1); \\"),
        ("TOGsXYZ2Offset(it->box.x0 + ci->width, it->box.y0 + TO_GLYPH_OFFSET_Y(ci) + ci->height); \\",
         "TOGsLetterXYZ(it->box.x0 + ci->width, it->box.y0 + TO_GLYPH_OFFSET_Y(ci) + ci->height); \\"),
        ("TOGsXYZ2Offset(it->box.x0 + tbl.xy[i][0], it->box.y0 + TO_GLYPH_OFFSET_Y(ci) + tbl.xy[i][1]); \\",
         "TOGsLetterXYZ(it->box.x0 + tbl.xy[i][0], it->box.y0 + TO_GLYPH_OFFSET_Y(ci) + tbl.xy[i][1]); \\"),
        ("TOGsXYZ2Offset(it->box.x0 + ci->width + tbl.xy[i][0], it->box.y0 + TO_GLYPH_OFFSET_Y(ci) + ci->height + tbl.xy[i][1]); \\",
         "TOGsLetterXYZ(it->box.x0 + ci->width + tbl.xy[i][0], it->box.y0 + TO_GLYPH_OFFSET_Y(ci) + ci->height + tbl.xy[i][1]); \\"),
        letter("TOGsXYZOffset(it->box.x0 + 2,"),
        letter("TOGsXYZ2Offset(it->box.x0 + ci->width + 2,"),
        # the slanted ones are no plain letters for src/text.c: pictures, narrower than they are
        ("void TOMakePktFontLItalicFont(TextItem *it, TOGlyphInfo *ci)\n{\n", "void TOMakePktFontLItalicFont(TextItem *it, TOGlyphInfo *ci)\n{\n    int outer = port_group_own(it->box.x0);\n"),
        ("    TOCtrlPkt();\n}\n\nvoid TOMakePktFontLItalicEdge(", "    TOCtrlPkt();\n    port_group_back(outer);\n}\n\nvoid TOMakePktFontLItalicEdge("),
        ("void TOMakePktFontLItalicEdge(TextItem *it, TOGlyphInfo *ci)\n{\n", "void TOMakePktFontLItalicEdge(TextItem *it, TOGlyphInfo *ci)\n{\n    int outer = port_group_own(it->box.x0);\n"),
        ("    TOCtrlPkt();\n}\n\nvoid TOMakePktScissor(", "    TOCtrlPkt();\n    port_group_back(outer);\n}\n\nvoid TOMakePktScissor("),
        SCISSOR,
        ("SCE_GS_SET_SCISSOR(x, x + w, y, y + h)", "SCE_GS_SET_SCISSOR(port_scissor(x, 0), port_scissor(x + w, 1), y, y + h)"),
    ],
    "src/game/menu/to/to_prim.c": [
        ("    TOAdpGlyphFill(it, ci);\n    TOAdpGlyphEdge(it, ci);\n    if ((ci->marks", "    int outer = port_group_own(it->box.x0);\n\n    TOAdpGlyphFill(it, ci);\n    TOAdpGlyphEdge(it, ci);\n    if ((ci->marks"),
        ("    it->box.x0 += ci->width + 1;\n", "    port_group_back(outer);\n    it->box.x0 += ((ci->width + 1) * 34 + 22) / 45;\n"),
        ("(quad->x[i] + MENU_ORIGIN_X) << 4;", "(MENU_ORIGIN_X << 4) + port_x16(quad->x[i]);"),
    ],
    "src/game/menu/to/to_text_packet.c": [
        ("(Qword *)TOAdpXYZ2Offset((Quad32 *)p, x", "(Qword *)port_letter(p, x"),
        ("    list = TOAdpSetEnvSubFont(list);\n    while (*text != 0) {", "    list = TOAdpSetEnvSubFont(list);\n    x = port_x(x);\n    while (*text != 0) {"),
        ("x += 12;", "x = text_pen(x, 8);"),
        ("x += 10;", "x = text_pen(x, 7);"),
        ("    x += 2;\n    return TOAdpStrFontM(list, buf, x - strlen(buf) * 12,", "    return TOAdpStrFontM(list, buf, text_left(x, strlen(buf) * 8 - 2),"),
        ("    x += 2;\n    return TODrawFont3d80String(list, buf, x - strlen(buf) * 10,", "    return TODrawFont3d80String(list, buf, text_left(x, strlen(buf) * 7 - 1),"),
        LINE_START,
        moved("it", "0x16", "0x16"),
        moved("it", "(text[1] + 0xFF20)", "text[1] - 0xE0"),
        ("x -= strlen(buf) * 11;", "x = port_back(port_x(x) - (int)strlen(buf) * 8);"),
        ("x - strlen(buf) * 12, y, clut);", "text_left(x, strlen(buf) * 17 / 2), y, clut);"),
    ],
    "src/game/menu/to/to_mes_font.c": [
        ("x -= strlen(buf) * 12;", "x = text_left(x, strlen(buf) * 17 / 2);"),
        ("x -= strlen(buf) * 9;", "x = text_left(x, strlen(buf) * 6);"),
        LINE_START,
        moved("it", "str[1] + 0xFF20", "str[1] - 0xE0"),
        moved("it", "TOGetButtonIconWidth(str[1])", "TOGetButtonIconWidth(str[1])"),
    ],
    "src/game/menu/to/mes_draw.c": [
        moved("out", "text[1] - 0xE0", "text[1] - 0xE0"),
        moved("out", "TOGetButtonIconWidth(text[1])", "TOGetButtonIconWidth(text[1])"),
        ("win->box.x0 + (text[1] - 0x40) * 4;", "win->box.x0 + text_pen(0, (text[1] - 0x40) * 17 / 6);"),
    ],
    "src/game/menu/to/mes_plain.c": [
        LINE_START,
        moved("item", "text[1] + 0xFF20", "text[1] - 0xE0"),
        moved("item", "TOGetButtonIconWidth(text[1])", "TOGetButtonIconWidth(text[1])"),
    ],
    "src/game/menu/to/mes.c": [
        # the width of a character is its step in the PSP's pixels; the sums are in units again
        ("        glyphWidth += 2;\n", "        glyphWidth = TEXT_W(glyphWidth) + 1;\n"),
        ("        glyphWidth += 4;\n", "        glyphWidth = TEXT_W(glyphWidth) + 3;\n"),
        ("    return total;\n", "    return text_width(total);\n"),
        ("curW += charW;", "curW = text_pen(curW, charW);"),
        ("width += glyphWidth;", "width = text_pen(width, glyphWidth);"),
        ("curW = (text[1] - 0x40) * 4;", "curW = text_pen(0, (text[1] - 0x40) * 17 / 6);"),
        ("curW += text[1] - 0xE0;", "curW = text_pen(curW, TEXT_W(text[1] - 0xE0));"),
        ("            width += text[1] - 0xE0;", "            width = text_pen(width, TEXT_W(text[1] - 0xE0));"),
        ("curW += TOGetButtonIconWidth(text[1]);", "curW = text_pen(curW, TEXT_W(TOGetButtonIconWidth(text[1])));"),
        ("    *outW = maxW;\n", "    *outW = port_unmapped_width(maxW);\n"),
        moved("item", "text[1] - 0xE0", "text[1] - 0xE0"),
    ],
    "src/game/menu/to_small_font.c": [
        ("        width += 1 + glyph.width;\n        if (glyph.marks != 0) {\n            width += 5;\n", "        width += ((glyph.width + 1) * 34 + 22) / 45;\n        if (glyph.marks != 0) {\n            width += 4;\n"),
        ("        text = TOSkipCode(text);\n    }\n    return width;\n}\n\nvoid TONumberQueueClear", "        text = TOSkipCode(text);\n    }\n    return port_unmapped_width(width);\n}\n\nvoid TONumberQueueClear"),
        ("    item.box.x0 = x;", "    item.box.x0 = port_x(x);"),
        ("width += 12;", "width += 8;"),
        ("    }\n    return width;\n}\n\nint TOTextWidth12Out(", "    }\n    return text_width(width);\n}\n\nint TOTextWidth12Out("),
        ("    width -= 2;\n    *out = width;", "    *out = text_width(width - 1);"),
        ("    return width - 2;", "    return text_width(width - 1);"),
        ("strlen(text) * 12;", "text_width(strlen(text) * 8);"),
        ("strlen(text) * 10;", "text_width(strlen(text) * 7);"),
    ],
    "src/game/menu/to/to_shape.c": [
        # the map of the world: the page of PSP.BIN is smaller
        ("(Quad32 *)p, 0x200, 0);\n    p = (GsAdPacket *)TOAdpXYZWOffset((Quad32 *)p, x + 0x200, y, 0x400, 0xC8);", "(Quad32 *)p, port_page_w, 0);\n    p = (GsAdPacket *)TOAdpXYZWOffset((Quad32 *)p, x + 0x200, y, 0x400, 0xC8);"),
        ("(Quad32 *)p, 0, 0x200);\n    p = (GsAdPacket *)TOAdpXYZOffset((Quad32 *)p, x, y + 0x200, 0x400);", "(Quad32 *)p, 0, port_page_h);\n    p = (GsAdPacket *)TOAdpXYZOffset((Quad32 *)p, x, y + 0x1A0, 0x400);"),
        ("(Quad32 *)p, 0x200, 0x1A0);\n    return TOAdpXYZOffset((Quad32 *)p, x + 0x200, y + 0x1A0, 0x400);", "(Quad32 *)p, port_page_w, port_page_h);\n    return TOAdpXYZOffset((Quad32 *)p, x + 0x200, y + 0x1A0, 0x400);"),
        ("    p->w[0] = (x + MENU_ORIGIN_X) << 4;", "    p->w[0] = (MENU_ORIGIN_X << 4) + port_x16(x);"),
        SCISSOR,
        # smaller than on the disc: always with a filter, or lines are left out (the word HELP)
        ("    p->data = SCE_GIF_SET_TAG(1, 0, 0, 0, 0, 3);\n    p->reg = SHAPE_SETUP_REGS;\n    p = TOAdpALPHA(p + 1, 0, 1, 0, 1, 0x80);\n"
         "    p = TOAdpTEST(p, 1, 7, 0, 0, 0, 0, 0, 0);\n",
         "    p->data = SCE_GIF_SET_TAG(1, 0, 0, 0, 0, 4);\n    p->reg = 0xEEEE;\n    p = TOAdpALPHA(p + 1, 0, 1, 0, 1, 0x80);\n"
         "    p = TOAdpTEX1(p, 0, 0, 1, 1, 0, 0, 0);\n    p = TOAdpTEST(p, 1, 7, 0, 0, 0, 0, 0, 0);\n"),
        # shapes
        ("    partH = h;\n    for (i = 0; i < shape->count; i++, part++) {\n", "    partH = h;\n    for (i = 0; i < shape->count; i++, part++) {\n        int picture = w == 0 && port_shape(id, i, x, 100);\n\n"),
        (SHAPE_END, SHAPE_END.replace("x1, y1);\n", "x1, y1);\n        if (picture) {\n            port_group_end();\n        }\n")),
        ("        GIF_NEXT();\n        dx0 = part->dx;", "        GIF_NEXT();\n        picture = port_shape(prim->layout.u, i, prim->x, prim->x2);\n        dx0 = part->dx;"),
        ("        int x0, x1, y0, y1;\n\n        GIF_CUR()->ul64[0] = SCE_GIF_SET_TAG(1, 1, 1, MENU_PRIM_SPRITE, 0, 6);", "        int x0, x1, y0, y1, picture;\n\n        GIF_CUR()->ul64[0] = SCE_GIF_SET_TAG(1, 1, 1, MENU_PRIM_SPRITE, 0, 6);"),
        ("        TOGsXYZOffset(x1, y1, 1);\n    }\n", "        TOGsXYZOffset(x1, y1, 1);\n        if (picture) {\n            port_group_end();\n        }\n    }\n"),
        # hands: around the tip of the finger
        ("    shape = TOGetWindowLayoutBank0(id);\n    p->ul64[0] = SCE_GIF_SET_TAG(1, 0, 0, 0, 0, 3);", "    shape = TOGetWindowLayoutBank0(id);\n    port_group(x);\n    p->ul64[0] = SCE_GIF_SET_TAG(1, 0, 0, 0, 0, 3);"),
        (CURSOR_END, CURSOR_END.replace("    return p;", "    port_group_end();\n    return p;")),
        ("    shape = TOGetWindowLayoutBank0(id);\n    TOMakePktScissor(0, 0, MENU_SCREEN_W - 1, MENU_SCREEN_H - 1);\n", "    shape = TOGetWindowLayoutBank0(id);\n    TOMakePktScissor(0, 0, MENU_SCREEN_W - 1, MENU_SCREEN_H - 1);\n    port_group(x);\n"),
        ("    TOCtrlPkt();\n}\n\nvoid TOMkpShapePartsGsXY(MenuShape *shape, int x, int y);", "    port_group_end();\n    TOCtrlPkt();\n}\n\nvoid TOMkpShapePartsGsXY(MenuShape *shape, int x, int y);"),
        # faces
        ("    v = (id / 4) * 64;\n", "    port_group(x + 32);\n    v = (id / 4) * 64;\n"),
        ("    return TOAdpXYZ2Offset((Quad32 *)p, x + 64, y + 64);", "    p = (GsAdPacket *)TOAdpXYZ2Offset((Quad32 *)p, x + 64, y + 64);\n    port_group_end();\n    return p;"),
        ("    if ((u32)id < BTL_MAIN_PARTY) {\n        p = TOAdpTEX0(p, TO_VRAM_FACE,",
         "    port_group(x);\n    if ((u32)id < BTL_MAIN_PARTY) {\n        p = TOAdpTEX0(p, TO_VRAM_FACE,"),
        ("    return p;\n}\n\nvoid TOMkpUIPicture(", "    port_group_end();\n    return p;\n}\n\nvoid TOMkpUIPicture("),
    ],
    "src/game/menu/to/to_icon.c": [
        # the symbol in front of a name
        ("    csa = icon & 0xF;\n", "    port_group(x + 17);\n    csa = icon & 0xF;\n"),
        ("    TOGsXYZ2Offset(x + ICON_WIDTH, y + ICON_HEIGHT);\n",
         "    TOGsXYZ2Offset(x + ICON_WIDTH, y + ICON_HEIGHT);\n    port_group_end();\n"),
        ("    /* The low four bits encode the pressed arrows in clockwise order. */\n"
         "    if (id >= BUTTON_DIRECTIONS && id < BUTTON_DIRECTIONS + 16) {\n        id &= 0xF;\n",
         "    int outer;\n\n    if (x <= 0 && y <= 0) { /* in a window that has no place yet: a television hid it */\n        return list;\n"
         "    }\n    outer = port_group_own(x);\n    /* The low four bits encode the pressed arrows in clockwise order. */\n"
         "    if (id >= BUTTON_DIRECTIONS && id < BUTTON_DIRECTIONS + 16) {\n        id &= 0xF;\n"),
        ("        TOMkpShapeXYC2(0x270, x, y, RGBA32(r, g, b, a), RGBA32(r, g, b, a));\n    }\n", "        TOMkpShapeXYC2(0x270, x, y, RGBA32(r, g, b, a), RGBA32(r, g, b, a));\n    }\n    port_group_back(outer);\n"),
        # the words and numbers of a battle: x is their left edge
        ("    TOGsXY2(rects.cell[icon].x0, rects.cell[icon].y0);\n",
         "    port_group(x);\n    TOGsXY2(rects.cell[icon].x0, rects.cell[icon].y0);\n"),
        ("    TOGsXYZ2Offset(x + rects.cell[icon].x1 - rects.cell[icon].x0, y + rects.cell[icon].y1 - rects.cell[icon].y0);\n",
         "    TOGsXYZ2Offset(x + rects.cell[icon].x1 - rects.cell[icon].x0, y + rects.cell[icon].y1 - rects.cell[icon].y0);\n"
         "    port_group_end();\n"),
        ("    TOGsXY2(u, v);\n    TOGsXYZ2Offset(x, y);\n    TOGsXY2(u + 0xC, v + 0x10);\n    TOGsXYZ2Offset(x + 0xC, y + 0x10);\n",
         "    port_group(x);\n    TOGsXY2(u, v);\n    TOGsXYZ2Offset(x, y);\n    TOGsXY2(u + 0xC, v + 0x10);\n    TOGsXYZ2Offset(x + 0xC, y + 0x10);\n    port_group_end();\n"),
    ],
    "src/game/menu/to_entry_bar.c": [
        # captions that are pictures
        ("    cur = TOAdpXYZ2Offset(cur, x, y);\n", "    port_group(x);\n    cur = TOAdpXYZ2Offset(cur, x, y);\n"),
        ("    return TOAdpXYZ2Offset(cur, x + 0xAA, y + 0xE);\n", "    cur = TOAdpXYZ2Offset(cur, x + 0xAA, y + 0xE);\n    port_group_end();\n    return cur;\n"),
        ("    TOGsXYZ2Offset(x, y);\n", "    port_group(x);\n    TOGsXYZ2Offset(x, y);\n"),
        ("    TOGsXYZ2Offset(x + 0xAA, y + 0xE);\n", "    TOGsXYZ2Offset(x + 0xAA, y + 0xE);\n    port_group_end();\n"),
    ],
    # battle: what belongs together gets narrower together, around the edge of the picture that it stands at
    "src/game/menu/to/to_btl_menu.c": [
        ("        TOBtlDrawStatusWin();\n    }\n    TOBtlDrawEnemyLimit();\n    TOBtlDrawLibraWindow();\n",
         "        port_group(512);\n        TOBtlDrawStatusWin();\n        port_group_end();\n    }\n    TOBtlDrawEnemyLimit();\n    port_group(PORT_MIDDLE + 256);\n    TOBtlDrawLibraWindow();\n"),
        ("    TOBtlDrawLimitTimer();\n    if (", "    TOBtlDrawLimitTimer();\n    port_group_end();\n    if ("),
        ("        TOBtlDrawCtbWindow(g_TOBtlCtbWindowX, g_TOBtlCtbWindowY);\n", "        port_group(512);\n        TOBtlDrawCtbWindow(g_TOBtlCtbWindowX, g_TOBtlCtbWindowY);\n        port_group_end();\n"),
        ("                    fn(&g_TOBtlMenuWindowStack[i]);\n",
         "                    if (!g_TOBtlMenuWindowStack[i].isTarget) {\n                        port_group(0);\n                    }\n                    fn(&g_TOBtlMenuWindowStack[i]);\n                    if (!g_TOBtlMenuWindowStack[i].isTarget) {\n                        port_group_end();\n                    }\n"),
        ("        TOBtlDrawInfoWin(toTarget.selectedId, 20, 70);\n",
         "        port_group(0);\n        TOBtlDrawInfoWin(toTarget.selectedId, 20, 70);\n        port_group_end();\n"),
        # its measures are for the windows, which are drawn in a group
        ("    int maxW = 0;\n    int i;\n\n    for (i = 0; i < window->count; i++) {\n        s16 commandId", "    int maxW = 0;\n    int i;\n\n    port_group(0);\n    for (i = 0; i < window->count; i++) {\n        s16 commandId"),
        ("    colWidth = width;\n    window->nameWidth = maxW;\n", "    port_group_end();\n    colWidth = width;\n    window->nameWidth = maxW;\n"),
    ],
    "src/game/menu/to/to_seq.c": [
        ("void TOSeqDraw(int bank, int layer)\n{\n", """/* the lines and plates behind the windows of a battle move with them. -1: they stay */
static int scene_at(const char *name)
{
    static const char middle[][6] = { "bauro", "btidu", "blulu", "bwakk", "bgood", "blib" };
    unsigned i;

    for (i = 0; i < sizeof middle / sizeof *middle; i++) {
        if (memcmp(name, middle[i], strlen(middle[i])) == 0) {
            return PORT_MIDDLE + 256;
        }
    }
    return strcmp(name, "bhline") == 0 ? -1 : strcmp(name, "bstback") == 0 ? 512 : 0;
}

void TOSeqDraw(int bank, int layer)
{
"""),
        ("            TOMenuExecLayerHandle(bank, layer, g_TOSeqSlots[bank][slot].scene);\n",
         "            int at = bank == 2 ? scene_at(g_TOSeqSlots[bank][slot].name) : -1;\n\n            if (at >= 0) {\n                port_group(at);\n            }\n            TOMenuExecLayerHandle(bank, layer, g_TOSeqSlots[bank][slot].scene);\n            if (at >= 0) {\n                port_group_end();\n            }\n"),
    ],
    "src/game/menu/to/to_btl_target.c": [
        ("            TOBtlDrawStatusLimitGauge(g_TOBtlEnemyLimitBars[i].width, x - g_TOBtlGaugeFillW / 2, y);\n",
         "            port_group(x);\n            TOBtlDrawStatusLimitGauge(g_TOBtlEnemyLimitBars[i].width, x - g_TOBtlGaugeFillW / 2, y);\n            port_group_end();\n"),
        ("    for (i = 0; i < g_TOBtlCursorQueueCount; i++) {\n        TOMakePktShapeCursor(g_TOBtlCursorQueue[i].kind, g_TOBtlCursorQueue[i].x, g_TOBtlCursorQueue[i].y);\n    }\n",
         "    port_group(0);\n    for (i = 0; i < g_TOBtlCursorQueueCount; i++) {\n        TOMakePktShapeCursor(g_TOBtlCursorQueue[i].kind, g_TOBtlCursorQueue[i].x, g_TOBtlCursorQueue[i].y);\n    }\n    port_group_end();\n"),
        ("        if ((u32)glyph->code < 10) {\n#ifdef FFX_MSG_LEGACY\n            glyphText[0] = glyph->code + '0';\n"
         "            TOMkpStrFontMRGBA(glyphText, glyph->x, glyph->y, 0, glyph->color.c[0], glyph->color.c[1], glyph->color.c[2], glyph->color.c[3]);\n"
         "        } else if ((u32)(glyph->code - 'A') <= 'z' - 'A') {\n            glyphText[0] = glyph->code;\n"
         "            TOMkpStrFontMRGBA(glyphText, glyph->x, glyph->y, 0, glyph->color.c[0], glyph->color.c[1], glyph->color.c[2], glyph->color.c[3]);\n"
         "#else\n",
         "        port_group(glyph->w4);\n        if ((u32)glyph->code < 10) {\n#ifdef FFX_MSG_LEGACY\n"
         "            glyphText[0] = glyph->code + '0';\n"
         "            TOMkpStrFontMRGBA(glyphText, glyph->x, glyph->y, 0, glyph->color.c[0], glyph->color.c[1], glyph->color.c[2], glyph->color.c[3]);\n"
         "        } else if ((u32)(glyph->code - 'A') <= 'z' - 'A') {\n            glyphText[0] = glyph->code;\n"
         "            TOMkpStrFontMRGBA(glyphText, glyph->x, glyph->y, 0, glyph->color.c[0], glyph->color.c[1], glyph->color.c[2], glyph->color.c[3]);\n"
         "#else\n"),
        ("            TOMakePktBtlIconA(ICON_MP, glyph->x, glyph->y, glyph->color.c[3]);\n        }\n",
         "            TOMakePktBtlIconA(ICON_MP, glyph->x, glyph->y, glyph->color.c[3]);\n        }\n        port_group_end();\n"),
    ],
    "src/game/menu/to/to_btl_message.c": [
        ("    glyph->code = code;\n    return g_TOBtl", "    glyph->code = code;\n    glyph->w4 = port_number_at;\n    return g_TOBtl"),
    ],
    "src/game/battle/ms_number.c": [
        ("                        TOBtlSetDamageValue(x, y, digits[j],", "                        port_number_at = c->cursor.x;\n                        TOBtlSetDamageValue(x, y, digits[j],"),
        ("                TOBtlSetDamageValue(x, y, e->glyph,", "                port_number_at = e->flags & 0x80 ? c->clampedNumberPos.x : c->numberPos.x;\n                TOBtlSetDamageValue(x, y, e->glyph,"),
    ],
    # Wakka's reels, in packets of their own. They slide in from and out over the edges of the picture as before
    "overlays/group11/09609_wakka_reels/symbol.c": [("GS_SCREEN_X(", "PORT_SCREEN_X(")],
    "overlays/group11/09609_wakka_reels/border.c": [("GS_SUBPIXEL(plane_x);", "PORT_SCREEN_X(x);"), ("GS_SUBPIXEL(plane_x + w);", "PORT_SCREEN_X(x + w);"), ("GS_SCREEN_X(", "PORT_SCREEN_X(")],
    "overlays/group11/09609_wakka_reels/reel_shade.c": [("GS_SCREEN_X(", "PORT_SCREEN_X(")],
    "overlays/group11/09609_wakka_reels/reel_draw.c": [
        ("    x0 = x;\n    x1 = x + REEL_WIDTH;\n", "    x0 = PORT_MIDDLE16(x) >> 4;\n    x1 = (PORT_MIDDLE16(x + REEL_WIDTH) + 15) >> 4;\n"),
    ],
    "overlays/group11/09609_wakka_reels/reel_spin.c": [
        ("* 166.0f + t * 512.0f);", "* 166.0f + t * 598.0f);"),
        ("* -231.0f + t * 166.0f);", "* -280.0f + t * 166.0f);"),
    ],
    # what the rooms' scripts draw: blitzball's values, clocks, the credits
    "src/game/atel/atel_shape.c": [
        ("void AtelExecDrawShape(void) {\n", "float port_sprite_x(int x, int y);\nvoid port_room_camera(void);\n\nvoid AtelExecDrawShape(void) {\n"),
        ("    if (g_AtelShapeBuffer == 0) {\n        return;\n    }\n    if (MsBattleCheck_thunk() != 0) {", "    port_room_camera();\n    if (g_AtelShapeBuffer == 0) {\n        return;\n    }\n    if (MsBattleCheck_thunk() != 0) {"),
        ("mat.m[0][0] = e->scaleX * (1.0f / SPRITE_UNIT);", "mat.m[0][0] = e->scaleX * (WIDE_VIEW / SPRITE_UNIT);"),
        ("mat.m[3][0] += e->x;", "mat.m[3][0] += port_sprite_x(e->x, e->y);"),
    ],
    "src/game/atel/atel_cmd_msg.c": [
        # a question that does not come (port_language.c)
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("    int alpha, red, blue, green;\n\n    window->status = TO_MSG_OPENING;\n",
         "    int alpha, red, blue, green;\n\n    if (port_asks_language(window->message)) {\n        window->status = TO_MSG_IDLE;\n        return id;\n    }\n    window->status = TO_MSG_OPENING;\n"),
        ("int Native_007d_MsgSelect_Poll(Actor *a, AtelOpState *op)\n{\n    int selection = -1;\n",
         "int Native_007d_MsgSelect_Poll(Actor *a, AtelOpState *op)\n{\n    int selection = port_asks_language(AtelGetMesWinWork(op->message.window)->message) ? port_english : -1;\n"),
        ("int Native_006a_MsgOpen(",
         "int port_message_x(int waitForClose);\nint view2d_message(int y);\n\nint Native_006a_MsgOpen("),
        ("TOSetMessageWindowPosition(id, window->alignment, window->x, window->y);",
         "TOSetMessageWindowPosition(id, window->alignment, port_message_x(window->x), view2d_message(window->y));"),
        ("TOSetMessageWindowPositionRect(id, window->alignment, window->x, window->y, window->width, window->height);",
         "TOSetMessageWindowPositionRect(id, window->alignment, port_message_x(window->x + window->width / 2) - window->width / 2, window->y, window->width, window->height);"),
    ],
    # menu pages
    "src/game/menu/tk/tk_main.c": [
        # only the lower half of these is ever written; the PS2 cuts the upper one off
        ("union { s16 low; s32 word; } x1, y1, x2, y2, x3, y3;", "union { s16 low, word; } x1, y1, x2, y2, x3, y3;"),
        ("#ifdef FFX_TARGET_JP\n    colonColor = digitColor;\n    digitColor = 0x25;\n#endif\n    x -= 0x12;\n    minutes =",
         "#ifdef FFX_TARGET_JP\n    colonColor = digitColor;\n    digitColor = 0x25;\n#endif\n    port_group(x);\n    x -= 0x12;\n    minutes ="),
        ("    sprintf(text, g_TOMenuTimerHoursFmt, hours);\n    TOMkpFont3d80StringColour(text, x, y, digitColor);\n", "    sprintf(text, g_TOMenuTimerHoursFmt, hours);\n    TOMkpFont3d80StringColour(text, x, y, digitColor);\n    port_group_end();\n"),
    ],
    "src/game/menu/to/meswin_main.c": [
        ("    TOSeqGetPoint(1, g_TOSeqKeyPosMpStr, &g_TOChrPlateMpX, &g_TOChrPlateMpY);\n",
         "    TOSeqGetPoint(1, g_TOSeqKeyPosMpStr, &g_TOChrPlateMpX, &g_TOChrPlateMpY);\n    g_TOChrPlateMpX = g_TOChrPlateHpX + 8; /* one digit less: the columns stay below each other */\n    g_TOChrPlateMpIconX -= 2;\n"),
    ],
    "src/game/menu/tk/tk_item.c": [
        ("pos.max.x - 0x3C;", "pos.max.x - 45;"),
        # a cheat (port_cheats.c)
        ("        MsSaveItemUse(g_TkMenuUseItemId, -1);", "        port_item_use(g_TkMenuUseItemId, -1);"),
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
    ],
    "src/game/menu/tk/tk_result.c": [("g_TOChrPlateApBaseX + 0x59,", "g_TOChrPlateApBaseX + 0x67,"),
        ("union { s16 low; s32 word; } iconX, iconY;", "union { s16 low, word; } iconX, iconY;")],
    "src/game/menu/tk_yesno.c": [("union { s16 low; s32 word; } width, height;", "union { s16 low, word; } width, height;")],
    "src/game/menu/tk/tk_status.c": [
        ("    TkMn2DrawScissorRect(x, y, g_TkMn2FaceSlideWidth, g_TkMn2FaceSlideHeight);\n", "    port_group(x + g_TkMn2FaceSlideWidth / 2);\n    TkMn2DrawScissorRect(x, y, g_TkMn2FaceSlideWidth, g_TkMn2FaceSlideHeight);\n"),
        ("    TkMn2DrawScissorClear();\n", "    port_group_end();\n    TkMn2DrawScissorClear();\n"),
    ],
    "src/game/menu/tk/tk_save.c": [("                x += 0x3B;\n", "                x += 45;\n")],
    # pages that are pictures: PSP.BIN has them for the wide screen (game/src/game/port_pages.c)
    "src/game/menu/to/to_world_map.c": [
        ("            TOTransImageHL(TO_BUF_WORK, MAP_TEXTURE_BLOCK,",
         "            port_page_map(TO_BUF_WORK);\n            TOTransImageHL(TO_BUF_WORK, MAP_TEXTURE_BLOCK,"),
        ("            mapX /= 2;\n", "            mapX = port_page_map_x(mapX / 2);\n"),
    ],
    "src/game/sa/sa_menu.c": [
        # the pages of Help need 1.3 MB; a PSP-1000 has 1 MB for them in one piece: two of their parts go to the end of the menus' packets (port_store.c)
        ("sptr HelpMem_Get(int keep, int size)\n{\n", "sptr port_help_memory(int part);\n\nsptr HelpMem_Get(int keep, int size)\n{\n"),
        ("(KernelSlotRecord *)HelpMem_Get(1, g_CdSys.f14(0));", "(KernelSlotRecord *)(port_help_memory(1) ? port_help_memory(1) : HelpMem_Get(1, g_CdSys.f14(0)));"),
        ("(u8 *)HelpMem_Get(1, 0x42000);", "(u8 *)(port_help_memory(0) ? port_help_memory(0) : HelpMem_Get(1, 0x42000));"),
        # no right stick (port_words.c)
        ("                    MsgExpandCodes(g_MsgExpandBuf, src, textArg, 0, &framed);\n",
         "                    MsgExpandCodes(g_MsgExpandBuf, src, textArg, 0, &framed);\n                    port_words_inside(g_MsgExpandBuf);\n"),
        ("u8 *MsgExpandCodes(u8 *, u8 *, int, int *, int *);\n", "u8 *MsgExpandCodes(u8 *, u8 *, int, int *, int *);\nvoid port_words_inside(u8 *text);\n"),
        ("textureHandle = g_SaMenuTextureHandle = SaMenu_loadSbinTextures(g_SaMenuTexBuf);",
         "textureHandle = g_SaMenuTextureHandle = (port_page_sheets(_to_g_HddMenuEnterFunc.fileGroup, _to_g_HddMenuEnterFunc.textureFile, (void *)g_SaMenuTexBuf), SaMenu_loadSbinTextures(g_SaMenuTexBuf));"),
        ("    slotOffset = 0;\n    if (record->indexSlot >= 0) {\n        slotOffset = g_SaMenuValueSlots[record->indexSlot].w;\n    }\n    rect = g_SaMenuShapeRects + record->index + slotOffset;\n",
         "    slotOffset = 0;\n    if (record->indexSlot >= 0) {\n        slotOffset = g_SaMenuValueSlots[record->indexSlot].w;\n    }\n    rect = g_SaMenuShapeRects + record->index + slotOffset;\n    port_page_rect(rect->tex, &rect->u0);\n"),
        # smaller than on the disc: with a filter, or lines of the pictures are left out
        ("    SET_AD(&p[7], 0, GS_REG_TEX1_1);\n", "    SET_AD(&p[7], SCE_GS_SET_TEX1(1, 0, 1, 1, 0, 0, 0), GS_REG_TEX1_1);\n"),
        ("                        HddKabe_LoadImage((HddPicture *)g_HelpPictureBuf, &w, &h);\n",
         "                        port_page_keys(record->pictureGroup << 16 | (record->index + textIndex) << 8, (void *)g_HelpPictureBuf);\n                        HddKabe_LoadImage((HddPicture *)g_HelpPictureBuf, &w, &h);\n"),
        # the symbol in front of a line: its right side stays
        ("        SET_W4(&p[11], x << 4, y << 4, 0xFFFFFF, 0);\n", "        SET_W4(&p[11], (x << 4) + (drawW <= 48 ? drawW * 4 : 0), y << 4, 0xFFFFFF, 0);\n"),
        # the pictures between the texts: around their middle. The controller's fills the page: its edges' colors go on to both sides
        ("        SET_W4(&p[11], x << 4, y << 4, z, 0);\n", "        SET_W4(&p[11], (x << 4) + w * 2, y << 4, z, 0);\n"),
        ("        SET_W4(&p[14], (x + w) << 4, (y + h) << 4, z, 0);\n    }\n\n    p[0].w.w0 = DMA_TAG_CNT(14);\n",
         "        SET_W4(&p[14], ((x + w) << 4) - w * 2, (y + h) << 4, z, 0);\n        if (w == 512 && h == 192) { /* a page of PSP.BIN about the keys: 480 x 192 points of the PSP */\n"
         "            SET_W4(&p[11], x << 4, y << 4, z, 0);\n            SET_UVQ(&p[12], 480, 192, 0x3F800000);\n            SET_W4(&p[14], (x + 512) << 4, (y << 4) + 4698, z, 0);\n        }\n"
         "    }\n\n    p[0].w.w0 = DMA_TAG_CNT(14);\n"
         "    if (w >= 500 && h != 192) {\n        int side;\n\n        SET_AD(&p[8], SCE_GIF_SET_TAG(3, 1, 1, MENU_PRIM_SPRITE, 0, 6), 0x413413);\n        p[0].w.w0 = DMA_TAG_CNT(26);\n"
         "        for (side = 0; side < 2; side++, p += 6) {\n"
         "            SET_UVQ(&p[15], side ? w - 3 : 2, 0, 0x3F800000);\n            SET_W4(&p[16], 0x80, 0x80, 0x80, 0x80);\n"
         "            SET_W4(&p[17], side ? ((x + w) << 4) - w * 2 : x << 4, y << 4, 0xFFFFFF, 0);\n"
         "            SET_UVQ(&p[18], side ? w - 3 : 2, h, 0x3F800000);\n            SET_W4(&p[19], 0x80, 0x80, 0x80, 0x80);\n"
         "            SET_W4(&p[20], side ? (x + w) << 4 : (x << 4) + w * 2, (y + h) << 4, 0xFFFFFF, 0);\n        }\n    }\n"),
    ],
    "src/game/menu/tk/tk_draw.c": [
        ("    packet[1].data = SCE_GS_SET_TEX1(1, 0, 0, 0, 0, 0, 0);\n", "    packet[1].data = SCE_GS_SET_TEX1(1, 0, 1, 1, 0, 0, 0);\n"),
    ],
    # the sphere grid's face: in the middle of its window
    "src/game/abm/abmap_draw.c": [
        ("    abmap_packet_add_gs_reg(SCE_GS_SET_ALPHA(0, 1, 0, 1, 0), GS_REG_ALPHA_1);\n    mode = lpamng->portraitSlideMode;\n",
         "    abmap_packet_add_gs_reg(SCE_GS_SET_ALPHA(0, 1, 0, 1, 0), GS_REG_ALPHA_1);\n    port_group(x + 46);\n"
         "    mode = lpamng->portraitSlideMode;\n"),
        ("u64 sc = SCE_GS_SET_SCISSOR(x0, x1,", "u64 sc = SCE_GS_SET_SCISSOR(port_scissor(x0, 0), port_scissor(x1, 1),"),
        ("            abmap_packet_add_gs_reg(g_GsEnvScissorEntry, GS_REG_SCISSOR_1);\n            return;\n        }\n"
         "    } else if (mode == ABM_PORTRAIT_NEXT) {\n        off = -",
         "            abmap_packet_add_gs_reg(g_GsEnvScissorEntry, GS_REG_SCISSOR_1);\n            port_group_end();\n            return;\n"
         "        }\n    } else if (mode == ABM_PORTRAIT_NEXT) {\n        off = -"),
        ("lpamng->currentPlayer, x, y, 0x80, 0x80, 0x80, lpamng->textAlpha);\n"
         "    op_packet_add_ot_after_ppp((OpChain10 *)p, (g_pppPacketPtr - p) >> 4, 1, 0);\n}\n",
         "lpamng->currentPlayer, x, y, 0x80, 0x80, 0x80, lpamng->textAlpha);\n"
         "    op_packet_add_ot_after_ppp((OpChain10 *)p, (g_pppPacketPtr - p) >> 4, 1, 0);\n    port_group_end();\n}\n"),
    ],
    # the map in the corner of the picture: its window at the same distance from the edge, narrower as the land and the signs in it
    "src/game/rc/bg/rcbgDebug.c": [
        ("    if (flag != 0) {\n        sceVu0ViewScreenMatrix(out, scr->f1C, d, dy,", "    if (flag != 0) {\n        sceVu0ViewScreenMatrix(out, scr->f1C, a1 ? d : d * WIDE_VIEW, dy,"),
        ("    } else {\n        sceVu0ViewScreenMatrix(out, scr->f1C, d, dy,", "    } else {\n        sceVu0ViewScreenMatrix(out, scr->f1C, a1 ? d : d * WIDE_VIEW, dy,"),
    ],
    "src/game/rc/bg/rcbgGuide.c": [
        ("    gw = 32;\n", "    gw = 24;\n"),
        ("    w = scale * 256.0f;\n", "    w = scale * (256.0f * WIDE_VIEW);\n"),
        ("    h = w * 0.8125f;\n", "    h = scale * 208.0f;\n"),
        ("rcPrimBox(v[0], v[1], 6.0f, 7.0f, col);", "rcPrimBox(v[0], v[1], 6.0f * WIDE_VIEW, 7.0f, col);"),
        ("    pos[0] = g_GuidePosX - 256.0f;\n", "    pos[0] = g_GuidePosX - 256.0f;\n    if (pos[0] < -50.0f || pos[0] > 50.0f) {\n        pos[0] += g_GuideSize * (pos[0] < 0.0f ? -0.5f : 0.5f) * (1.0f - WIDE_VIEW);\n    }\n"),
    ],
    "src/game/rc/rcPacket.c": [
        ("[(cur >> 4) & 0xFFF] * r;", "[(cur >> 4) & 0xFFF] * r * WIDE_VIEW;"),
        ("[(ang >> 4) & 0xFFF] * r;", "[(ang >> 4) & 0xFFF] * r * WIDE_VIEW;"),
        ("    float hw = r * 0.5f;\n", "    float hw = r * 0.5f * WIDE_VIEW;\n"),
        ("    float y_out = hw * (7.0f / 6.0f);\n    float y_in = x_in * (7.0f / 6.0f);\n", "    float y_out = hw * (7.0f / 6.0f / WIDE_VIEW);\n    float y_in = x_in * (7.0f / 6.0f / WIDE_VIEW);\n"),
    ],
    # two sets of letters for debugging texts are the disc's: the port has its own (game/include/port_letters.h, one array for each file)
    "src/game/yi/yiOmdTex.c": [
        ("const u8 g_YiAsciiFont8x16[0x660] TEXT_SECTION __attribute__((aligned(YI_FONT_ALIGN))) = {\n",
         "#define PORT_LETTERS 16\n#include \"port_letters.h\"\n#if 0\n{\n"),
        ("0x08, 0x00, 0xE0, 0x03, 0x00, 0x00, 0x10, 0x46, /* 0x85 */\n};\n", "0x08, 0x00, 0xE0, 0x03, 0x00, 0x00, 0x10, 0x46, /* 0x85 */\n};\n#endif\n"),
    ],
    "src/game/yi/yiDebugText.c": [
        ("const u8 g_YiAsciiFont8x8[0x200] TEXT_SECTION __attribute__((aligned(256))) = {\n",
         "#define PORT_LETTERS 8\n#include \"port_letters.h\"\n#if 0\n{\n"),
        ("    0x00, 0x00, 0x00, 0x30, 0x6B, 0x06, 0x00, 0x00, /* _ */\n};\n", "    0x00, 0x00, 0x00, 0x30, 0x6B, 0x06, 0x00, 0x00, /* _ */\n};\n#endif\n"),
    ],
}
