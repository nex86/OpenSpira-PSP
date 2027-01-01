"""The port's text changes to the decomp's sources after the mechanical ones of tools/prepare_decomp.py: file -> [(old, new), ...].
Each old text must still occur (all occurrences are replaced); prepare_decomp.py stops when an update of the decomp moved it."""

PATCHES = {
    # Less memory on a PSP-1000 (host_small): what the port never fills, and what only battles need.
    "src/game/yi/yiMap.c": [
        ("void yiTexReadCallback(CdReadRequest *req)\n{\n", "int port_map_textures(int index, int size, void **buffer);\nint port_map_textures_sector(void);\nvoid *port_map_textures_read(void *buffer);\n\nvoid yiTexReadCallback(CdReadRequest *req)\n{\n"),
        ("int yiTexReadNB(int id, int n)\n{\n", "static void textures_callback(CdReadRequest *req)\n{\n    req->user.model.data = port_map_textures_read(req->user.model.data);\n    yiTexReadCallback(req);\n}\n\nint yiTexReadNB(int id, int n)\n{\n    int streamed;\n"),
        ("        buf = yiMalloc64(size);\n        g_YiRenderWork.w67F20 |= 0xC0;\n", "        streamed = port_map_textures(file, size, &buf);\n        if (!streamed) {\n            buf = yiMalloc64(size);\n        }\n        g_YiRenderWork.w67F20 |= 0xC0;\n"),
        ("        return vt->readFile(file, buf, yiTexReadCallback, &req[0]);\n", "        if (streamed) {\n            return vt->readSectors(port_map_textures_sector(), buf, 2048, textures_callback, &req[0]);\n        }\n        return vt->readFile(file, buf, yiTexReadCallback, &req[0]);\n"),
        # a map that is bigger than the memory comes in small pieces: game/src/game/yi/port_map_stream.c
        ("int yiMapReadMaster(int a, int b, int c, int d, int e) {\n",
         "int port_map_stream(int index, int size, void **buffer);\nvoid *port_map_stream_read(void *buffer);\nint port_map_textures(int index, int size, void **buffer);\nvoid *port_map_textures_read(void *buffer);\n\n"
         "static YiMapHeader *port_map_file(int group, int file, int objects)\n{\n    SysVt *vt = GetCD();\n    int size;\n    void *buf;\n\n    vt->f10(group);\n    size = vt->f14(file);\n"
         "    if (size != 0 && (objects ? port_map_stream(file, size, &buf) : port_map_textures(file, size, &buf))) {\n        vt->f8(0);\n"
         "        return objects ? port_map_stream_read(buf) : port_map_textures_read(buf);\n    }\n    return yiCdReadFileAlloc(group, file);\n}\n\n"
         "int yiMapReadMaster(int a, int b, int c, int d, int e) {\n"),
        ("        p = yiCdReadFileAlloc(a, b);\n", "        p = port_map_file(a, b, 0);\n"),
        ("        p = yiCdReadFileAlloc(c, d);\n", "        p = port_map_file(c, d, 1);\n"),
        ("void yiObjReadCallback(CdReadRequest *req)\n{\n", "int port_map_stream(int index, int size, void **buffer);\nint port_map_sector(void);\nvoid *port_map_stream_read(void *buffer);\n\nvoid yiObjReadCallback(CdReadRequest *req)\n{\n"),
        ("int yiObjReadNB(int id, int n, int c)\n{\n", "static void stream_callback(CdReadRequest *req)\n{\n    port_map_stream_read(req->user.model.data);\n    yiObjReadCallback(req);\n}\n\nint yiObjReadNB(int id, int n, int c)\n{\n    int streamed;\n"),
        ("        buf = yiMalloc64(size);\n        g_YiRenderWork.w67F20 |= 0xA0;\n", "        streamed = port_map_stream(file, size, &buf);\n        if (!streamed) {\n            buf = yiMalloc64(size);\n        }\n        g_YiRenderWork.w67F20 |= 0xA0;\n"),
        ("        vt->f10(id);\n        return vt->readFile(file, buf, yiObjReadCallback, &req[1]);\n", "        vt->f10(id);\n        if (streamed) {\n            return vt->readSectors(port_map_sector(), buf, 2048, stream_callback, &req[1]);\n        }\n        return vt->readFile(file, buf, yiObjReadCallback, &req[1]);\n"),
        ("void yiInit(void)\n{\n    yiRender_init(&g_YiRenderWork, 0, 0x3000, 0x2400);\n",
         "int host_small(void);\n\nvoid yiInit(void)\n{\n"
         "    yiRender_init(&g_YiRenderWork, 0, host_small() ? 0x400 : 0x3000, host_small() ? 0x400 : 0x2400); /* at most 704 bytes: the map's packets go past it */\n"),
        ("void yiInit(void)\n{\n", "void port_map_read(YiRenderWork *s, YiMapHeader *file);\n\nvoid yiInit(void)\n{\n"),
        ("        if (h != 0) {\n            yiArc_readmem(&g_YiRenderWork, h);\n        }\n", "        if (h != 0) {\n            port_map_read(&g_YiRenderWork, p);\n        }\n"),
        ("    if (h != 0) {\n        yiArc_readmem(&g_YiRenderWork, h);\n    }\n", "    if (h != 0) {\n        port_map_read(&g_YiRenderWork, p);\n    }\n"),
    ],
    "src/game/battle/ms_effect_common.c": [ # the status effects: for each battle anew
        ("void MsEtEffectRead(void)\n{\n    int size;\n",
         "int host_small(void);\nstatic int s_battle;\n\nvoid MsEtEffectRead(void)\n{\n    int size;\n\n    if (host_small() && !s_battle) {\n        return;\n    }\n"),
        ("void MsEtEffectSet(void) {\n", "void port_battle_effects(void) { /* before the battle's other tables (ms_battle.c): so the largest one gets the place at the start of the heap (port_store.c) */\n    if (host_small() && g_MsEtEffectBuf == 0) {\n        s_battle = 1;\n        MsEtEffectRead();\n        s_battle = 0;\n    }\n}\n\nvoid MsEtEffectSet(void) {\n    port_battle_effects();\n"),
        ("void MsEtEffectStop(void) {\n", "void MsEtEffectFree(void);\n\nvoid MsEtEffectStop(void) {\n    if (host_small()) {\n        MsEtEffectFree();\n        return;\n    }\n"),
        ("        op_et_battle_effect_free();\n        user_free(g_MsEtEffectBuf, 5);\n", "        op_et_battle_effect_free();\n        if (host_small()) {\n            op_et_battle_free();\n        }\n        user_free(g_MsEtEffectBuf, 5);\n"),
    ],
    "src/game/particle/eiProg/pppField.c": [ # most seen: 269 KB for all effects of a place together
        ("extern HBlk *g_pppFpHeapBlock;\n", "extern HBlk *g_pppFpHeapBlock;\nint host_small(void);\nextern int port_particles_left; /* port_heap.c */\nint port_in_battle(void); /* port_store.c */\nint port_particle_packets(void);\nint port_particles_later(int size);\n"),
        ("        if (g_pppFpPdt->header.heapPages != 0) {\n", "        if (g_pppFpPdt->header.heapPages != 0 && !port_particles_later(g_pppFpPdt->header.heapPages << 13)) {\n"),
        ("    if (g_pppFpPacketBuf == 0) {\n        switch (g_pppFpPdt->header.bufTier) {\n",
         "    if (g_pppFpPacketBuf == 0) {\n        switch (host_small() ? -1 : g_pppFpPdt->header.bufTier) {\n        case -1:\n            g_pppFpPacketSize = port_in_battle() ? 0x18000 : port_particle_packets(); /* in battles 25 KB were the most; 64 KB stay free for the next effect */\n            break;\n"),
        ("        if (s80->status == PPP_SLOT_IDLE) {\n            continue;\n        }\n        ent = &g_pppFpPdt->ents[i];\n",
         "        if (s80->status == PPP_SLOT_IDLE) {\n            continue;\n        }\n"
         "        if (host_small() && (u8 *)g_pppPacketPtr - (u8 *)g_pppFpPacketBuf > g_pppFpPacketSize - 0x10000) { /* the rest waits: no place for another effect */\n"
         "            port_particles_left++;\n            continue;\n        }\n        ent = &g_pppFpPdt->ents[i];\n"),
    ],
    "src/game/op/op_effect_run.c": [
        ("void op_effect_init(int unused)\n{\n", "void port_particles_init(void *buffer, int size); /* port_store.c */\n\nvoid op_effect_init(int unused)\n{\n"),
        ("    pppInitEnv(&g_OpPartHeapMgr, 0, g_OpPartHeapBuf, OP_PARTICLE_HEAP_SIZE);\n", "    port_particles_init(g_OpPartHeapBuf, OP_PARTICLE_HEAP_SIZE);\n"),
    ],
    "src/game/chr/cache.c": [
        # files in the second heap (port_store.c) close their gaps there, and do not move out
        ("void *Sg_MemCache_SerchFree(void *mem);\n\ns32 Cache_SweepBG(s32 flag)\n", "void *Sg_MemCache_SerchFree(void *mem);\nint port_store_used(void);\nint port_store_has(void *payload);\nint port_store_away(void *payload);\n\ns32 Cache_SweepBG(s32 flag)\n"),
        ("        if (h->payload == 0) {\n            continue;\n        }\n        if (h->locked != 0) {\n", "        if (h->payload == 0 || port_store_away(h->payload)) {\n            continue;\n        }\n        if (h->locked != 0) {\n"),
        ("    Sg_MemRelinkHeap0();\n    Cache_SortSweepList(count, 1);\n", "    Sg_MemRelinkHeap0();\n    port_store_used();\n    Cache_SortSweepList(count, 1);\n"),
        ("        h = g_CacheSweepList[i];\n        free_ptr = Sg_MemCache_SerchFree(h->payload);\n",
         "        h = g_CacheSweepList[i];\n        if (port_store_has(h->payload)) {\n            continue;\n        }\n        free_ptr = Sg_MemCache_SerchFree(h->payload);\n"),
        ("    Cache_FreeEntry(best);\n    Cache_SweepBGAll();\n", "    Cache_FreeEntry(best);\n    if (port_keeps_places) {\n        return 0;\n    }\n    Cache_SweepBGAll();\n"),
        ("s32 Cache_OverFlow(void)\n{\n", "extern s32 port_keeps_places;\n\ns32 Cache_OverFlow(void)\n{\n"),
    ],
    "src/game/chr/ch_data.c": [
        ("void *user_mallocTail(int size, int kind, const char *file, int line);\n", "void *port_store_tail(int size, int kind, const char *file, int line);\n"),
        ("    mem = user_mallocTail(((size + 0x8F)", "    mem = port_store_tail(((size + 0x8F)"),
        # a group whose motions are read one by one, port_clip.c
        ("s32 Ch_MgrpRead(int id, int grp)\n{\n", "s32 port_clip_group(s32 id, s32 group, s32 file);\n\ns32 Ch_MgrpRead(int id, int grp)\n{\n"),
        ("    g_CdSys.f10(0xC);\n    size = g_CdSys.f14(file);\n", "    mem = port_clip_scene(file, x);\n    if (mem != 0) {\n        return mem;\n    }\n    g_CdSys.f10(0xC);\n    size = g_CdSys.f14(file);\n"),
        ("void *Ch_RomReadEventMGRP(int file, int x)\n{\n", "void *port_clip_scene(s32 file, s32 number);\n\nvoid *Ch_RomReadEventMGRP(int file, int x)\n{\n"),
        ("    idx = idx + grp + 1;\n", "    idx = idx + grp + 1;\n    if (port_clip_group(id, grp, idx)) {\n        return 0;\n    }\n"),
    ],
    # The PSP has no doubles: the same results without them, for every float.
    "include/ffx/particle_scroll.h": [
        ("    (work)->uv.u = (float)fmod((double)(work)->uv.u, 32768.0); \\\n    (work)->uv.v = (float)fmod((double)(work)->uv.v, 32768.0); \\\n",
         "    if (!(__builtin_fabsf((work)->uv.u) < 32768.0f)) (work)->uv.u = (float)fmod((double)(work)->uv.u, 32768.0); \\\n"
         "    if (!(__builtin_fabsf((work)->uv.v) < 32768.0f)) (work)->uv.v = (float)fmod((double)(work)->uv.v, 32768.0); \\\n"),
    ],
    "src/game/particle/eiProg/pppYanagi.c": [
        ("        w->u.offset = (float)fmod(", "        if (!(__builtin_fabsf(w->u.offset) < 32768.0f)) w->u.offset = (float)fmod("),
        ("        w->uv.u = (float)fmod(", "        if (!(__builtin_fabsf(w->uv.u) < 32768.0f)) w->uv.u = (float)fmod("),
        ("        w->uv.v = (float)fmod(", "        if (!(__builtin_fabsf(w->uv.v) < 32768.0f)) w->uv.v = (float)fmod("),
        ("        w->v.offset = (float)fmod(", "        if (!(__builtin_fabsf(w->v.offset) < 32768.0f)) w->v.offset = (float)fmod("),
    ],
    "src/game/yi/yiAnim.c": [
        ("if (v[i] > 3.141592653589793) {", "if (v[i] > 3.1415925f) { /* the largest float below pi */"),
        ("if (v[i] < -3.141592653589793) {", "if (v[i] < -3.1415925f) {"),
    ],
    "src/game/particle/eiProg/pppPointLight.c": [("(1.0 / 64.0)", "(1.0f / 64.0f)")],
    "src/game/chr/chr_model.c": [
        ("    sceVu0UnitMatrix(slot->matrix10);\n", ""),  # the port's order of the fields, without what only the root has
        ("slot->rotation[2] = slot->fFC = 0.0f;", "slot->rotation[2] = 0.0f;"),
        ("slot->translation[2] = slot->f10C = 0.0f;", "slot->translation[2] = 0.0f;"),
        ("slot->scale[2] = slot->f11C = 1.0f;", "slot->scale[2] = 1.0f;"),
        ("/* The same image can move repeatedly", "void gfx_new_models(const void *from, const void *to);\n\n/* The same image can move repeatedly"),
        ("    diff = DISC_ADDR(hdr) - hdr->mappedBase;\n",
         "    diff = DISC_ADDR(hdr) - hdr->mappedBase;\n    gfx_new_models(Ch_ModelGetData(0, hdr->models + diff, hdr->version), Ch_ModelGetData(hdr->modelCount, hdr->models + diff, hdr->version));\n"),
        ("        if (entry->normals == 0) {\n", "        if (entry->normals == 0) {\n            entry->turned = 0;\n        }\n        if (entry->normals == 0 && PORT_VECTORS) {\n"),
        # game/src/game/chr/port_memory.c: what they need on a PSP-1000
        ("        if (entry->positions == 0) {\n", "        if (entry->positions == 0 && (PORT_VECTORS || entry->data->groupCount != 0)) {\n"),
        ("    FLAGS_SET(chr, 43, 0);\n    FLAGS_SET(chr, 37, 0);\n", "    FLAGS_SET(chr, 43, 0);\n    FLAGS_SET(chr, 37, 0);\n#ifdef FIGURE_CHECK\n    port_check_vectors(chr, -1);\n#endif\n"),
        ("void Ch_ModelCreatePacket(Chr *chr)\n{\n", "#include \"ffx/port_memory.h\"\n#ifdef FIGURE_CHECK\n#define PORT_VECTORS 1\n#else\n#define PORT_VECTORS !port_small_figures\n#endif\n"
         "void Ch_ModelCreatePacket(Chr *chr)\n{\n"),
    ],
    "include/ffx/effect_overlay.h": [
        ("    BATTLE_EFFECT_OVERLAY_ADDR = EE_ADDR(0x01B00000),\n", ""),
        ("/* BtlChr.effectState.", "#define BATTLE_EFFECT_OVERLAY_ADDR EE_ADDR(0x01B00000)\n\n/* BtlChr.effectState."),
    ],
    "include/ffx/menu_work_addr.h": [
        # with files of figures in the second heap (port_store.c) the menus work above it
        ("#define TO_BUF_SUB0_ADDR     EE_ADDR(0x1C80000)", "extern uptr port_menu_faces;\nextern int port_menu_narrow;\nu8 *port_menu_block(int i);\n#define TO_BUF_SUB0_ADDR     (port_menu_narrow ? port_menu_faces : EE_ADDR(0x1C80000))"),
        ("#define TO_BUF_SUB1_ADDR     EE_ADDR(0x1CA0000)", "#define TO_BUF_SUB1_ADDR     (TO_BUF_SUB0_ADDR + 0x20000)"),
        ("#define TO_BUF_SMALL_FACE_ADDR EE_ADDR(0x1CC0000)", "#define TO_BUF_SMALL_FACE_ADDR (TO_BUF_SUB0_ADDR + 0x40000)"),
        ("#define TO_BUF_PKT_TMP_ADDR  EE_ADDR(0x1D80000)", "#define TO_BUF_PKT_TMP_ADDR  EE_ADDR(port_menu_narrow ? 0x1D70000 : 0x1D80000)"),
        ("#define TO_BUF_PKT_TMP_SIZE  0x80000", "#define TO_BUF_PKT_TMP_SIZE  (port_menu_narrow ? 0x10000 : 0x80000)"),
        ("#define TO_BUF_PKT_TMP_KICK  0x75300", "#define TO_BUF_PKT_TMP_KICK  (port_menu_narrow ? 0x8000 : 0x75300)"),
        # a battle's texts and bars: on a PSP-1000 figures have the rest (port_store.c)
        ("#define TO_BUF_CMD_REC_SIZE  0x100000", "extern int port_packets_short;\n#define TO_BUF_CMD_REC_SIZE  (port_packets_short ? 0x60000 : 0x100000)"),
        ("#define TO_BUF_CMD_REC_KICK  0xF0000", "#define TO_BUF_CMD_REC_KICK  (port_packets_short ? 0x50000 : 0xF0000)"),
        ("#define TO_BUF_WORK_ADDR     0x800000",
         "#define TO_BUF_WORK_ADDR     ((uptr)ee_work)"),
        ("#define TO_BUF_WORK_SIZE     0x200000", "#define TO_BUF_WORK_SIZE     ee_workSize"),
    ],
    # game/src/game/chr/port_memory.c asks for memory where nothing may move
    "src/game/main/mem.c": [
        ("    R0Blk *blk = (R0Blk *)a - 1;\n\n    if (a != 0) {\n        if ((blk->flags & 0xF) == 0) {\n", "    R0Blk *blk = (R0Blk *)a - 1;\n\n    if (a != 0 && !port_store_later(a)) {\n        if ((blk->flags & 0xF) == 0) {\n"),
        ("void Sg_MemFree(void *a, s32 kind)\n{", "int port_store_later(void *payload); /* port_store.c */\n\nvoid Sg_MemFree(void *a, s32 kind)\n{"),
        ("Sg_MemInit(0, EE_ADDR(0xA00000), EE_ADDR(0x01B00000));", "port_heap_init();"),
        ("void Sg_MemSetup(void)\n{", "void port_heap_init(void); /* port_ranges.c */\n\nvoid Sg_MemSetup(void)\n{"),
        ("        BREAK();\n#endif\n    }\n    return Sg_MemGet(from_tail", "        port_heap_full(aligned_sz);\n#endif\n    }\n    return Sg_MemGet(from_tail"),
        ("void *Sg_MemGet(s32 from_tail, s32 heap_id, s32 kind, s32 size, void *name)\n{\n", "void port_heap_full(s32 size);\nint port_store_all(void); /* port_store.c */\n\nvoid *Sg_MemGet(s32 from_tail, s32 heap_id, s32 kind, s32 size, void *name)\n{\n"),
        ("    if (heap_id != 0 || (Ch_MemMove_Over()", "    if (heap_id == 0 && port_store_all()) {\n        const s32 mask = g_SgMemAlignMask;\n        void *p;\n\n        g_SgMemErrorIgnore = 1;\n        p = Sg_MemGet(from_tail, 2, kind, size, name);\n        if (p != 0) {\n            return p;\n        }\n        g_SgMemAlignMask = mask;\n    }\n    if (heap_id != 0 || (Ch_MemMove_Over()"),
        ("(Ch_MemMove_Over() == 0 && Cache_OverFlow() != 0)", "port_make_more_room() == 0"),
        ("    g_SgMemErrorIgnore = 0;\n    return blk + 1;\n", "    g_SgMemErrorIgnore = 0;\n    if (port_heap_watch) {\n        port_heap_note(blk, name);\n    }\n    return blk + 1;\n"),
        ("void Sg_MemClearStrAll(void)\n{", "extern int port_heap_watch;\nvoid port_heap_note(void *block, const char *name);\ns32 port_make_more_room(void);\n\nvoid Sg_MemClearStrAll(void)\n{"),
    ],
    "src/game/op/op_bucket.h": [
        ("    OP_BUCKET_APPEND(head, pkt);\n}",
         "    OP_BUCKET_APPEND(head, pkt);\n    gfx_bucket_used(head);\n}"),
    ],
    # 128-bit integers do not exist on 32-bit targets
    "include/common.h": [
        ("typedef unsigned int u_long128 __attribute__((mode(TI)));",
         "typedef struct { unsigned long long lo, hi; } __attribute__((aligned(16))) u_long128;\n"
         "static inline u_long128 u128_int(long long v) { u_long128 r; r.lo = v; r.hi = v >> 63; return r; }\n"
         "#define U128_SET(l, v) ((l) = _Generic((l), u_long128: u128_int((long long)(v)), default: (v)))\n"
         "/* EE main memory: the data of the disc's executable, the heap and the fixed work areas (port, host/ee_mem.h) */\n"
         "extern unsigned char ee_mem[];\n"
         "#define ee_spr ((unsigned char *)0x00010000) /* the PSP has such a memory too, as large and as fast */\n"
         "#include \"ee_layout.h\"\n"
         "/* The PS2's memory: the program's variables, a gap that nothing uses, the heap (0xA00000), the fixed work areas (EE_TOP). ee_mem has the first and the\n"
         " * last, side by side; the heap is where src/ee_mem.c put it, and as large as the PSP allows. */\n"
         "#define EE_ADDR(a) ((uptr)ee_mem + ((a) - EE_LO) - ((a) >= EE_TOP ? EE_TOP - EE_GAP : 0))\n"
         "extern unsigned char *ee_heap, *ee_heapEnd, *ee_work;\n"
         "extern unsigned int ee_workSize;\n"
         "unsigned int ee_ps2(unsigned int p); /* the PS2's address of what is there; 0xFFFFFFFF = it has none */\n"
         "unsigned int ee_host(unsigned int a); /* the way back, for an address that comes from the disc; 0 = nothing is there */\n"
         "#define EE_PS2(p) ee_ps2((unsigned int)(p))\n"
         "#define WIDE_VIEW (272.0f * 4 / 3 / 480) /* the cameras see more at the sides; the whole picture is stretched to 480 x 272 */\n"
         "#define EE_SPR(a) ((uptr)ee_spr + ((a) - 0x70000000))\n"
         "/* hardware registers as plain memory: 0x1000xxxx, then 0x1200xxxx. No DMA runs on its own, so STR bits read 0. */\n"
         "extern unsigned char ee_hw[];\n"
         "#define EE_HW(a) ((uptr)ee_hw + (((a) & 0xFFFF) | ((a) >> 9 & 0x10000)))\n"
         "/* what a write of STR started: */\n"
         "void eeGifKick(void);  /* GIF DMA, normal mode, from D2_MADR and D2_QWC */\n"
         "void eeGifChain(void); /* GIF DMA, source chain from D2_TADR */\n"
         "void eeFromSpr(void);  /* scratchpad D8_SADR to D8_MADR, D8_QWC quadwords */\n"
         "#include \"port_wide.h\""),
        ("#define U128(hi, lo) (((u_long128)0x##hi##ULL << 64) | 0x##lo##ULL)",
         "#define U128(hi, lo) ((u_long128){ 0x##lo##ULL, 0x##hi##ULL })"),
    ],
    # the scheduler's numbers, one in each quadword
    "include/ffx/types_core.h": [
        ("    u_long128 resume, stackPointer, framePointer, globalPointer, k1;",
         "    s32 resume __attribute__((aligned(16)));\n    u_long128 stackPointer, framePointer, globalPointer, k1;"),
        ("    u_long128 arg; /*", "    s32 arg __attribute__((aligned(16))); /*"),
        ("    u_long128 priority; /*", "    s32 priority __attribute__((aligned(16))); /*"),
        ("    u_long128 delay; /*", "    s32 delay __attribute__((aligned(16))); /*"),
        ("    u8 stack[0x1000];\n} SaTask;", "    u8 stack[0x1000] __attribute__((aligned(16)));\n} SaTask;"),
        ("    u_long128 prioritiesLeft, taskCount;",
         "    s32 prioritiesLeft __attribute__((aligned(16)));\n    s32 taskCount __attribute__((aligned(16)));"),
    ],
    "include/ffx/dma_channel.h": [
        # bit 31 of a scratchpad address is not needed: the renderer takes pointers
        ("((u32)(uptr)(packet) | 0x80000000U)", "((u32)(uptr)(packet))"),
        ("((const void *)((uptr)(packet) | 0x80000000U))", "((const void *)(packet))"),
        ("#define DMA_SCRATCHPAD_CPU(address) ((uptr)(address) - 0x80000000U)", "#define DMA_SCRATCHPAD_CPU(address) ((uptr)(address))"),
        ("#define DMA_TAG_END(qwc) (0x70000000ULL | (qwc))",
         "#define DMA_TAG_END(qwc) (0x70000000ULL | (qwc))\n#define DMA_TAG_END_Q(qwc) u128_int(DMA_TAG_END(qwc))"),
    ],
    # the packets go to the port's renderer at once: no ring buffer, no transfer from the scratchpad
    "src/game/main/sg_mfifo.c": [
        ("        while (*(volatile u32 *)EE_HW(0x1000D000) & 0x100) { /* volatile: DMA D8_CHCR (fromSPR) (HW MMIO) */\n"
         "            g_SgMfifoBusyWaits++;\n        }\n        bytes = qwc << 4;",
         "        gfx_mfifo(EE_SPR(g_SgMfifoSide ? 0x70002000 : 0x70000000), qwc);\n        g_SgMfifoSide ^= 1;\n"
         "        return (void *)(uptr)EE_SPR(g_SgMfifoSide ? 0x70002000 : 0x70000000);\n        bytes = qwc << 4;"),
        ("void Sg_MFIFOReset(void)\n{\n", "void gfx_mfifo(uptr packet, int qwc);\nvoid gfx_mfifo_reset(void);\n\n"
         "void Sg_MFIFOReset(void)\n{\n    gfx_mfifo_reset();\n    Sg_MFIFOInitState(0x800000);\n    return;\n"),
    ],
    # a note for the developers' debugger outside the game's memory
    # ffxprep can make a figure's image half as large; its links then still have the old size, in which the models count. src/gfx_vu1.c looks at pad13
    "src/game/chr/ch_texture.c": [
        ("        Ch_TextureSetRegs(&CHR_TEX_LINKS(s)[i], (ChrTextureInfo *)work + i);\n",
         "        ChrTextureInfo *info = (ChrTextureInfo *)work + i;\n        const ChrTextureImage *image = &CHR_TEX_IMAGES(s)[CHR_TEX_LINKS(s)[i].imageIndex];\n\n"
         "        Ch_TextureSetRegs(&CHR_TEX_LINKS(s)[i], info);\n        info->pad13[0] = CHR_TEX_LINKS(s)[i].imageIndex < s->imageCount && image->w * 2 == info->imageWidth;\n"
         "        if (info->pad13[0]) {\n            info->tex0.bits.TBW = image->w / 64;\n            info->tex0.bits.TW--;\n            info->tex0.bits.TH--;\n        }\n"),
    ],
    "src/game/chr/ch_draw_tex.c": [("    *(void **)0x00100000 = ptr;\n", "")],
    # the draw request in the file holds addresses of the PS2's memory: work buffer, matrices
    # on a PSP-1000 the map's moving texture is kept with half the width and height: game/src/game/yi/port_map_stream.c
    "src/game/rc/bg/rcbgTrxTex.c": [
        ("    p->tag.qwc = img->stride / 16;\n    p->tag.id = 0;\n    p->tag.addr = (u32)(uptr)rcbgTrxGetEntry(img, img->pendingFrame);\n",
         "    p->tag.qwc = port_frame_quadwords(img);\n    p->tag.id = 0;\n    p->tag.addr = (u32)(uptr)port_frame(img, img->pendingFrame);\n"),
        ("void rcbgTrxSendFrame(RcbgTrx *img)\n{", "void rcbgTrxSendFrame(RcbgTrx *img)\n{"),
        ("void rcbgTrxDraw(RcbgObject *item)\n{", "int port_send_kept(RcbgTrx *img);\n\nvoid rcbgTrxDraw(RcbgObject *item)\n{"),
        ("R2Qw *rcbgTrxPacketMake(RcbgTrx *img, R2Qw *p)\n{", "int port_frame_quadwords(const RcbgTrx *img);\nvoid *port_frame(RcbgTrx *img, int n);\n\nR2Qw *rcbgTrxPacketMake(RcbgTrx *img, R2Qw *p)\n{"),
        ("    p->tag.qwc = img->stride / 16;\n    p->tag.id = 0x3000;\n    p->tag.addr = (u32)(uptr)rcbgTrxGetEntry(img, img->pendingFrame);\n",
         "    p->tag.qwc = port_frame_quadwords(img);\n    p->tag.id = 0x3000;\n    p->tag.addr = (u32)(uptr)port_frame(img, img->pendingFrame);\n"),
        ("    if (img->pendingFrame != -1) {\n        rcbgTrxSendFrame(img);\n", "    if (img->pendingFrame != -1) {\n        if (!port_send_kept(img)) {\n            rcbgTrxSendFrame(img);\n        }\n"),
    ],
    "src/game/rc/bg/rcbgLoad.c": [
        ("    rcdtParseAdvance(r, o->frameCount * o->stride);\n", "    rcdtParseAdvance(r, o->frameCount * o->stride);\n    port_frames_loaded(o);\n"),
        ("void rcbgTrxLoad(RcbgTrx *o, RcdtParse *r) {", "void port_frames_loaded(RcbgTrx *o);\n\nvoid rcbgTrxLoad(RcbgTrx *o, RcdtParse *r) {"),
        ("    rcdtParseGetBin(r, o->drawState.bytes, 0x70);",
         "    rcdtParseGetBin(r, o->drawState.bytes, 0x70);\n    ee_draw_request(o->drawState.bytes);"),
        # title, logos: port_pictures.c
        ("    rcbgTrxLoad(tex->img, r);\n    rcbgLayerLoadCalcCenter(v);", "    rcbgTrxLoad(tex->img, r);\n    rcbgLayerLoadCalcCenter(v);\n    port_picture(v);"),
        ("void rcbgLayerLoad(RcbgLayer *v, RcdtParse *r) {", "void port_picture(RcbgLayer *v);\n\nvoid rcbgLayerLoad(RcbgLayer *v, RcdtParse *r) {"),
        ("void rcbgModelLoad(S2Vt *o, RcdtParse *r) {", "void ee_draw_request(unsigned char *request);\n\nvoid rcbgModelLoad(S2Vt *o, RcdtParse *r) {"),
    ],
    # skinning and cloth on the VFPU (game/include/vfpu_skin.h)
    "src/game/main/sg_c.h": [
        ("/* Records with 8-bit weights.", "#ifndef VFPU_COMPARE\n#include \"vfpu_skin.h\"\n#define sgEnvelope8 vfpu_envelope8\n#define sgEnvelope16 vfpu_envelope16\n"
         "#else\n/* Records with 8-bit weights."),
        ("                            (float)records[weightAt] * 0.0001f, add);\n        }\n    }\n}\n",
         "                            (float)records[weightAt] * 0.0001f, add);\n        }\n    }\n}\n#endif\n"),
    ],
    "src/game/chr/ch_calc.c": [
        # those that are far away move only in each second step: port_rests in port_figure.c
        ("    slot = chr->slots;\n    for (i = 0; i < chr->hdr->boneCount; i++, slot++) {\n        if (slot->replaceMatrix != 0) {",
         "    if (port_rests(chr)) {\n        return;\n    }\n    slot = chr->slots;\n    for (i = 0; i < chr->hdr->boneCount; i++, slot++) {\n        if (slot->replaceMatrix != 0) {"),
        ("void Ch_CalcElement(Chr *chr)\n{\n", "s32 port_rests(Chr *chr);\n\nvoid Ch_CalcElement(Chr *chr)\n{\n"),
        ("    chr->slots[i].replaceMatrix = v;\n", "    chr->slots[i].replaceMatrix = v;\n    port_awake(chr);\n"),
        ("void Ch_ElemSetReplaceMatrix(Chr *chr, s32 i, void *v)\n{\n#ifdef FFX_TARGET_OPM\n    if ((u32)v & 15) {\n"
         "        DebugPrintf(g_ChCalcReplaceMatrixFmt, chr->name, i, v);\n        BREAK();\n    }\n#endif\n",
         "void port_awake(Chr *chr);\n\nvoid Ch_ElemSetReplaceMatrix(Chr *chr, s32 i, void *v)\n{\n#ifdef FFX_TARGET_OPM\n    if ((u32)v & 15) {\n"
         "        DebugPrintf(g_ChCalcReplaceMatrixFmt, chr->name, i, v);\n        BREAK();\n    }\n#endif\n"),
        # the VFPU loads them with 16 bytes at once, and the stack only has a multiple of 8
        ("    Vec4 m0[4];\n    Vec4 m1[4];\n    s32 do_norm = 0;", "    Vec4 m0[4] __attribute__((aligned(16)));\n    Vec4 m1[4] __attribute__((aligned(16)));\n    s32 do_norm = 0;"),
        # Normals that may be old for a while: each figure once in a round, not again and again while there is time. The original never comes to the
        # first figure if it is the only one. A PSP that has no time left does one in each step, as a PS2 with little time.
        ("    if (n < 39) {\n        return;\n    }\n    n /= 40;\n", "    n = n < 40 ? 1 : n / 40;\n"),
        ("        if (p == g_ChrCalcNormCursor) {\n            break;\n        }\n        if (p->active", "        if (p->active"),
        ("            n--;\n            g_ChrCalcNormCursor = p;\n        }\n    }\n", "            n--;\n            g_ChrCalcNormCursor = p;\n        }\n        if (p == end) {\n            break;\n        }\n    }\n"),
        ("    p = g_ChrCalcNormCursor;\n    while (n != 0) {", "    p = end = g_ChrCalcNormCursor;\n    while (n != 0) {"),
        ("    s32 n = 500 - Sg_GetFuka(0);\n    Chr *p;\n", "    s32 n = 500 - Sg_GetFuka(0);\n    Chr *p, *end;\n"),
        ("    prev = -1;\n    for (i = 0; i < chr->hdr->envelopeCount; i++) {", "    if (port_skin(chr)) {\n        return;\n    }\n    prof_count[0]++, prof_count[1] += do_norm;\n    prev = -1;\n    for (i = 0; i < chr->hdr->envelopeCount; i++) {"),
        ("        if (prev != e->baseBone) {\n            prev = e->baseBone;\n            sceVu0InversMatrix(m1, chr->slots[prev].baseMatrix);",
         "        if (chr->ents[e->model].moves) {\n            continue;\n        }\n        if (prev != e->baseBone) {\n            prev = e->baseBone;\n            sceVu0InversMatrix(m1, chr->slots[prev].baseMatrix);"),
        ("void Apply_Envelope(Chr *chr)\n{\n", "extern u32 prof_count[];\ns32 port_skin(Chr *chr); /* the GE moves all of it */\n\nvoid Apply_Envelope(Chr *chr)\n{\n    static s32 turned;\n"),
        ("            sg_normalize(ent->normals, ent->data->normalCount);\n", "            if (ent->moves) {\n                continue;\n            }\n            sg_normalize(ent->normals, ent->data->normalCount);\n            ent->turned = ++turned;\n"),
        # the port's order of a bone's fields, see types_chr.h below
        ("    ChrSlot *slot;\n\n    CH_CHECK_LOCAL(g_ChCalc, chr, 696);\n    slot = &chr->rootBone;\n    sceVu0UnitMatrix(slot->baseMatrix);\n",
         "    ChrSlot *slot;\n    ChrRootSlot *root = &chr->rootBone;\n\n    CH_CHECK_LOCAL(g_ChCalc, chr, 696);\n"
         "    sceVu0UnitMatrix(root->baseMatrix);\n"),
        ("slot->matrix10", "root->matrix10"),
        ("slot->matrix50", "root->matrix50"),
        # a bone's matrix in one go
        ("#include \"vu0.h\"\n", "#include \"vu0.h\"\n#include \"vfpu_skin.h\"\n"),
        ("            sceVu0UnitMatrix(SPAD_MAT);\n            SPAD_MAT[0][0] = slot->scale[0];\n            SPAD_MAT[1][1] = slot->scale[1];\n"
         "            SPAD_MAT[2][2] = slot->scale[2];\n            sceVu0RotMatrixX(SPAD_MAT, SPAD_MAT, slot->rotation[0]);\n"
         "            sceVu0RotMatrixY(SPAD_MAT, SPAD_MAT, slot->rotation[1]);\n            sceVu0RotMatrixZ(SPAD_MAT, SPAD_MAT, slot->rotation[2]);\n"
         "            SPAD_MAT[3][0] = slot->translation[0];\n            SPAD_MAT[3][1] = slot->translation[1];\n            SPAD_MAT[3][2] = slot->translation[2];\n"
         "            sceVu0MulMatrix(slot->baseMatrix, slot->parent->baseMatrix, SPAD_MAT);\n",
         "            vfpu_bone(slot->baseMatrix, slot->parent->baseMatrix, slot->rotation);\n"),
    ],
    # Bones: what a frame needs lies together, 128 instead of 320 bytes for each. rotation, translation and scale are 16 bytes from each other
    # (vfpu_bone), and Ch_Anim copies 16 bytes at rotation. The root bone in Chr has two more matrices and its old size; the memory for the others stays as
    # large as the original's, what only SG_ApplyRawClip needs is behind them.
    "include/ffx/types_chr.h": [
        ("struct ChrSlot {\n    const ChrSlot *parent;\n    s32 index;\n    u8 pad08[8];\n    float matrix10[4][4];\n    float matrix50[4][4];\n    u8 baseMatrix[0x30];\n"
         "    float pos[4];\n    void *replaceMatrix, *quatMatrix; /* replacement matrices */\n    u8 padD8[0x10];\n    float quatRatio;\n    u8 padEC[4];\n"
         "    float rotation[3], fFC;\n    float translation[3], f10C;\n    float scale[3], f11C;\n    ChrBoneRaw120 raw120;\n    u8 pad138[8];\n};\n",
         "#define CHR_SLOT \\\n    float rotation[3], pad0C; \\\n    float translation[3]; \\\n    s32 index; \\\n    float scale[3]; \\\n    float quatRatio; \\\n"
         "    const ChrSlot *parent; \\\n    void *replaceMatrix, *quatMatrix; /* replacement matrices */ \\\n    u8 pad3C[4]; \\\n    u8 baseMatrix[0x30]; \\\n    float pos[4];\n"
         "struct ChrSlot { CHR_SLOT };\n"
         "typedef struct ChrRootSlot {\n    CHR_SLOT\n    float matrix10[4][4];\n    float matrix50[4][4];\n    u8 pad100[0x40];\n} ChrRootSlot;\n"
         "#define CHR_RAW120(chr, bone) ((ChrBoneRaw120 *)&(chr)->slots[(chr)->hdr->boneCount])[(bone) - (chr)->slots]\n"),
        ("    ChrSlot rootBone;\n", "    union {\n        ChrRootSlot rootBone;\n        ChrSlot rootSlot;\n    };\n"),
        # turned: not 0 = normals is not what is in the model, a new number each time (src/gfx_vu1.c)
        # moves: the GE moves its vertices, positions and normals are not up to date (port_skin in port_figure.c); lent: until this picture something reads them;
        # clothPlace: Sg_ClothStep has its own type for this structure; form, sight: see port_sight there
        ("    s8 hidden;\n    u8 pad19[0x17];\n", "    s8 hidden;\n    s8 moves;\n    s8 form;\n    u8 sight;\n    s32 turned;\n    float clothPlace[3];\n    u32 lent;\n"),
    ],
    "src/game/chr/chr.c": [
        ("hdr->boneCount * sizeof(ChrSlot)", "hdr->boneCount * PORT_BONE"),
        # game/src/game/chr/port_memory.c: what they need on a PSP-1000
        ("void SG_InitBones(Chr *chr)\n{\n", "#include \"ffx/port_memory.h\"\n#ifdef FIGURE_CHECK\n#define PORT_BONE sizeof(ChrRootSlot)\n#else\n"
         "#define PORT_BONE (port_small_figures ? sizeof(ChrSlot) : sizeof(ChrRootSlot))\n#endif\ns32 port_motion_size(const Chr *chr);\nvoid port_motion_begin(Chr *chr, s32 size);\n"
         "s32 port_pool_size(s32 n);\nvoid port_pool_begin(void);\nChr *port_copy(Chr *chr);\nvoid port_copies_free(void);\n\nvoid SG_InitBones(Chr *chr)\n{\n    s32 size;\n"),
        ("    chr->channels = user_malloc(hdr->boneCount * 9 * sizeof(ChrFcurve),", "    size = port_motion_size(chr);\n    chr->channels = user_malloc(size,"),
        ("    bzero((u8 *)chr->channels, hdr->boneCount * 9 * sizeof(ChrFcurve));\n", "    bzero((u8 *)chr->channels, size);\n    port_motion_begin(chr, size);\n"),
        ("user_malloc(n * 0x1080,", "user_malloc(port_pool_size(n),"),
        ("    Sg_MemSetStr(g_ChrPool, g_ChrWorkLabel, -1);\n", "    port_pool_begin();\n    Sg_MemSetStr(g_ChrPool, g_ChrWorkLabel, -1);\n"),
        ("    pool[g_ChrPoolCount] = pool[0];\n", "    if (port_small_figures) {\n        return port_copy(pool);\n    }\n    pool[g_ChrPoolCount] = pool[0];\n"),
        ("        user_free(g_ChrPool, 6);\n", "        port_copies_free();\n        user_free(g_ChrPool, 6);\n"),
        ("    SG_InitBoneIdentity(&chr->rootBone);\n", "    SG_InitBoneIdentity(&chr->rootBone);\n    sceVu0UnitMatrix(chr->rootBone.matrix10);\n"),
        ("            b->parent = &chr->rootBone;", "            b->parent = &chr->rootSlot;"),
        ("if (s->parent != &chr->rootBone) {", "if (s->parent != &chr->rootSlot) {"),
        # game/src/game/chr/port_motion.c has no addresses in the curves' memory
        ("                Ch_MotionRemappingFcurve(c, d);\n", ""),
    ],
    # game/src/game/chr/port_motion.c calculates the curves
    "src/game/chr/ch_anim.c": [
        ("void SG_StepChannels(Chr *chr, int mode)\n{\n", "#if 0\nvoid SG_StepChannels(Chr *chr, int mode)\n{\n"),
        ("void Ch_MotionSetLoop(Chr *chr, int v)\n{\n", "#endif\n\nvoid Ch_MotionSetLoop(Chr *chr, int v)\n{\n"),
        ("void Ch_MotionApply(Chr *chr)\n{\n", "#if 0\nvoid Ch_MotionApply(Chr *chr)\n{\n"),
        ("void Ch_MotionSetupFcurve(Chr *chr, void *arg);\n", "#endif\n\nvoid Ch_MotionSetupFcurve(Chr *chr, void *arg);\nvoid Ch_MotionFrame(Chr *chr);\n"),
        ("void Ch_AnimCopy2(Chr *chr)\n{\n", "#if 0\nvoid Ch_AnimCopy2(Chr *chr)\n{\n"),
        ("int Ch_SysGetKeepSpeed(void)\n{\n", "#endif\n\nint Ch_SysGetKeepSpeed(void)\n{\n"),
        ("    Ch_MotionApply(chr);\n    Ch_MotionCalcHokan(chr, chr->hokanFrames);\n    Ch_AnimCopy2(chr);\n", "    Ch_MotionFrame(chr);\n"),
        ("int Ch_SetMotionSeq(Chr *chr, void *arg, s32 id, s32 x, s32 y)\n{\n    ChrVm *vm = &chr->vm;\n",
         "void *port_clip(void *motion);\n\nint Ch_SetMotionSeq(Chr *chr, void *arg, s32 id, s32 x, s32 y)\n{\n    ChrVm *vm = &chr->vm;\n\n    arg = port_clip(arg);\n"),
        # only what the developers' viewer plays from a PC's files needs the memory behind the bones
        ("void SG_ApplyRawClip(Chr *chr, s16 *arg1, s32 arg2, s32 arg3)\n{\n", "#include \"ffx/port_memory.h\"\n\nvoid SG_ApplyRawClip(Chr *chr, s16 *arg1, s32 arg2, s32 arg3)\n{\n"),
        ("    u8 unused[0x80];\n\n    if (arg1 == 0) {\n", "    u8 unused[0x80];\n\n    if (arg1 == 0 || port_small_figures) {\n"),
        ("bone->raw120", "CHR_RAW120(chr, bone)"),
        ("chr->slots[i].raw120", "CHR_RAW120(chr, &chr->slots[i])"),
        ("b[24].raw120", "CHR_RAW120(chr, &b[24])"),
        ("b[25].raw120", "CHR_RAW120(chr, &b[25])"),
        ("b2[26].raw120", "CHR_RAW120(chr, &b2[26])"),
        ("b[42].raw120", "CHR_RAW120(chr, &b[42])"),
        ("b[43].raw120", "CHR_RAW120(chr, &b[43])"),
        ("b2[44].raw120", "CHR_RAW120(chr, &b2[44])"),
    ],
    "src/game/chr/ch_seq.c": [
        ("    for (p = chr->activeChannels; p != 0; p = p->next) {\n        p->data = (s8 *)((uptr)p->data + d);\n        p->cursor = (s8 *)((uptr)p->cursor + d);\n    }\n",
         "    Ch_MotionMoveData(chr, d);\n"),
        ("void Ch_MoveMgrp(Chr *chr, sptr d)\n{\n    ChrFcurve *p;\n\n", "void Ch_MotionMoveData(Chr *chr, sptr distance);\ns32 port_clip_of(const Chr *chr);\n\nvoid Ch_MoveMgrp(Chr *chr, sptr d)\n{\n"),
        ("    if (chr->events != 0) {\n        chr->events = (ChrMotionEvent *)((u8 *)chr->events + d);\n", "    if (port_clip_of(chr)) {\n        return;\n    }\n"
         "    if (chr->events != 0) {\n        chr->events = (ChrMotionEvent *)((u8 *)chr->events + d);\n"),
        ("            SG_AddSequence(DISC_PTR(ChrVmRes, p->objs) + j, (sptr)p);\n        }\n", "            SG_AddSequence(DISC_PTR(ChrVmRes, p->objs) + j, (sptr)p);\n        }\n"
         "        port_motion_loaded((sptr)p);\n"),
        ("void SG_AddMotionGroup(sptr top, int kind, int id, int sub)\n{\n", "void port_motion_loaded(sptr file);\n\nvoid SG_AddMotionGroup(sptr top, int kind, int id, int sub)\n{\n"),
    ],
    "src/game/platform/vu0_math.c": [
        ("#include \"ffx/vu0_lib.h\"\n", "#include \"ffx/vu0_lib.h\"\n#include \"vfpu_skin.h\"\n"),
        ("static inline void libvu0_rotate(void *dst, const void *src, int axis, float angle)\n{\n",
         "static inline void libvu0_rotate(void *dst, const void *src, int axis, float angle)\n{\n    vfpu_rotate(dst, src, axis, angle);\n    return;\n"),
    ],
    "src/game/chr/ch_normals.c": [
        ("    Vec4 *end;\n    if (count != 0) {", "    vfpu_normalize(vectors, count);\n    return;\n\n    Vec4 *end;\n    if (count != 0) {"),
    ],
    "src/game/chr/ch_physics.c": [
        # the port's order of a bone's fields, see types_chr.h
        ("#define BONE(n) ((u8 *)CF(0x320, u8 *) + (n) * 0x140 + 0x90)\n", "#define BONE(n) (chr->slots[n].baseMatrix)\n"),
        ("&CF(0x1F0, float)", "chr->rootBone.matrix10"),
        ("&CF(0x230, float)", "chr->rootBone.matrix50"),
        # the points of a group on the vector unit
        ("                for (k = 0; k < grp->h0; k++) {\n                    verts[k] = work->src_verts[*idx++];\n",
         "                vfpu_cloth_start((Vec4 *)verts, grp->h0, grp->h1C, (Vec4 *)work->src_verts, idx, total, soft, &v100.x);\n                idx += grp->h0;\n#if 0\n"
         "                for (k = 0; k < grp->h0; k++) {\n                    verts[k] = work->src_verts[*idx++];\n"),
        ("                sp = grp->springs;\n", "#endif\n                sp = grp->springs;\n"),
        ("                for (k = grp->h0; k < grp->h1C - grp->h1E; k++) {\n",
         "                {\n                    static ClothShape shapes[128];\n                    int last = grp->h1C - grp->h1E, n = 0;\n\n"
         "                    for (c = 0; c < grp->b12; c++) {\n                        ClothShape *s = &shapes[n];\n\n"
         "                        col = &CF(0x1CC, ClothHdrB *)->cols[grp->p14[c]];\n                        cw = (ClothVec4 *)(CF(0x324, u8 *) + grp->p14[c] * 0x60);\n"
         "                        if ((u16)col->h8 > 2) {\n                            continue;\n                        }\n"
         "                        *(ClothVec4 *)s->center = cw[0];\n                        if (col->h8) {\n                            *(ClothVec4 *)s->axis = cw[1];\n"
         "                            s->axis[3] = col->fC;\n                        } else {\n                            s->axis[0] = s->axis[1] = s->axis[2] = s->axis[3] = 0.0f;\n                        }\n"
         "                        s->radius = col->f0;\n                        s->square = col->f4;\n                        s->plane = col->h8 == 1;\n                        n++;\n                    }\n"
         "                    if (has_plane) {\n                        *(ClothVec4 *)shapes[n].center = v170;\n                        *(ClothVec4 *)shapes[n].axis = v180;\n                        shapes[n].plane = 1;\n                    }\n"
         "                    if (last < grp->h0) {\n                        last = grp->h0;\n                    }\n"
         "                    vfpu_cloth_end((Vec4 *)verts + grp->h0, last - grp->h0, (Vec4 *)work->src_verts, idx, total, damp, shapes, n + has_plane);\n"
         "                    vfpu_cloth_end((Vec4 *)verts + last, grp->h1C - last, (Vec4 *)work->src_verts, idx + last - grp->h0, total, damp, shapes + n, has_plane);\n"
         "                }\n#if 0\n                for (k = grp->h0; k < grp->h1C - grp->h1E; k++) {\n"),
        ("                verts += total * 3;\n", "#endif\n                verts += total * 3;\n"),
        ("float sqrtf(float x);\n", "float sqrtf(float x);\n#include \"vfpu_skin.h\"\n"),
        ("Sg_ClothRodMaxPin((ClothSpring *)sp, n, (ClothVec4 *)verts);", "vfpu_rod_max_pin(sp, n, (float *)verts);"),
        ("Sg_ClothRodMax((ClothSpring *)sp, n, (ClothVec4 *)verts);", "vfpu_rod_max(sp, n, (float *)verts);"),
        ("Sg_ClothRodFixPin((ClothSpring *)sp, n, (ClothVec4 *)verts);", "vfpu_rod_fix_pin(sp, n, (float *)verts);"),
        ("Sg_ClothRodFix((ClothSpring *)sp, n, (ClothVec4 *)verts);", "vfpu_rod_fix(sp, n, (float *)verts);"),
    ],
    # the cameras of field and battle
    "src/game/battle/ms_camera.c": [
        ("MsSetScreen(i, 512.0f, 0.8f,", "MsSetScreen(i, 512.0f, 0.8f * WIDE_VIEW,"),
        ("        if (ms_camera_now->wCB0 != 0) {\n", "        freecam_view(ms_camera_matrix);\n        if (ms_camera_now->wCB0 != 0) {\n"),
        ("int MsScreenProcess(int idx)\n{\n", "void freecam_view(float *view); /* src/freecam.c */\n\nint MsScreenProcess(int idx)\n{\n"),
    ],
    "src/game/main/sg_camera.c": [("MsCameraGetScrDpt(), 0.8f,", "MsCameraGetScrDpt(), port_camera_width(),"),
                                   ("#include \"common.h\"\n", "#include \"common.h\"\n\nfloat port_camera_width(void);\n")],
    # the sphere grid's layers have one depth each, and its sparks (abm/ei_260A70.c, AbmapRunPart) another one than a room: tilted, the renderer would give
    # all of them that of the last room
    "src/game/abm/abmap_draw.c": [
        ("#include \"ffx/op_sif_ext.h\"\n", "#include \"ffx/op_sif_ext.h\"\n#include \"gfx_face.h\"\n\n/* game/src/game/abm/port_grid.c */\n"
         "int port_grid_far(void);\nint port_grid_shine(void);\nvoid port_grid_marks(void);\nvoid port_grid_nodes(void);\nvoid port_grid_halos(void);\n"
         "void port_grid_link(const int *colors, int all, int prim, const AbmLinkSample *s, int n);\nvoid port_grid_links_begin(void);\nvoid port_grid_links_end(void);\n"),
        ("\n    AbmapDrawGridCells();\n", "\n    gfx_depth_of(0x2100, 0);\n    gfx_far_textures(port_grid_far());\n    AbmapDrawGridCells();\n    gfx_far_textures(0);\n"),
        ("\n    AbmapDrawMap();\n", "\n    gfx_depth_of(0x3000, 0);\n    AbmapDrawMap();\n"),
        ("\n    AbmapDrawNodesEamap();\n", "\n    gfx_depth_of(0x4000, 0);\n    port_grid_nodes();\n"),
        ("\n    AbmapDrawBoard();\n", "\n    gfx_depth_of(0x4100, 0);\n    AbmapDrawBoard();\n"),
        ("\n    AbmapDrawLinks();\n", "\n    gfx_depth_of(0x3001, 0);\n    port_grid_links_begin();\n    AbmapDrawLinks();\n"),
        ("AbmapDrawLinkStrip(&w->lit, ent->samples, ent->sampleCount);\n                    w->lit.primitive = GS_PRIM_LINE;",
         "port_grid_link(w->lit.colors, 7, w->lit.primitive, ent->samples, ent->sampleCount);\n"
         "                    w->lit.primitive = GS_PRIM_LINE;"),
        ("AbmapDrawLinkStrip(&w->lit, ent->samples, ent->sampleCount);\n                }",
         "port_grid_link(w->lit.colors, 7, w->lit.primitive, ent->samples, ent->sampleCount);\n                }"),
        ("AbmapDrawLink(&w->plain, ent->samples, ent->sampleCount);",
         "port_grid_link(w->plain.colors, 5, w->plain.primitive, ent->samples, ent->sampleCount);"),
        ("    abmap_free_draw_work();\n}\n#undef BLEND_LINK_COLOR",
         "    port_grid_links_end();\n    abmap_free_draw_work();\n}\n#undef BLEND_LINK_COLOR"),
        ("abmap_send_gs_reg(SCE_GS_SET_ALPHA(0, 2, 2, 1, 0x80), GS_REG_ALPHA_1);",
         "abmap_send_gs_reg(0x68 | (s64)port_grid_shine() << 32, GS_REG_ALPHA_1);"),
        ("\n    AbmapDrawNodeHalos();\n", "\n    port_grid_halos();\n"),
        ("\n    AbmapDrawGridMarks();\n", "\n    gfx_depth_of(0x2000, 0);\n    port_grid_marks();\n"),
        ("\n    abmap_draw_cursor_ring();\n", "\n    gfx_depth_of(0x3200, 0);\n    abmap_draw_cursor_ring();\n"),
        ("\n    abmap_draw_chr_rings_and_labels();\n", "\n    gfx_depth_of(0x7000, 0);\n    abmap_draw_chr_rings_and_labels();\n"),
        ("    AbmapDrawPanels();\n}", "    AbmapDrawPanels();\n    gfx_depth_of(29184, 65536);\n}"),
    ],
    # the sphere grid has a camera of its own: board, nodes, links, rings and sparks; its windows and names are 2D and stay
    "src/game/abm/abmap_main.c": [("sceVu0ViewScreenMatrix(lpamng->screenMatrix, 512.0f, 1.0f,", "sceVu0ViewScreenMatrix(lpamng->screenMatrix, 512.0f, WIDE_VIEW,"),
                                 ("sceVu0ViewScreenMatrix(lpamng->clipMatrix, 512.0f, 1.0f,", "sceVu0ViewScreenMatrix(lpamng->clipMatrix, 512.0f, WIDE_VIEW,"),
                                 # where the camera stops at the board's edges, and the character's window changes its side
                                 ("v1.x = 256.0f;\n    v1.y = 208.0f;\n    v1.z = 0.0f;", "v1.x = 256.0f / WIDE_VIEW;\n    v1.y = 208.0f;\n    v1.z = 0.0f;"),
                                 ("v1.x = 256.0f;\n    v1.y = 208.0f;\n    v1.z = 96.0f;", "v1.x = 256.0f / WIDE_VIEW;\n    v1.y = 208.0f;\n    v1.z = 96.0f;"),
                                 ("#include \"ffx/menu_sound.h\"\n", "#include \"ffx/menu_sound.h\"\n#include \"gfx_face.h\"\n"),
                                 ("        EE_PROTO(int (*)(void), op_loop_end_ffx)();\n", "        EE_PROTO(int (*)(void), op_loop_end_ffx)();\n        gfx_depth_of(0, 0);\n")],
    # rooms with a picture as background: whole width, moved up and down after the player (game/src/game/port_view.c)
    "src/game/rc/bg/rcbgScene.c": [
        ("void rcbgSceneInit(RcbgScene *o) {\n",
         "void view2d_reset(void);\nvoid port_pictures_reset(void);\nvoid view2d_frame(void);\nvoid view2d_camera(RcbgScene *scene, float *screen, float *view);\n\n"
         "void rcbgSceneInit(RcbgScene *o) {\n    view2d_reset();\n    port_pictures_reset();\n"),
        ("void rcbgSceneProc(RcbgScene *p) {\n    RcbgObject *o;\n    int i;\n", "void rcbgSceneProc(RcbgScene *p) {\n    RcbgObject *o;\n    int i;\n\n    view2d_frame();"),
        ("    if (p->fB0 != 0.0f) {\n        chr = Sg_GetPlayer();", "    view2d_camera(pool, 0, 0);\n    if (p->fB0 != 0.0f) {\n        chr = Sg_GetPlayer();"),
        ("        fov += 256.0f;\n", "        view2d_camera(pool, m0, m1);\n        fov += 256.0f;\n"),
    ],
    "src/game/rc/bg/rcbgDebug.c": [
        # the library calculates it with doubles, twice for each layer of a background
        ("u64 __fixunssfdi(float x);\n", "u64 __fixunssfdi(float x);\n\nstatic inline u64 port_fixunssfdi(float x)\n{\n"
         "    return x >= 0.0f && x < 2147483648.0f ? (u64)(u32)(int)x : __fixunssfdi(x);\n}\n#define __fixunssfdi port_fixunssfdi\n"),
        ("iv[1] += 0x7FF8;", "iv[1] = view2d_line(iv[1]) + 0x7FF8;"),
        # a picture that is not of a room: in its right proportions
        ("q = rcbgLayerPackQuad(q, rect, &v->f14,", "q = view2d_pack(q, pool, v, rect,"),
        ("R2Qw *rcbgLayerPackQuad(R2Qw *q, float *rect, float *zp, float ang, float sx, float sy);",
         "int view2d_line(int y);\nR2Qw *view2d_pack(R2Qw *q, RcbgScene *scene, RcbgLayer *layer, float *rect, float ang, float sx, float sy);\n"
         "R2Qw *rcbgLayerPackQuad(R2Qw *q, float *rect, float *zp, float ang, float sx, float sy);"),
    ],
    # the measurement: what is left of a frame
    "src/game/tk/tk_syncv.c": [
        # the controller is read here for the whole frame, not at each vertical blank (game/src/game/port_pad.c)
        ("void TkSyncVCallback(void) {", "void pad_poll(void);\nint pad_feed(int wanted, int blanks);\n\nvoid TkSyncVCallback(void) {"),
        ("    TkSignalSyncVSemaIfWaiting();\n    TkUpdateScanControler();", "    pad_poll();\n    TkSignalSyncVSemaIfWaiting();"),
        ("    g_TkLastSyncVCounter = s0;", "    g_TkLastSyncVCounter = pad_feed(a, s0);"),
        ("s32 TkSyncV(s32 a)\n{\n    s32 s1 = 1;", "void gfx_idle(int waits);\nvoid pace_draw(void);\n\ns32 TkSyncV(s32 a)\n{\n    s32 s1 = 1;"),
        ("    s0 = g_TkSyncVCounter;\n\n    while (s0 < s1) {", "    s0 = g_TkSyncVCounter;\n    pace_draw();\n    gfx_idle(1);\n\n    while (s0 < s1) {"),
        ("    s1 = s0;\n    do {", "    s1 = s0;\n    gfx_idle(2);\n    do {"),
        ("    } while (s1 == s0);\n    s0--;", "    } while (s1 == s0);\n    gfx_idle(0);\n    s0--;"),
    ],
    # the picture is complete before the main loop waits
    "src/game/main/sg_main.c": [
        ("    Cache_SweepBG(1);\n    Ch_MemMove();\n", "    lazy_step();\n    port_store_step();\n    Cache_SweepBG(1);\n    Ch_MemMove();\n"),
        ("    g_SgVCount2++;\n    TkScanControler();", "    g_SgVCount2++;"),
        ("#include \"ffx/gs_psm.h\"\n", "#include \"ffx/gs_psm.h\"\n#include \"ffx/port_keys.h\"\nvoid port_store_step(void);\nvoid lazy_step(void);\n"),
        ("    v[0] = 10.0f;\n    Sg_ControlMain();\n", "    v[0] = 10.0f;\n    port_step();\n    Sg_ControlMain();\n"),
        ("                TODrawMessageWindow();\n            }\n", "                TODrawMessageWindow();\n            }\n            port_skip_draw();\n"),
        ("        g_SgMenuResult = TOMenuOpen(g_SgMenuPendingId);\n", "        g_SgMenuResult = TOMenuOpen(g_SgMenuPendingId);\n        port_sphere_menu_closed();\n"),
        ("int Sg_MenuSetReserve(s32 a)\n{\n", "void port_menu(int menu);\nint port_menu_waits(void);\n\nint Sg_MenuSetReserve(s32 a)\n{\n    port_menu(a);\n"),
        ("    if (g_SgMenuPendingId != -1) {\n        s32 count", "    if (g_SgMenuPendingId != -1 && !port_menu_waits()) {\n        s32 count"),
        ("        for (i = 0; i < Sg_GetCurExecFrames(); i++) {\n            Sg_ControlPlayer();\n",
         "        for (i = 0; i < Sg_GetCurExecFrames(); i++) {\n            if (i == 1) {\n                port_pad_seen();\n            }\n            Sg_ControlPlayer();\n"),
        ("        Sg_DrawFilter();\n        sg_AccSetCurrent();\n", "        if (g_SgDispMode == 0) {\n            gfx_scene();\n        }\n        Sg_DrawFilter();\n        sg_AccSetCurrent();\n"),
        ("                    yiSetCameraMatrix(m1);\n", "                    if (freecam_on) {\n                        freecam_view(m1);\n                    }\n                    if (i == g_SgMainScreenIndex) {\n                        port_view(m1);\n                    }\n                    yiSetCameraMatrix(m1);\n"),
        ("    TkSyncV(2);\n    g_SgFrameCount++;", "    gfx_ready();\n    pace_sync();\n    pace_files();\n    g_SgFrameCount++;"),
        ("extern s16 g_SgScreenSizeTable[];\n", "extern s16 g_SgScreenSizeTable[];\nextern int pace_on;\nextern volatile int freecam_on;\nvoid freecam_view(float *view);\nvoid port_view(const float *view); /* port_figure.c */\nvoid gfx_scene(void);\nvoid gfx_ready(void);\nvoid pace_sync(void);\nvoid pace_files(void);\nvoid prof_flush(int part);\n"),
        # with Auto Frameskip each step is one of the game's, however long it took
        ("    if (Sg_GetCurExecFrames() != 1) {\n        g_SgFrameStepFixed = 0x100;", "    if (Sg_GetCurExecFrames() != 1 || pace_on) {\n        g_SgFrameStepFixed = 0x100;"),
        # the game's own meter feeds the port's profiler (src/profile.h), with some more places
        # its first number, the load of a step, decides over what the game leaves out: in lines of the PS2's display, 64 us
        ("    g_SgCounters.counters[0] += T0_COUNT;\n    g_SgCountersSnapshot", "    g_SgCounters.counters[0] = (host_time_us() - g_LoadStart) >> 6;\n    g_SgCountersSnapshot"),
        ("void Counters_Snapshot(void)\n{\n", "u32 host_time_us(void);\nstatic u32 g_LoadStart;\n\nvoid Counters_Snapshot(void)\n{\n"),
        ("    memset(&g_SgCounters, 0, sizeof(g_SgCounters));\n    T0_COUNT = 0;", "    memset(&g_SgCounters, 0, sizeof(g_SgCounters));\n    T0_COUNT = 0;\n    g_LoadStart = host_time_us();"),
        ("    u32 t = T0_COUNT;\n\n    g_SgCounters.counters[0] += t;\n    if (i != -1) {", "    u32 t = T0_COUNT;\n\n    prof_flush(i);\n    g_SgCounters.counters[0] += t;\n    if (i != -1) {"),
        ("            MsBattleProcess();\n            TkCtrl();\n            TOControlMessageWindow();\n",
         "            MsBattleProcess();\n            prof_flush(16);\n            TkCtrl();\n            prof_flush(17);\n            TOControlMessageWindow();\n            prof_flush(18);\n"),
        ("            MsCameraProcess();\n            if (g_SgDispMode == 0) {\n                Yn_FieldProc();", "            MsCameraProcess();\n            prof_flush(21);\n            if (g_SgDispMode == 0) {\n                Yn_FieldProc();"),
        ("                Ch_CalcMain();\n", "                Ch_CalcMain();\n                prof_flush(19);\n"),
        ("            Ch_CalcMiddle_Batch();\n", "            Ch_CalcMiddle_Batch();\n            prof_flush(20);\n"),
    ],
    # A PAL disc at 30 pictures a second is the game's 60 Hz mode (launcher.c sets g_FFXVideoMode). The menus take theirs from the language.
    "src/game/menu/to/meswin_main.c": [
        ("    TODVDFileRead(lang, TO_FILE_BATTLE_SEQ, g_TOSeqBattleData);\n#else\n",
         "    TODVDFileRead(lang, TO_FILE_BATTLE_SEQ, g_TOSeqBattleData);\n#ifdef FFX_TARGET_JP_INTL\n"
         "    if (port_english) { /* the files of TOSwapInternationalEnvExec, over the Japanese ones */\n"
         "        TODVDFileRead(TO_GROUP_ENGLISH, TO_FILE_MENU, g_TOMenuTexAdrs);\n        TODVDFileRead(TO_GROUP_ENGLISH, TO_FILE_BATTLE, g_TOBtlMenuTexAdrs);\n"
         "        TODVDFileRead(TO_GROUP_ENGLISH, TO_FILE_STRINGS, g_TOStrTexAdrs);\n        TODVDFileRead(TO_GROUP_ENGLISH, TO_FILE_ICONS, g_TOIconTexAdrs);\n"
         "        TODVDFileRead(TO_GROUP_ENGLISH, TO_FILE_PALETTES, g_TOClutPackAdrs);\n        TODVDFileRead(TO_GROUP_ENGLISH, TO_FILE_BATTLE_SEQ, g_TOSeqBattleData);\n    }\n#endif\n#else\n"),
        ("#elif defined(FFX_TARGET_JP_INTL) || defined(FFX_MSG_US)\n    TODVDFileRead(lang, TO_FILE_MACROS, g_TOChangeMacroBuf);\n    g_TOChangeMacroTablePtr = g_TOChangeMacroBuf;\n    TODVDFileRead(lang, TO_FILE_AL_BHED, TOGetFFXToAlbhedTblAdrs());\n    TODVDFileRead(lang, TO_FILE_SJIS, g_TOSjisConvTable);\n",
         "#elif defined(FFX_TARGET_JP_INTL) || defined(FFX_MSG_US)\n#define TEXT_GROUP (FFXGetLang() == 0 && port_english ? TO_GROUP_ENGLISH : TO_GROUP_DEFAULT)\n"
         "    TODVDFileRead(TO_GROUP_DEFAULT, TO_FILE_SJIS, g_TOSjisConvTable);\n    port_letters_keep();\n"
         "    TODVDFileRead(TEXT_GROUP, TO_FILE_MACROS, g_TOChangeMacroBuf);\n    g_TOChangeMacroTablePtr = g_TOChangeMacroBuf;\n"
         "    TODVDFileRead(TEXT_GROUP, TO_FILE_AL_BHED, TOGetFFXToAlbhedTblAdrs());\n"
         "    TODVDFileRead(TEXT_GROUP, TO_FILE_SJIS, g_TOSjisConvTable);\n"),
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("    return g_TOVideoMode;", "    return g_TOVideoMode && FFXGetVideoMode();"),
    ],
    # the small form of the sound module reads each shout when it is called (src/snd.h)
    "src/game/tk/tklib.c": [
        ("void TkInitScene_SendShoutStream(void)\n{", "int snd_shouts(u32 sector, u32 size);\n\nvoid TkInitScene_SendShoutStream(void)\n{"),
        ("    size = TkCdSize(0x18, 5);\n", "    size = TkCdSize(0x18, 5);\n    if (snd_shouts(GetCD()->f04(5), size)) {\n        return;\n    }\n"),
    ],
    "src/game/tk/tk_pad.c": [
        ("extern u16 g_PadRepeatMasks[4];", "extern u16 g_PadRepeatMasks[4];\nextern int pad_step;"),
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("    if (p->enabled == 0) {\n        Pad_ResetWork(cur);\n", "    if (port == 0 && slot == 0) {\n        port_sphere_pad(cur);\n        port_skip_pad(cur);\n    }\n    if (p->enabled == 0) {\n        Pad_ResetWork(cur);\n"),
        ("if (--cnt <= 0) {", "if ((cnt -= pad_step) <= 0) {"),
    ],
    # the stick repeats in real time, too: 14 and 5 vertical blanks
    "src/game/menu/to/to_menu.c": [
        ("void TOMenuGetPadStatus(void)\n{\n", "extern int pad_step;\n\nvoid TOMenuGetPadStatus(void)\n{\n"),
        ("toPad.repeatTimer[button]++;", "toPad.repeatTimer[button] += pad_step;"),
        ("if (toPad.repeatTimer[button] == MENU_REPEAT_DELAY) {", "if (toPad.repeatTimer[button] >= MENU_REPEAT_DELAY) {"),
    ],
    "src/game/menu/to/mes.c": [
        ("void TOGetPadStatus(void)\n{\n", "extern int pad_step;\n\nvoid TOGetPadStatus(void)\n{\n"),
        ("            toPad.repeatTimer[i]++;", "            toPad.repeatTimer[i] += (pad_step + 1) / 2;"),
        ("if (toPad.repeatTimer[i] == 7) {", "if (toPad.repeatTimer[i] >= 7) {"),
        # the lines of the title are painted in its picture (port_pictures.c)
        ("TOMakePktShapeCursor(TO_CURSOR_HAND, item->box.x0, item->box.y0 - 0x14);",
         "TOMakePktShapeCursor(TO_CURSOR_HAND, port_picture_x(item->box.x0), item->box.y0 - 0x14);"),
        ("void TODrawSelectCursor(int id)\n{", "int port_picture_x(int x);\n\nvoid TODrawSelectCursor(int id)\n{"),
    ],
    # Lulu's overdrive: the nub instead of the right stick, or cross, each press as one turn
    "src/game/menu/to/to_btl_hud.c": [
        ("stickX = TkGetControlerAnalogHist(0, 0, OP_PAD_RIGHT_X,", "stickX = TkGetControlerAnalogHist(0, 0, 2,"),
        ("stickY = TkGetControlerAnalogHist(0, 0, OP_PAD_RIGHT_Y,", "stickY = TkGetControlerAnalogHist(0, 0, 3,"),
        ("        if (g_TOBtlLuluLimitWin.seqCount >= FURY_CYCLE) {\n",
         "        if (TkGetControlerTrigHist(0, 0, 0) & (TkGetSavedLang() != 0 ? OP_PAD_CIRCLE : OP_PAD_CROSS)) { /* Pad_ReadCurrDevice swaps them */\n"
         "            memcpy(g_TOBtlLuluLimitWin.seq, clockwise.d, 5);\n            g_TOBtlLuluLimitWin.seqCount = 5;\n        }\n"
         "        if (g_TOBtlLuluLimitWin.seqCount >= FURY_CYCLE) {\n"),
    ],
    # the picture behind the menus stays in the PSP's video memory
    "src/game/menu/tk/tkmenuctrl.c": [
        ('    for (i = 0; i < SCREEN_BLOCKS; i++) {\n        MenuMain_StoreVramBlock(backup, vramWord, BLOCK_BYTES);\n        backup += BLOCK_BYTES;\n', '    for (i = 0; i < SCREEN_BLOCKS; i++) {\n        MenuMain_StoreVramBlock(port_menu_block(i), vramWord, BLOCK_BYTES);\n'),
        ('    for (i = 0; i < SCREEN_BLOCKS; i++) {\n        MenuMain_LoadVramBlock(src, dst, BLOCK_BYTES);\n        src += BLOCK_BYTES;\n', '    for (i = 0; i < SCREEN_BLOCKS; i++) {\n        MenuMain_LoadVramBlock(port_menu_block(i), dst, BLOCK_BYTES);\n'),
        ('    for (i = 0; i < PAUSE_BLOCKS; i++) {\n        MenuMain_StoreVramBlock(backup, vramWord, BLOCK_BYTES);\n        backup += BLOCK_BYTES;\n', '    for (i = 0; i < PAUSE_BLOCKS; i++) {\n        MenuMain_StoreVramBlock(port_menu_block(3 + i), vramWord, BLOCK_BYTES);\n'),
        ('    for (i = 0; i < PAUSE_BLOCKS; i++) {\n        MenuMain_LoadVramBlock(src, dst, BLOCK_BYTES);\n        src += BLOCK_BYTES;\n', '    for (i = 0; i < PAUSE_BLOCKS; i++) {\n        MenuMain_LoadVramBlock(port_menu_block(3 + i), dst, BLOCK_BYTES);\n'),
        ("    u8 *backup = (u8 *)TK_VRAM_BACKUP_ADDR;\n", ""),
        ("    u8 *src = (u8 *)TK_VRAM_BACKUP_ADDR;\n", ""),
        ("    TkMn2InitWork();\n    memset((void *)TK_VRAM_BACKUP_ADDR, 0, TK_WORK_SIZE);\n", "    TkMn2InitWork();\n    port_menu_open();\n"),
        ("    Sg_SetTkAntiEnable(1);\n    if (g_TkMenuMainSaTask != 0) {\n        g_TkMenuMainSaTask->leave.fn();\n    }\n    g_TkMenuMainSaTask = 0;\n}\n\nvoid AtelInitTotal",
         "    Sg_SetTkAntiEnable(1);\n    if (g_TkMenuMainSaTask != 0) {\n        g_TkMenuMainSaTask->leave.fn();\n    }\n    g_TkMenuMainSaTask = 0;\n    port_menu_close();\n}\n\nvoid AtelInitTotal"),
        ("u32 MenuMain_BusyMask(void) {\n", "extern int port_figures_waiting; /* port_store.c */\n\nu32 MenuMain_BusyMask(void) {\n"),
        ("        if (AtelIsCallbackQue() != 1) {\n            mask = 0;\n", "        if (AtelIsCallbackQue() != 1 || port_figures_waiting) {\n            mask = 0;\n"),
        ("void TkMenuStart(int request)\n{", "void port_menu_open(void);\nvoid port_menu_close(void);\n\nvoid TkMenuStart(int request)\n{"),
        ("    TkMenuDrawRect(0, 0, MENU_SCREEN_W, MENU_SCREEN_H, color0, color1);\n", "    port_menu_back(color0, color1);\n"),
        ("void TkMenuDrawAll(void)\n{", "void port_menu_back(u32 left, u32 right);\n\nvoid TkMenuDrawAll(void)\n{"),
        ("void TkMenuMainLoop(int mode)\n{", "void pace_files(void);\n\nvoid TkMenuMainLoop(int mode)\n{"),
        ("        AtelExecMenuCtrl();\n        TkMenuUpdateAll();\n", "        AtelExecMenuCtrl();\n        pace_files();\n        TkMenuUpdateAll();\n"),
        ("    SgDispEnv *disp = Sg_GetDBuffDC(&g_TkMenuMainDBuffIndex)->disp;\n    int src;\n    u8 *dst = (u8 *)TK_FRAME_BACKUP_ADDR;\n"
         "    int i;\n\n    g_TkMenuMainDBuffIndex &= 1;\n    disp += g_TkMenuMainDBuffIndex;\n"
         "    /* DISPFB stores the base in pages of 2048 words. */\n    src = disp->dispfb.words[0] & 0x1FF;\n    src <<= 11;\n"
         "    for (i = 0; i < SCREEN_BLOCKS; i++) {\n        MenuMain_StoreFrameBlock(dst, src, FRAME_BLOCK_BYTES);\n"
         "        dst += FRAME_BLOCK_BYTES;\n        src += BLOCK_WORDS;\n    }\n",
         "    extern void gfx_keep_screen(void);\n\n    Sg_GetDBuffDC(&g_TkMenuMainDBuffIndex);\n    g_TkMenuMainDBuffIndex &= 1;\n"
         "    gfx_keep_screen();\n"),
        ("    int i;\n    u8 *src = (u8 *)TK_FRAME_BACKUP_ADDR;\n    int stripY = pos;\n    int size = FRAME_BLOCK_BYTES;\n\n"
         "    TkMenuDrawKick();",
         "    extern void gfx_draw_kept(int alpha, int gray);\n\n    TkMenuDrawKick();"),
        ("    for (i = 0; i < SCREEN_BLOCKS; i++) {\n"
         "        sceGsSetDefLoadImage(&g_TkMenuLoadImage, PAUSE_VRAM_WORD / 64, MENU_SCREEN_W / 64, SCE_GS_PSMCT24,\n"
         "                             0, 0, MENU_SCREEN_W, size / (3 * MENU_SCREEN_W));\n        FlushCache(0);\n"
         "        sceGsSyncPath(0, 0);\n        sceGsExecLoadImage(&g_TkMenuLoadImage, src);\n        sceGsSyncPath(0, 0);\n"
         "        src += FRAME_BLOCK_BYTES;\n        TkMn2DrawScreenStrip(pos, stripY, alpha, gray);\n"
         "        stripY += BLOCK_LINES * 16; /* GS coordinates count sixteenths of a pixel. */\n        TkMn2DrawKickSyncPacket();\n    }\n",
         "    gfx_draw_kept(alpha, gray);\n"),
    ],
    # 0x800000 is a place in memory here, elsewhere a flag
    "src/game/menu/to/to_world_map.c": [],
    "src/game/menu/to/to_menu_data.c": [],
    # x / 0 has the largest exponent on the PS2 only
    "src/game/battle/ms_vector.c": [
        ("        if (exp == FLOAT_EXPONENT_MASK) {\n            if (v[2] >= 0.0) {",
         "        if (v[0] == 0.0f) {\n            if (v[2] >= 0.0) {"),
        ("        if (exp == FLOAT_EXPONENT_MASK) {\n            if (v[1] >= 0.0) {",
         "        if (len[1] == 0.0f) {\n            if (v[1] >= 0.0) {"),
        # without double where float has the same result: all of these floats compared
        ("float MsRotTransPers(s32 *dst, float *matrix, float *point, int unusedMode)\n{",
         "static s32 sixteenths(float v)\n{\n    return v > -134217728.0f && v < 134217728.0f ? (s32)(v * 16.0f) : (s32)(v * 16.0);\n}\n\n"
         "float MsRotTransPers(s32 *dst, float *matrix, float *point, int unusedMode)\n{"),
        ("    dst[0] = (s32)(out[0] * 16.0);\n    dst[1] = (s32)(out[1] * 16.0);\n", "    dst[0] = sixteenths(out[0]);\n    dst[1] = sixteenths(out[1]);\n"),
    ],
    # the ripple over the whole picture: its first column reads alpha and ph before they are set; as in the other columns (docs/re/UNDERWATER_SCREEN_PS2.md)
    "src/game/yi/yiRipple.c": [
        ("    float ph2;\n    float step;\n    float alpha;\n", "    float ph2;\n    float step;\n    float alpha = 1.0f;\n"),
        ("        if (i == 0) {\n            for (j = 0; j < 9; j++) {\n",
         "        if (i == 0) {\n            ph = fmodf(s->fC0DEC, 6.2831855f);\n            for (j = 0; j < 9; j++) {\n"
         "                if ((s->wC0DE0 & 3) == 1) {\n                    alpha = ((float)j * 52.0f + off) * 0.0078125f;\n"
         "                    alpha = alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha;\n                }\n"),
    ],
    # the renderer reads the map's palettes again only where something was written (mem_map_colors in src/gfx_mem.c)
    "src/game/yi/yiClut.c": [
        ("void yiClutAlloc_init(int mode)\n{\n", "extern u8 gfx_map_colors[YI_PALETTE_COUNT];\n\nvoid yiClutAlloc_init(int mode)\n{\n"),
        ("    p[3] = (count * 0x46) | 0x51000000;\n", "    p[3] = (count * 0x46) | 0x51000000;\n    memset(gfx_map_colors, 1, sizeof gfx_map_colors);\n"),
        ("            sceGsExecStoreImage(&tag, o->source[i].colors);\n", "            sceGsExecStoreImage(&tag, o->source[i].colors);\n            gfx_map_colors[i] = 1;\n"),
        ("    R2Quad *d = (R2Quad *)o->source[idx].colors;\n    int i;\n\n", "    R2Quad *d = (R2Quad *)o->source[idx].colors;\n    int i;\n\n    gfx_map_colors[idx] = 1;\n"),
        ("    R2Quad *d = &((R2Quad *)o->source[idx].colors)[(sub / 2) * 8 + (sub % 2) * 2];\n\n",
         "    R2Quad *d = &((R2Quad *)o->source[idx].colors)[(sub / 2) * 8 + (sub % 2) * 2];\n\n    gfx_map_colors[idx] = 1;\n"),
    ],
    "src/game/yi/yiPalette.c": [
        ("void yiColor_TransformMulAdd(u32 *dst, u32 *src, const float *mul, const float *add, int n);\n",
         "void yiColor_TransformMulAdd(u32 *dst, u32 *src, const float *mul, const float *add, int n);\nextern u8 gfx_map_colors[YI_PALETTE_COUNT];\n"),
        ("        yiColor_TransformMulAdd((u32 *)row, (u32 *)row, mul, add, YI_PALETTE_COLORS);\n",
         "        yiColor_TransformMulAdd((u32 *)row, (u32 *)row, mul, add, YI_PALETTE_COLORS);\n        gfx_map_colors[i] = 1;\n"),
        ("        yiColor_TransformMulAdd(p->source[i].colors, p->source[i].colors, mul, add, YI_PALETTE_COLORS);\n",
         "        yiColor_TransformMulAdd(p->source[i].colors, p->source[i].colors, mul, add, YI_PALETTE_COLORS);\n        gfx_map_colors[i] = 1;\n"),
    ],
    # no transfer back from the GS
    "src/game/yi/yiArc.c": [
        # the length that the packet had on the disc stays (gfx_map_pack makes it shorter): yiOmd.c makes room for its vertices with it
        ("    o->qwc = s->qwc;\n", "    o->qwc = s->qwc;\n    *(u32 *)o->pad_5C = s->qwc;\n"),
        ("    yiExecStoreImage(&sp, ctx->textureData);", "    sceGsExecStoreImage(&sp, ctx->textureData);"),
    ],
    # the effects' renderers (overlays/p1_md_vu0.h) share this block with the program's lighting functions and have the original places in it
    "src/game/op/op_md_scratch.h": [
        ("#if defined(_R5900) || defined(__R5900__)\n#define MODEL_EE_LAYOUT 1\n", "#if __SIZEOF_POINTER__ == 4\n#define MODEL_EE_LAYOUT 1\n"),
    ],
    # with little memory the two files of a battle's map are read one after the other (game/src/game/yi/port_map.c)
    "src/game/battle/ms_load.c": [
        ("void yiBattleMapReadNB(int, int);\n", "void yiBattleMapReadNB(int, int);\nvoid port_map_read_both(int, int);\nint port_map_read_second(void);\n"),
        # the place's figures have gone: with little memory the monsters' commands come only now, not while its map and the breaking picture are there
        ("        AtelEventRemoveForBattle(btl.battleMapNo);\n", "        AtelEventRemoveForBattle(btl.battleMapNo);\n        port_monster_commands(1);\n"),
        ("void MsActionInit(void);\n", "void MsActionInit(void);\nvoid port_monster_commands(int on);\n"),
        ("                    yiBattleMapReadNB(fld, 0);\n", "                    port_map_read_both(1, fld);\n"),
        ("                    yiFieldMapReadNB(fld, 0);\n", "                    port_map_read_both(0, fld);\n"),
        ("            if ((yiGetRenderStatus() & 0x40) != 0) {\n", "            if ((yiGetRenderStatus() & 0x40) != 0 || port_map_read_second()) {\n"),
    ],
    # the map's packets get a short form while the room loads: game/src/game/yi/port_map.c
    # the renderer converts the map's packets where they lie (vu1_static_batch): the pieces of ground that battle effects cut out come from the new form
    "src/game/yi/yiOmd.c": [
        ("        total_qwc += *(u32 *)(node + 0x48);\n", "        total_qwc += *(u32 *)(node + 0x5C);\n"),
        ("        total += *(u32 *)(t + 0x48);\n", "        total += *(u32 *)(t + 0x5C);\n"),
        ("s32 yiExecVIFpacket(YiVifCtx *ctx, u32 *packet, u32 len)\n{\n",
         "int vu1_batch_vertices(const u32 *d, int at, u32 (*to)[4], int *words);\n\ns32 yiExecVIFpacket(YiVifCtx *ctx, u32 *packet, u32 len)\n{\n"),
        ("        cmd &= 0x7F;\n        if ((cmd & 0x60) == 0x60) {\n",
         "        if (cmd == 0x77 || (cmd >= 0x79 && cmd <= 0x7F) || cmd == 0x5D) { /* as many triangles as the game takes; the next call goes on here (w4008 = the vertices so far) */\n"
         "            YiVuQ *v = &ctx->vu[ctx->tops];\n            int words, n = vu1_batch_vertices(p - 1, ctx->w4008, (u32 (*)[4])(v + 10), &words);\n\n"
         "            v[0].w[0] = n / 3;\n            if (ctx->w4008 != 0) {\n                v[2].w[0] = 0; /* the texture came with the first ones */\n            }\n"
         "            ctx->w4008 += n;\n            ctx->top = ctx->tops;\n            if (words == 0) {\n                return p - 1 - packet;\n            }\n"
         "            ctx->w4008 = 0;\n            ctx->stat.f.dbf ^= 1;\n            ctx->tops = ctx->base + (ctx->stat.f.dbf ? ctx->offset : 0);\n"
         "            return p - 1 + words - packet;\n        }\n"
         "        cmd &= 0x7F;\n        if ((cmd & 0x60) == 0x60) {\n"),
    ],
    # an effect script has the upper half of a PS2 address
    # models of effects: transform and faces on the vector unit, straight to the renderer (port_model.c)
    "src/game/op/op_md_c.h": [
        ("#include \"ffx/model_draw.h\"\n", "#include \"ffx/model_draw.h\"\n#include \"gfx_face.h\"\n"),
        ("    OpChain10 *last = bucket->last;\n", "    OpChain10 *last = bucket->last;\n\n    gfx_bucket_used(bucket);\n"),
        ("static inline const u8 *opMdDrawDirect(const void *prim, s32 count, void *spr, const void *vtx, const void *rows, int form)\n{\n",
         "const u8 *port_model_draw(const void *prim, s32 count, void *spr, const void *vtx, const void *rows, int form, int clipped);\n"
         "const u8 *port_model_sort(const void *prim, s32 count, void *spr, const void *vtx, const void *rows, int form);\n"
         "const u8 *port_model_one8(const void *prim, s32 count, void *spr, const void *vtx, const void *rows, int form);\n"
         "void port_model_transform(const OmdH *omd, OpMdDrawReq *req, ModelRenderScratch *scratch, int packed, const Vu0Vec *fog);\n"
         "void port_model_clip_vertex(const void *point, int packed, void *screen, void *raw, void *clip);\n\n"
         "static inline const u8 *opMdDrawDirect(const void *prim, s32 count, void *spr, const void *vtx, const void *rows, int form)\n{\n"),
        ("opMdDrawDirect(prim, count, spr, vtx, rows, form))\n", "port_model_draw(prim, count, spr, vtx, rows, form, 0))\n"),
        ("opMdDrawSorted(prim, count, spr, vtx, rows, form))\n", "port_model_sort(prim, count, spr, vtx, rows, form))\n"),
        ("opMdDrawOne8(prim, count, spr, vtx, rows, form))\n", "port_model_one8(prim, count, spr, vtx, rows, form))\n"),
        ("opMdDrawClipped(prim, count, spr, vtx, form))\n", "port_model_draw(prim, count, spr, vtx, 0, form, 1))\n"),
        ("    opMdTransform(omd, (OpMdDrawReq *)(req), (ModelRenderScratch *)(spr), 0, 0)\n", "    port_model_transform(omd, (OpMdDrawReq *)(req), (ModelRenderScratch *)(spr), 0, 0)\n"),
        ("    opMdTransform(omd, (OpMdDrawReq *)(req), (ModelRenderScratch *)(spr), 1, 0)\n", "    port_model_transform(omd, (OpMdDrawReq *)(req), (ModelRenderScratch *)(spr), 1, 0)\n"),
        ("    opMdTransform(omd, (OpMdDrawReq *)(req), (ModelRenderScratch *)(spr), 1, (const Vu0Vec *)(fogParam))\n",
         "    port_model_transform(omd, (OpMdDrawReq *)(req), (ModelRenderScratch *)(spr), 1, (const Vu0Vec *)(fogParam))\n"),
        ("opMdTransformClip(vu0m_load(src), screen, raw, clip)\n", "port_model_clip_vertex(src, 0, screen, raw, clip)\n"),
        ("opMdTransformClip(opMdPoint(src, 0, 1), screen, raw, clip)\n", "port_model_clip_vertex(src, 1, screen, raw, clip)\n"),
    ],
    "src/game/op/op_shape_vu0.h": [ # shapes of effects, in the same file
        ("/* The asm also advances verts and attrs, which the caller does not use again */\n",
         "u8 *port_shape_transform(const OpShapePacket *shape, const ShapeDrawParams *draw, const s16 *verts, const u8 *attrs, u8 *out, u32 *drawn, int corners, const Vu0Vec *fog);\n"
         "/* The asm also advances verts and attrs, which the caller does not use again */\n"),
        ("((pkt) = opShapeTransform(shape, draw,", "((pkt) = port_shape_transform(shape, draw,"),
    ],
    "src/game/op/op_md.c": [
        ("#include \"op_shape_vu0.h\"\n", "#include \"op_shape_vu0.h\"\n#include \"gfx_face.h\"\nint port_shape_direct(const OpShapePacket *shape, const ShapeDrawParams *draw);\n"),
        ("            } else {\n                num = 1; /* DEBT(FAKE): as num = 3 above */\n",
         "            } else if (port_shape_direct(shape, draw)) {\n                u32 *words = (u32 *)hdr;\n\n"
         "                words[4] = GFX_SHAPES, words[5] = primFog | SHAPE_QUAD, words[6] = count, words[7] = 0;\n"
         "            } else {\n                num = 1; /* DEBT(FAKE): as num = 3 above */\n"),
    ],
    # the picture behind a model, bent: its faces as links (port_model.c)
    "src/game/particle/eiProg/pppMaterial.c": [
        ("    int useCache = req->x40;\n    int readCache = req->x3C;\n    u8 *omd = (u8 *)req->x1C;\n    u8 *pts = (u8 *)req->x44;\n",
         "    extern int port_refract(void *request);\n    int useCache = req->x40;\n    int readCache = req->x3C;\n    u8 *omd = (u8 *)req->x1C;\n    u8 *pts = (u8 *)req->x44;\n"),
        ("    int refractMode;\n\n    spr = (u8 *)op_spr_alloc(0xE0);\n", "    int refractMode;\n\n    if (port_refract(req)) {\n        return;\n    }\n    spr = (u8 *)op_spr_alloc(0xE0);\n")],
    # copies of a shape along a particle's way: port_trail.c has these drawers
    "src/game/particle/eiProg/pppRibbon.c": [("void KeShpRibbon_Draw(", "static __attribute__((unused)) void ps2_KeShpRibbon_Draw(")],
    "src/game/particle/keShapeTrail.c": [("void KeShpTrail_Draw(", "static __attribute__((unused)) void ps2_KeShpTrail_Draw("),
                                             ("void KeShpTrailGrad_Draw(", "static __attribute__((unused)) void ps2_KeShpTrailGrad_Draw(")],
    "src/game/particle/pppDrawEx.c": [("void pppKeShpTailXDraw(", "static __attribute__((unused)) void ps2_pppKeShpTailXDraw(")],
    "src/game/particle/pppShapeTail.c": [("void pppKeShpTail2XDraw(", "static __attribute__((unused)) void ps2_pppKeShpTail2XDraw("),
                                             ("void pppKeShpTail3XDraw(", "static __attribute__((unused)) void ps2_pppKeShpTail3XDraw(")],
    "src/game/op/opu_color.c": [
        # an effect gives a figure another image, which is not half as large (ch_texture.c)
        ("        size = extent[0] * extent[1];\n        for (i = 0; i < size; i += 16) {\n",
         "        size = extent[0] * extent[1];\n        for (i = 0; i < chr->textureLinkCount && (chr->textureLinks[i].imageIndex != pc[1] || !chr->textureLinks[i].pad13[0]); i++) {\n        }\n"
         "        if (i < chr->textureLinkCount) {\n            for (i = 0; i < size; i++) {\n                ((u8 *)image)[i] = ((u8 *)source)[i / extent[0] * extent[0] * 4 + i % extent[0] * 2];\n            }\n"
         "            pc += 3;\n            break;\n        }\n        for (i = 0; i < size; i += 16) {\n"),
        ("(u8 *)((uptr)p[1] << 16)", "(u8 *)ee_host((uptr)p[1] << 16)"),
        ("(u_long128 *)((uptr)p[1] << 16)", "(u_long128 *)ee_host((uptr)p[1] << 16)"),
    ],
    # the map's mask of the places where the player was: 64 cells in a row are drawn as the few pieces that differ
    "src/game/rc/bg/rcbgGuide.c": [
        ("    int in;\n    u8 *bits;\n    int mask;\n", "    int in;\n    R2Qw *tag;\n    u8 *bits;\n    int mask;\n"),
        (
         "        bits = arg0->walkBits + i * 8;\n"
         "        mask = 1;\n"
         "        byte = *bits++;\n"
         "        q->d.lo = 0x40 | ((u64)0x40224000 << 32);\n"
         "        q->d.hi = 0x5555;\n"
         "        q = next;\n"
         "        for (j = 0; j < 0x40; j++) {\n"
         "            col = (byte & mask) ? 0 : 0xFFFFFFFF;\n"
         "            sceVu0ApplyMatrix(vd, mtx, vb);\n"
         "            sceVu0DivVectorXYZ(vd, vd, vd[3]);\n"
         "            RC_VEC4_FTOI4(vi, vd);\n"
         "            q->w[0] = vi[0];\n"
         "            q->w[1] = vi[1];\n"
         "            q->w[2] = col;\n"
         "            q->w[3] = 0;\n"
         "            q++;\n"
         "            sceVu0ApplyMatrix(vd, mtx, vc);\n"
         "            sceVu0DivVectorXYZ(vd, vd, vd[3]);\n"
         "            RC_VEC4_FTOI4(vi, vd);\n"
         "            q->w[0] = vi[0];\n"
         "            q->w[1] = vi[1];\n"
         "            q->w[2] = col;\n"
         "            q->w[3] = 0;\n"
         "            q++;\n"
         "            vb[0] += step;\n"
         "            vc[0] += step;\n"
         "            sceVu0ApplyMatrix(vd, mtx, vb);\n"
         "            sceVu0DivVectorXYZ(vd, vd, vd[3]);\n"
         "            RC_VEC4_FTOI4(vi, vd);\n"
         "            q->w[0] = vi[0];\n"
         "            q->w[1] = vi[1];\n"
         "            q->w[2] = col;\n"
         "            q->w[3] = 0;\n"
         "            q++;\n"
         "            sceVu0ApplyMatrix(vd, mtx, vc);\n"
         "            sceVu0DivVectorXYZ(vd, vd, vd[3]);\n"
         "            RC_VEC4_FTOI4(vi, vd);\n"
         "            q->w[0] = vi[0];\n"
         "            q->w[1] = vi[1];\n"
         "            q->w[2] = col;\n"
         "            q->w[3] = 0;\n"
         "            q++;\n"
         "            mask <<= 1;\n"
         "            if (mask == 0x100) {\n"
         "                byte = *bits++;\n"
         "                mask = 1;\n"
         "            }\n"
         "        }\n",
         "        bits = arg0->walkBits + i * 8;\n"
         "        tag = q;\n"
         "        tag->d.lo = (u64)0x40224000 << 32;\n"
         "        tag->d.hi = 0x5555;\n"
         "        q = next;\n"
         "        for (j = 0; j < 0x40;) {\n"
         "            byte = bits[j >> 3] >> (j & 7) & 1;\n"
         "            col = byte ? 0 : 0xFFFFFFFF;\n"
         "            for (mask = 0; mask < 2; mask++) {\n"
         "                sceVu0ApplyMatrix(vd, mtx, vb);\n"
         "                sceVu0DivVectorXYZ(vd, vd, vd[3]);\n"
         "                RC_VEC4_FTOI4(vi, vd);\n"
         "                q->w[0] = vi[0];\n"
         "                q->w[1] = vi[1];\n"
         "                q->w[2] = col;\n"
         "                q->w[3] = 0;\n"
         "                q++;\n"
         "                sceVu0ApplyMatrix(vd, mtx, vc);\n"
         "                sceVu0DivVectorXYZ(vd, vd, vd[3]);\n"
         "                RC_VEC4_FTOI4(vi, vd);\n"
         "                q->w[0] = vi[0];\n"
         "                q->w[1] = vi[1];\n"
         "                q->w[2] = col;\n"
         "                q->w[3] = 0;\n"
         "                q++;\n"
         "                while (mask == 0 && j < 0x40 && (bits[j >> 3] >> (j & 7) & 1) == byte) {\n"
         "                    vb[0] += step;\n"
         "                    vc[0] += step;\n"
         "                    j++;\n"
         "                }\n"
         "            }\n"
         "            tag->d.lo++;\n"
         "        }\n"),
    ],
    # pointers that the game compares with the PS2's memory map
    # the cheats (port_cheats.c)
    "src/game/battle/ms_damage_calc.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("    if (((caster->params.specialBuffs >> 3) & 1) && (hit_flags & BTL_DAMAGE_HP)) {",
         "    if ((((caster->params.specialBuffs >> 3) & 1) || port_cheat_on(CHEAT_DAMAGE, casterId)) && (hit_flags & BTL_DAMAGE_HP)) {"),
        ("            dmg = p_dmg[i];\n            if (dmg < -max_dmg) {",
         "            dmg = port_cheat_damage(targetId, i, p_dmg[i]);\n            if (dmg < -max_dmg) {"),
        ("        s32 *totals = &target->damageHp;\n        s32 *remaining = &target->params.hpBeforeDamage;\n", # the block before it has just ended
         "        s32 *totals = &target->damageHp;\n        s32 *remaining = (dmg_arr[0] > 0 && dmg_arr[0] < target->params.hpBeforeDamage && port_cheat_kills(casterId, targetId)\n"
         "            ? (void)(dmg_arr[0] = target->params.hpBeforeDamage, max_dmg = dmg_arr[0] > max_dmg ? dmg_arr[0] : max_dmg) : (void)0, &target->params.hpBeforeDamage);\n"),
        ("((c->params.specialBuffs >> 4) & 1) || g_BtlDebugAlwaysCrit != 0) {", "((c->params.specialBuffs >> 4) & 1) || g_BtlDebugAlwaysCrit != 0 || port_cheat_on(CHEAT_CRITICAL, c->id)) {"),
        ("    if ((r < hit && mode != 2) || btl.forceHit != 0) {", "    if (((r < hit || port_cheat_on(CHEAT_HIT, src->id)) && mode != 2) || btl.forceHit != 0) {"),
        ("        if ((roll < stealRate || g_BtlDebugAlwaysHit != 0) && misses == 0) {", "        if ((roll < stealRate || g_BtlDebugAlwaysHit != 0 || (stealRate != 0 && port_cheat_on(CHEAT_STEAL, caster->id))) && misses == 0) {"),
        ("            if (((brnd(10) % 255) < rate || btl.forceHit != 0) && misses == 0) {", "            if (((brnd(10) % 255) < rate || btl.forceHit != 0 || port_cheat_on(CHEAT_STEAL, caster->id)) && misses == 0) {"),
        ("        if ((c->params.specialBuffs >> 2) & 1) {\n            mp = 0;", "        if (((c->params.specialBuffs >> 2) & 1) || port_cheat_on(CHEAT_MP, id)) {\n            mp = 0;"),
        ("            if (hit && btl.f4F == 0) {\n",
         "            if (hit && btl.f4F == 0 && (((cmd->attackFlags >> 5) & 1) || !port_cheat_safe(targetId, j < 0 ? MsCheckStat(i) : MsCheckStatCount(j)))) {\n"),
        ("                    } else if (c->params.extraStatusResist & bit) {",
         "                    } else if ((c->params.extraStatusResist & bit) || port_cheat_safe(targetId, st)) {"),
    ],
    "src/game/battle/ms_damage_apply.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("void MsSubHP(int id, BtlChr *c, int hp, int mp, int hitKind, int effectFlags, int displayFlags) {\n",
         "void MsSubHP(int id, BtlChr *c, int hp, int mp, int hitKind, int effectFlags, int displayFlags) {\n"
         "    hp = port_cheat_damage(id, 0, hp);\n"),
        ("            if (target->overkillRemaining <= 0 && btl.noOverkill == 0) {", "            if ((target->overkillRemaining <= 0 || port_cheat_on(CHEAT_OVERKILL, sourceId)) && btl.noOverkill == 0) {"),
        ("    if (rule != ESCAPE_FORBIDDEN && btl.f4F == 0 && (roll <", "    if (rule != ESCAPE_FORBIDDEN && btl.f4F == 0 && port_cheat_on(CHEAT_ESCAPE, id)) return 1;\n    if (rule != ESCAPE_FORBIDDEN && btl.f4F == 0 && (roll <"),
    ],
    "src/game/battle/ms_chr_param.c": [
        ("    MsLimitStatusProcess(chr_id, chr, -1);\n    params->currentHp",
         "    port_cheat_gear(chr_id, params->abilityFlags);\n    port_cheat_states(chr_id, &params->baseAutoStatus.timed);\n    MsLimitStatusProcess(chr_id, chr, -1);\n    params->currentHp"),
        ("void MsSetRamChrParam(int chr_id)\n", "void port_cheat_gear(int id, u16 *flags);\nvoid port_cheat_states(int id, u16 *timed);\n\nvoid MsSetRamChrParam(int chr_id)\n"),
    ],
    "src/game/battle/ms_reward.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("        if (btlgetdata.participated[i] == 0 || c->", "        if ((btlgetdata.participated[i] == 0 && !port_cheat_share(i)) || c->"),
        ("    for (i = 0; i < 8; i++) {\n    }\n    btlgetdata.valueC8 = 0;\n", # the results list only who was on the field at some time
         "    for (i = 0; i < 8; i++) {\n        if (port_cheat_share(i) && btlgetdata.nextAP[i] != 0) {\n            btlgetdata.present[i] = 1;\n        }\n    }\n    btlgetdata.valueC8 = 0;\n"),
        ("        btlgetdata.nextAP[idx] = MsCheckRange(btlgetdata.nextAP[idx] + add,", "        if (add > 0 && port_cheat_party(CHEAT_AP)) {\n            add = 99999;\n        }\n        btlgetdata.nextAP[idx] = MsCheckRange(btlgetdata.nextAP[idx] + add,"),
        ("|| (btl.forceHit != 0 && items->dropRates[i] != 0)) {",
         "|| ((btl.forceHit != 0 || port_cheat_party(CHEAT_DROP)) && items->dropRates[i] != 0)) {"),
        ("|| (btl.forceHit != 0 && items->equipmentRate != 0)) {",
         "|| ((btl.forceHit != 0 || port_cheat_party(CHEAT_DROP_GEAR)) && items->equipmentRate != 0)) {"),
    ],
    "src/game/battle/ms_turn.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("            n += MsSaveItemUse(tmp, delta);", "            n += port_item_use(tmp, delta);"),
        ("        BattleStatusEffect *e;\n\n        for (i = 0; i < BTL_CHR_MAX; i++) {\n            BtlChr *d = MsGetChr(i);\n"
         "            if (d->params.statusTurns[BTL_REGEN]",
         "        BattleStatusEffect *e;\n\n        port_cheat_action();\n        for (i = 0; i < BTL_CHR_MAX; i++) {\n"
         "            BtlChr *d = MsGetChr(i);\n            if (d->params.statusTurns[BTL_REGEN]"),
    ],
    "src/game/battle/ms_limit.c": [
        ("    MIX_TABLE_FILE = 32,\n    MIX_TABLE_ADDR = EE_ADDR(0x01ef0000)\n};\n", "    MIX_TABLE_FILE = 32\n};\n#define MIX_TABLE_ADDR EE_ADDR(0x01ef0000)\n"),
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("            MsSaveItemUse(items[0], -1);\n            cmd = items[0];", "            port_item_use(items[0], -1);\n            cmd = items[0];"),
        ("            MsSaveItemUse(items[0], -1);\n            MsSaveItemUse(items[1], -1);", "            port_item_use(items[0], -1);\n            port_item_use(items[1], -1);"),
    ],
    "src/game/battle/ms_motion_event.c": [
        ("    if (reserve > 0) {\n", "    if (reserve > 0 && !host_small()) { /* only fills up the battle tables */\n"),
        ("void MsMemCheckSum(int budget) {\n", "int host_small(void);\n\nvoid MsMemCheckSum(int budget) {\n"),
        ("        AddMonsterCapture(id, 1);\n    }\n    MsMessageCueRegist", "        AddMonsterCapture(id, port_cheat_party(CHEAT_TEN) ? 10 : 1);\n    }\n    MsMessageCueRegist"),
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
    ],
    "src/game/battle/ms_native_action.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("    return MsSaveItemUse(y, x);", "    return x < 0 ? port_item_use(y, x) : MsSaveItemUse(y, x);"),
    ],
    "src/game/menu/tk/tk_summon.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("MsSaveItemUse(upgrade->materialId, -cost);", "port_item_use(upgrade->materialId, -cost);"),
        ("MsSaveItemUse(upgrade->materialId, -upgrade->amount);", "port_item_use(upgrade->materialId, -upgrade->amount);"),
    ],
    # skipping scenes (port_skip.c), saving and loading at spheres and anywhere (port_sphere.c)
    "src/game/atel/atel_native.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("    AtelInvoke invoke;\n    int flags;\n\n    if ((opcode >> ATEL_NATIVE_TABLE_SHIFT)", "    AtelInvoke invoke;\n    int flags;\n\n    port_skip_native(opcode);\n    if ((opcode >> ATEL_NATIVE_TABLE_SHIFT)"),
    ],
    # a voice that is prepared and never started would keep the sound driver busy, and the loading of music waits for that
    "src/game/snd/snd_stream.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("    int first;\n    s32 second;\n\n    Atel_GetVoiceStreamParams(", "    int first;\n    s32 second;\n\n    if (port_skipping) {\n        return;\n    }\n    Atel_GetVoiceStreamParams("),
    ],
    "src/game/menu/to/to_seq.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("    if (Sg_GetDispMode() != 0) {\n        TODapsDraw();\n", "    if (Sg_GetDispMode() != 0) {\n        TODapsDraw();\n        port_skip_draw();\n"),
    ],
    "src/game/atel/atel_cmd_msg.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("    window->status = TO_MSG_OPENING;\n    flags = AtelSetUpMesWin(window, flags);\n", "    window->status = TO_MSG_OPENING;\n    port_sphere_choice(id, window, flags);\n    flags = AtelSetUpMesWin(window, flags);\n"),
        ("                selection = choices[0];\n", "                selection = port_sphere_chosen(id, choices[0]);\n"),
    ],
    # the end of their memory has motions, chr/port_clip.c
    "src/game/op/op_main.c": [
        ("    g_OpEffectPacketCursor = g_OpEffectPacketBufPtr;\n    g_OpGlobalPacketCursor", "    {\n        extern void port_clip_packets(void);\n\n        port_clip_packets();\n    }\n"
         "    g_OpEffectPacketCursor = g_OpEffectPacketBufPtr;\n    g_OpGlobalPacketCursor"),
    ],
    "src/game/abm/abmap_data.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("            if (MsSaveItemUse(item, -1) == 0) {", "            if (port_item_use(item, -1) == 0) {"),
        ("    g_AbmapOef = (struct Oef2Hdr *)g_OpEffectPacketBufPtr;\n", "    port_clip_lost();\n    g_AbmapOef = (struct Oef2Hdr *)g_OpEffectPacketBufPtr;\n"),
        ("void AbmapLoadOef(void)\n{\n", "void port_clip_lost(void);\n\nvoid AbmapLoadOef(void)\n{\n"),
    ],
    "src/game/menu/tk/tk_kaizou.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("MsSaveItemUse(upgrade->materialId, -upgrade->amount);", "port_item_use(upgrade->materialId, -port_cost(upgrade->amount));"),
        ("        cost = upgrade->amount;", "        cost = port_cost(upgrade->amount);"),
        ("void MenuKaizou_DrawStatusBG(int level)\n{", "void port_menu_part(int x, int y, int w, int h, u32 left, u32 right);\n\nvoid MenuKaizou_DrawStatusBG(int level)\n{"),
        ("        TkMn2DrawRect(0, g_TkMenuKaizouIconPosY, MENU_SCREEN_W,",
         "        port_menu_part(0, g_TkMenuKaizouIconPosY, MENU_SCREEN_W,"),
    ],
    "src/game/snd/snd_status.c": [
        ("    SqsSoundMuteSet(a, b);", "    extern int port_quiet;\n\n    port_quiet = b;\n    SqsSoundMuteSet(a, b);"),
    ],
    # the page "Config" with the port's own rows (port_config.c)
    "src/game/menu/tk/tk_config.c": [
        ("#include \"ffx/op_pad.h\"\n#include \"ffx/menu_queue.h\"\n\n/* Early releases always show nine rows, including the HDD option. */\n"
         "#ifdef FFX_MSG_EARLY\n#define CONFIG_ROWS 9\n#define CONFIG_ITEMS g_TkMenuConfigRowListOtherLangHdd\n#else\n"
         "#define CONFIG_ROWS g_TkMenuConfigRows\n#define CONFIG_ITEMS g_TkMenuConfigRowList\n#endif\n",
         "#include \"ffx/op_pad.h\"\n#include \"ffx/port_keys.h\"\n\nvoid port_config_rows(void);\nu8 *port_config_text(int id);\n"
         "int port_config_plain(void);\nint port_config_step(void);\nvoid config_leave(void);\nint port_config_confirm(u32 pressed);\nint port_config_top(void);\n"
         "void port_config_scroll_bar(void);\nvoid port_config_bar(int row, int x, int y, int width);\n"
         "int port_config_wider(MenuConfigItem *item);\nint port_config_alone(MenuConfigItem *item, int row);\nint port_colors_step(u32 pressed, u32 repeated);\n"
         "int port_colors_draw(void);\n#include \"ffx/menu_queue.h\"\n\n/* Early releases always show nine rows, including the HDD option. */\n"
         "#ifdef FFX_MSG_EARLY\n#define CONFIG_ROWS 9\n#define CONFIG_ITEMS g_TkMenuConfigRowListOtherLangHdd\n#else\n"
         "#define CONFIG_ROWS g_TkMenuConfigRows\n#define CONFIG_ITEMS g_TkMenuConfigRowList\n#endif\n"),
        ("        case 3:\n            if (rep & OP_PAD_UP) {", "        case 3:\n            if (port_colors_step(trg, rep) || port_config_step()) {\n            } else if (rep & OP_PAD_UP) {"),
        ("                if (trg & OP_PAD_RIGHT) {", "                if ((trg & OP_PAD_RIGHT) && !port_config_plain()) {"),
        ("            } else {\n                if (trg & OP_PAD_LEFT) {", "            } else {\n                if (port_config_confirm(trg)) {\n                    SndSepPlaySimple(0x80000001);\n                }\n                if ((trg & OP_PAD_LEFT) && !port_config_plain()) {"),
        ("                if (trg & OP_PAD_CROSS) {\n#ifdef FFX_MSG_EARLY\n                    SndSepPlaySimple(0x80000004);\n#endif\n",
         "                if (trg & OP_PAD_CROSS) {\n                    config_leave();\n#ifdef FFX_MSG_EARLY\n"
         "                    SndSepPlaySimple(0x80000004);\n#endif\n"),
        ("TkMn2DrawMesL(textX, textY, TkMenuConfigMes(item->title), 0);", "TkMn2DrawMesL(textX, textY, port_config_text(item->title), 0);"),
        ("    TkMn2DrawCommonPlateR(&plate);\n    textX", "    plate.rect[2] += port_config_wider(item);\n    TkMn2DrawCommonPlateR(&plate);\n    textX"),
        ("    plate.rect[0] += g_TkMenuConfigRowPos[0];\n", "    if (port_config_alone(item, row)) {\n        return;\n    }\n    plate.rect[0] += g_TkMenuConfigRowPos[0];\n"),
        ("            TkMn2DrawEntryBar(row, textX, textY, width);", "            port_config_bar(row, textX, textY, width);"),
        ("    int i;\n\n    for (i = 0; i < CONFIG_ROWS; i++) {\n        MenuConfig_DrawOptionRow(0, 0, i);\n"
         "        TkMn2DrawKickSyncPacket2();\n    }\n",
         "    int i, top = port_config_top();\n\n    if (port_colors_draw()) {\n        return;\n    }\n"
         "    for (i = top; i < top + CONFIG_SHOWN && i < CONFIG_ROWS; i++) {\n"
         "        MenuConfig_DrawOptionRow(0, -top * (g_TkMenuConfigRowStepY - 5), i);\n        TkMn2DrawKickSyncPacket2();\n    }\n"
         "    port_config_scroll_bar();\n"),
        ("    MenuConfig_LoadLayout();\n}\n\nvoid MenuConfig_Open", "    port_config_rows();\n    MenuConfig_LoadLayout();\n}\n\nvoid MenuConfig_Open"),
        ("void MenuConfig_SetEnglish(MenuConfigItem *item) {\n", "void MenuConfig_SetEnglish(MenuConfigItem *item) {\n    config_language(item->selection == 0);\n"),
    ],
    "src/game/menu/tk/tk_mn2.c": [
        ("                    if (state == TK_ROW_KAIZOU && have < upgrade->amount) {", "                    if (state == TK_ROW_KAIZOU && have < port_cost(upgrade->amount)) {"),
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
    ],
    "src/game/op/op_ot.c": [
        # bit 31 again (see dma_channel.h): the CPU writes the pixels through this address, and the PSP allows no program an address with it
        ("        u32 offset = 0x80000000;\n", "        u32 offset = 0;\n"),
        ("        offset = 0x80000000;\n", "        offset = 0;\n"),
        ("    chain[0] = DMA_TAG_END(10);", "    chain[0] = DMA_TAG_END_Q(10);"),
        ("EndTag, DMA_TAG_END(0));", "EndTag, DMA_TAG_END_Q(0));"),
        ("    g_OpWotChainEndTag = DMA_TAG_END(0);", "    g_OpWotChainEndTag = DMA_TAG_END_Q(0);"),
        ("void op_zbuf_fill(s32 depth) {\n    op_vram_fill_rgb(OP_ZBUF_BLOCK, OP_FRAME_BLOCKS, depth, SCE_GS_PSMZ24);",
         "void gfx_fill(int block, u32 value, int depth);\n\nvoid op_zbuf_fill(s32 depth) {\n    gfx_fill(OP_ZBUF_BLOCK, depth, 1);"),
        ("    op_vram_fill_rgb(block, OP_FRAME_BLOCKS, color, SCE_GS_PSMCT24);", "    gfx_fill(block, color, 0);"),
        # only the entries of the ordering tables that were used are written again (gfx_face.h)
        ("/* Every bucket starts as a DMA NEXT tag to the following one; END tags close the three tables. */\n",
         "#include \"gfx_face.h\"\n\nstatic void empty_buckets(int from, int end)\n{\n    int word;\n\n"
         "    for (word = from >> 5; word <= (end - 1) >> 5; word++) {\n"
         "        u32 bits = gfx_buckets[word] & (word == from >> 5 ? ~0u << (from & 31) : ~0u) & (word == end >> 5 ? (1u << (end & 31)) - 1 : ~0u);\n\n"
         "        gfx_buckets[word] &= ~bits;\n"
         "        for (; bits != 0; bits &= bits - 1) {\n"
         "            OpChain10 *bucket = g_OpOtBucketMain + word * 32 + __builtin_ctz(bits);\n\n"
         "            U128_SET(*(u_long128 *)bucket, DMA_TAG_NEXT(0));\n            OP_BUCKET_LINK(bucket, bucket + 1);\n        }\n    }\n}\n\n"
         "/* Every bucket starts as a DMA NEXT tag to the following one; END tags close the three tables. */\n"),
        ("    for (bucket = g_OpOtBucketMain, i = 0; i < OP_BUCKET_COUNT; i++, bucket++) {\n        U128_SET(*(u_long128 *)bucket, DMA_TAG_NEXT(0));\n        OP_BUCKET_LINK(bucket, bucket + 1);\n    }\n",
         "    if (gfx_table == GFX_NO_TABLE) {\n        for (bucket = g_OpOtBucketMain, i = 0; i < OP_BUCKET_COUNT; i++, bucket++) {\n            U128_SET(*(u_long128 *)bucket, DMA_TAG_NEXT(0));\n"
         "            OP_BUCKET_LINK(bucket, bucket + 1);\n        }\n        gfx_table = (u32)g_OpOtBucketMain;\n    } else {\n        empty_buckets(0, OP_BUCKET_COUNT);\n    }\n"
         "    gfx_bucket_used(&g_OpModelOrderingTableEndTag);\n    gfx_bucket_used(&g_OpWotChainEndTag);\n    gfx_bucket_used(&g_OpOtBucketLastEndTag);\n"),
        ("    OpChain10 *bucket;\n    s32 i;\n\n    for (bucket = g_OpWotBucket, i = 0; i < OP_WOT_BUCKET_COUNT; i++, bucket++) {\n        U128_SET(*(u_long128 *)bucket, DMA_TAG_NEXT(0));\n        OP_BUCKET_LINK(bucket, bucket + 1);\n    }\n",
         "    s32 from = g_OpWotBucket - g_OpOtBucketMain;\n\n    empty_buckets(from, from + OP_WOT_BUCKET_COUNT);\n"),
        ],
    # the menus' parts and gauges without double, which the CPU has not; the results are the same (all of the possible inputs compared)
    "src/game/menu/to/to_shape.c": [
        # the windows' colors (port_colors.c)
        ("void TOMkpShapePartIndexXYWHC2(int id, int x, int y, int w, int h, int c0, int c1);\n",
         "void TOMkpShapePartIndexXYWHC2(int id, int x, int y, int w, int h, int c0, int c1);\nextern int port_colors_on;\nvoid *port_window(void *list, int x, int y, int w, int h, u32 left, u32 right);\n"),
        ("    int partX, partY, partW; /* place and width of the part drawn next */\n\n",
         "    int partX, partY, partW; /* place and width of the part drawn next */\n\n    if (port_colors_on) {\n"
         "        g_TOPktCursor = port_window(g_TOPktCursor, x, y, w, h, g_TOSeqWindowColor0, g_TOSeqWindowColor1);\n        TOCtrlPkt();\n        return;\n    }\n"),
        ("void TOMakePktSeqPrimLayout(UiPrim *prim)\n{\n",
         "/* (int)((d / 100.0) * percent). Only a whole result depends on how the double is rounded */\n"
         "static int scaled(int d, int percent)\n{\n    int n = d * percent, whole = n / 100;\n\n"
         "    return d != (s16)d || (n == whole * 100 && n != 0) ? (int)((d / 100.0) * percent) : whole;\n}\n\n"
         "void TOMakePktSeqPrimLayout(UiPrim *prim)\n{\n"),
        ("        double dx0, dx1, dy0, dy1;\n        int x0, x1, y0, y1;\n", "        int dx0, dx1, dy0, dy1;\n        int x0, x1, y0, y1;\n"),
        ("            dx0 = (dx0 / 100.0) * prim->x2;\n            dx1 = (dx1 / 100.0) * prim->x2;\n", "            dx0 = scaled(dx0, prim->x2);\n            dx1 = scaled(dx1, prim->x2);\n"),
        ("            dy0 = (dy0 / 100.0) * prim->y2;\n            dy1 = (dy1 / 100.0) * prim->y2;\n", "            dy0 = scaled(dy0, prim->y2);\n            dy1 = scaled(dy1, prim->y2);\n"),
    ],
    "src/game/menu/to/to_btl_message.c": [
        ("    double max;\n    double gauge;\n\n    frameRect[0] = x;", "    int max;\n    int gauge;\n\n    frameRect[0] = x;"),
        ("    max = (double)MsGetChrLimitGaugeMax(chr);\n    gauge = (double)MsGetChrLimitGauge(chr);\n    if (max != 0.0 && gauge != 0.0) {",
         "    max = MsGetChrLimitGaugeMax(chr);\n    gauge = MsGetChrLimitGauge(chr);\n    if (max != 0 && gauge != 0) {"),
        ("            double ratio = gauge * (double)w / max;\n\n            TODrawBoxXYWHC2FW(fillRect[0], fillRect[1], (int)ratio,", "            int ratio = gauge * w / max;\n\n            TODrawBoxXYWHC2FW(fillRect[0], fillRect[1], ratio,"),
    ],
    # effects that link their packets themselves
    "overlays/shared/draw/shards_draw.inc.c": [
        ("extern OpChain10 g_OpModelOrderingTable[];\n", "extern OpChain10 g_OpModelOrderingTable[];\n#include \"gfx_face.h\"\n"),
        ("        bucket->last->next = (void *)out;\n", "        gfx_bucket_used(bucket);\n        bucket->last->next = (void *)out;\n"),
    ],
    "src/game/op/op_effect.c": [
        ("        register u_long128 ones  = -1;", "        u_long128 ones = { ~0ULL, ~0ULL };"),
        ("op_heap_init(g_OpuEtHeapBuf, 0x60000)", "op_heap_init(g_OpuEtHeapBuf, port_script_heap())"),
        ("void opu_et_init(void)\n{", "int port_script_heap(void); /* port_ranges.c */\n\nvoid opu_et_init(void)\n{"),
    ],
    # link-time addresses are no constant expressions
    "src/game/op/opu/opu_model.c": [
        ("enum {\n    MDC_BREAK_BASE = EE_ADDR(0x1B00000),\n", "#define MDC_BREAK_BASE EE_ADDR(0x1B00000)\nenum {\n"),
        ("    MDC_BREAK_SLOTS = 3,\n    MDC_BREAK_MODEL = MDC_BREAK_BASE + MDC_BREAK_SLOTS * MDC_BREAK_STRIDE\n};",
         "    MDC_BREAK_SLOTS = 3\n};\n#define MDC_BREAK_MODEL (MDC_BREAK_BASE + MDC_BREAK_SLOTS * MDC_BREAK_STRIDE)"),
    ],
    # on a PSP-1000 figures have a part of the memory of the effects' particles in a battle (port_store.c)
    "src/game/particle/eiProg/pppMain.c": [
        ("void *pppMemAlloc(HHead *heap, HHead *sub, int size)\n{\n    void *p = pppAlloc(heap, size);\n",
         "void *port_particles_alloc(HHead *h, void *p, int size);\nint port_particles_free(HHead *h, void *p);\n\n"
         "void *pppMemAlloc(HHead *heap, HHead *sub, int size)\n{\n    void *p = port_particles_alloc(heap, pppAlloc(heap, size), size);\n"),
        ("    if (p != 0) {\n        if (blk <= heap->last) {\n", "    if (p != 0 && !port_particles_free(heap, p)) {\n        if (blk <= heap->last) {\n"),
    ],
    "src/game/op/opu/opu_battle.c": [
        # the second work memory is where figures are in a battle of a PSP-1000; both are small
        ("(void *)(uptr)EE_ADDR(0x01F80000)", "(void *)(uptr)EE_ADDR(port_packets_short ? 0x01F40000 : 0x01F80000)"),
        ("void op_ota_encount1_draw(void *arg0, void *slot)\n{\n", "extern int port_packets_short; /* port_store.c */\n\nvoid op_ota_encount1_draw(void *arg0, void *slot)\n{\n"),
        ("ENC_RAYS = 2 * (512 + 416), ENC_RAY_ADDRESS = EE_ADDR(0x1D00000) };",
         "ENC_RAYS = 2 * (512 + 416) };\n#define ENC_RAY_ADDRESS EE_ADDR(0x1D00000)"),
    ],
    # The save screen and the search for Al Bhed dictionaries take the list of saves from src/mc.c: up to 500 files in the mode raw,
    # 999 in psp and the same 99 rows on a card. A list for loading may have the saves of other releases, port_save_adapt makes them fit.
    "include/ffx/particle_entry.h": [("extern u8 g_TkMenuSaveScanSlot;\n", "")],
    "include/ffx/menu_tk_ext.h": [
        ("extern u8 g_TkMenuSaveSlotStates[99];",
         "extern int mc_slots, mc_scan_slot;\nextern u8 mc_slot_state[], mc_slot_kb[];\nvoid mc_slots_clear(int saving);\nvoid mc_slots_done(void);\nint mc_slot_read(int slot);\n"
         "void mc_slot_mark(const char *name);\nint mc_slot_used(int slot);\nvoid *mc_slot_head(int slot);\nint mc_slot_saved(int slot);\n"
         "#define g_TkMenuSaveSlotStates mc_slot_state\n#define g_TkMenuSaveSlotUsedKB mc_slot_kb\n"
         "#define g_TkMenuSaveScanSlot mc_scan_slot"),
    ],
    "src/game/tk/tk_iop.c": [
        ("    arg0[n - 1] = '?';\n    arg0[n - 2] = '?';", "    arg0[n - 2] = '*';\n    arg0[n - 1] = 0;"),
    ],
    "src/game/menu/tk/tk_mn2_draw.c": [
        ("void TkMn2DrawCommonWindow(FlagRec *plate)\n{", "void *port_plate_window(void *list, FlagRec *plate);\n\nvoid TkMn2DrawCommonWindow(FlagRec *plate)\n{"),
        ("TOAdpWindowFrame(packet + 1, plate->rect[0], plate->rect[1], plate->rect[2], plate->rect[3], plate->color0, plate->color1);", "port_plate_window(packet + 1, plate);"),
    ],
    "src/game/menu/tk/tk_status.c": [
        ("int TkMn2DrawStatusBG(int ratio, int mode)\n{", "void port_menu_part(int x, int y, int w, int h, u32 left, u32 right);\n\nint TkMn2DrawStatusBG(int ratio, int mode)\n{"),
        ("        TkMn2DrawRect(0, top, MENU_SCREEN_W, MENU_SCREEN_H - top, color0, color1);", "        port_menu_part(0, top, MENU_SCREEN_W, MENU_SCREEN_H - top, color0, color1);"),
    ],
    "src/game/menu/to/to_btl_command.c": [
        ("/* Frame and scroll bar. The rows", "void port_list_box(int x, int y, int w, int h, u32 left, u32 right);\n\n/* Frame and scroll bar. The rows"),
        ("    rowCount = (last + window->cols) / window->cols;\n    TODrawBoxXYWHC2(", "    rowCount = (last + window->cols) / window->cols;\n    port_list_box("),
        ("    window->area[3] = window->area[1] + totalH;\n    TODrawBoxXYWHC2(", "    window->area[3] = window->area[1] + totalH;\n    port_list_box("),
    ],
    "src/game/menu/tk/tk_name.c": [
        ("    plate = g_TkMenuNameEntryFramePlate;\n    TkMn2DrawCommonWindow(&plate);", "    plate = g_TkMenuNameEntryFramePlate;\n    port_name_window(&plate);"),
        ("void MenuNameEntry_Draw(Task *window)\n{", "void port_name_window(FlagRec *plate);\n\nvoid MenuNameEntry_Draw(Task *window)\n{"),
        # the PSP's keyboard (port_dialogs.c)
        ("extern s32 g_TkMenuNameEntryPage;\n", "int port_name(void);\nint port_name_open(void);\nint port_name_dialog(void);\n\nextern s32 g_TkMenuNameEntryPage;\n"),
        ("    while ((u16)entry->x != 0) {\n", "    while ((u16)entry->x != 0 && !port_name_dialog()) {\n"),
        ("    MenuNameEntry_DrawSideCursor(window, 0, 0);\n", "    if (!port_name_dialog()) {\n        MenuNameEntry_DrawSideCursor(window, 0, 0);\n    }\n"),
        ("    case NAME_ENTRY_INPUT:\n", "    case NAME_ENTRY_INPUT:\n        switch (port_name()) {\n        case 1:\n            return;\n"
         "        case 2:\n            PLAY_SE(MENU_SE_CURSOR);\n            *state = NAME_ENTRY_COMMIT;\n            return;\n"
         "        case 3: /* the game asks whether the name can stay */\n            PLAY_SE(MENU_SE_CANCEL);\n"
         "            *state = g_TkMenuNameEntryChrId < 0 ? NAME_ENTRY_COMMIT : NAME_ENTRY_ASK;\n            return;\n        }\n"),
        ("    MenuNameEntry_DrawTypedName(window);\n    MenuNameEntry_DrawKeys(window);\n    MenuNameEntry_DrawKeyCursor(window, 0, 0);\n",
         "    if (!port_name_open()) {\n        MenuNameEntry_DrawTypedName(window);\n    }\n    if (!port_name_dialog()) {\n        MenuNameEntry_DrawKeys(window);\n        MenuNameEntry_DrawKeyCursor(window, 0, 0);\n    }\n"),
    ],
    "src/game/menu/tk/tk_save.c": [
        # save_mode=psp: the PSP's lists instead of the choice of the card and the list of its files
        ("void TkMenuCtrlSaveLoad(V5Proc *menu)\n{",
         "int savedata_step(int save, void *file, int *slot);\n\nvoid TkMenuCtrlSaveLoad(V5Proc *menu)\n{"),
        ("        GetCD();\n        *state = SAVE_OPEN_CHOICE;\n        st = SAVE_OPEN_CHOICE;\n"
         "        goto loop; /* goto: state machine, not a loop (docs/GOTO_EVIDENCE.md) */\n    case SAVE_OPEN_CHOICE:\n",
         "        GetCD();\n        *state = 0x100;\n    case 0x100:\n        if (MenuSaveLoad_FinishSyncToggle() == 0) {\n            break;\n"
         "        }\n        *state = 0x101;\n    case 0x101: {\n        int slot = 0;\n\n"
         "        switch (savedata_step(g_TkMenuWritingSave != 0, MENU_SAVE_FILE, &slot)) {\n        case 0:\n"
         "            *state = SAVE_OPEN_CHOICE;\n            break;\n        case 2:\n            g_TkMenuSaveChoiceRow = 0;\n"
         "            EE_PROTO(int (*)(int), TkMcSetExecPort)(0);\n            g_TkMenuSaveSelectedSlot = slot;\n"
         "            mc_slots_clear(g_TkMenuWritingSave != 0);\n            mc_slot_saved(slot);\n"
         "            memcpy(TkMenuGetSaveFileInfo(slot), MENU_SAVE_FILE, sizeof(SaveSummary));\n            if (g_TkMenuWritingSave == 0) {\n"
         "                *state = SAVE_APPLY_DATA; /* as after reading it from the card */\n                break;\n            }\n"
         "            g_TkMenuSaveLoadDoneFlag = 1;\n            TkMcSetLoadFilePos(0, slot);\n            PLAY_SE(0x8000002B);\n"
         "            *state = SAVE_FADE_OUT;\n            break;\n        case 3:\n            *state = SAVE_FADE_OUT;\n            break;\n"
         "        }\n        break;\n    }\n    case SAVE_OPEN_CHOICE:\n"),
        ("    return &MENU_SAVE_LIST[index];", "    return mc_slot_head(slot);"),
        ("extern u8 g_TkMenuSaveSlotUsedKB[];\n", ""),
        ("for (i = 0; i < SAVE_FILE_COUNT; i++, status++)", "for (i = 0; i < mc_slots; i++, status++)"),
        ("    t->itemCount = SAVE_FILE_COUNT;\n    t->selection = 0;", "    t->itemCount = mc_slots;\n    t->selection = 0;"),
        ("((g_AtelCardSlotUsedMask[g_TkMenuSaveScanSlot / 32] >> (g_TkMenuSaveScanSlot % 32)) & 1) == 0", "!mc_slot_used(g_TkMenuSaveScanSlot)"),
        ("++g_TkMenuSaveScanSlot < SAVE_FILE_COUNT", "++g_TkMenuSaveScanSlot < mc_slots"),
        # a plain file's head at once, not in the eight steps of a card
        ("        r = TkMcGetDir(path, 0, 1, &g_TkMenuMcDirInfo);\n",
         "        r = mc_slot_read(g_TkMenuSaveScanSlot);\n        if (r != 0) {\n            SaveSummary *rec = TkMenuGetSaveFileInfo(g_TkMenuSaveScanSlot);\n\n"
         "            g_TkMenuSaveSlotStates[g_TkMenuSaveScanSlot] = r;\n            g_TkMenuSaveSlotUsedKB[g_TkMenuSaveScanSlot] = g_TkMenuSaveRequiredKB;\n"
         "            if (r == 1 && (u32)g_MenuSaveCounter < rec->sequence) {\n                g_MenuSaveCounter = rec->sequence;\n"
         "                g_TkMenuSaveLatestSlot = g_TkMenuSaveScanSlot;\n            }\n            g_TkMenuSaveScanState = 9;\n            goto loop;\n        }\n"
         "        r = TkMcGetDir(path, 0, 1, &g_TkMenuMcDirInfo);\n"),
        # after loading from a row that the list for saving does not have
        ("        list->selection = g_TkMenuSaveCursorSlot;\n",
         "        if (g_TkMenuSaveCursorSlot >= mc_slots) {\n            g_TkMenuSaveCursorSlot = mc_slots - 1;\n        }\n"
         "        list->selection = g_TkMenuSaveCursorSlot;\n"),
        ("void TkMenuCopyLoadedSave(SaveData *dst, SaveFile *src)\n{\n", "void port_save_adapt(SaveData *save);\n\nvoid TkMenuCopyLoadedSave(SaveData *dst, SaveFile *src)\n{\n    port_save_adapt(&src->body);\n"),
        ("        TkMenuSaveLoadCloseWindow2();\n", "        TkMenuSaveLoadCloseWindow2();\n        mc_slots_done();\n"),
        ("        for (i = 3; i >= 0; i--) {\n            g_AtelCardSlotUsedMask[i] = 0;\n        }",
         "        mc_slots_clear(g_TkMenuWritingSave != 0);"),
        ("            int slot = TkParseLast2Digits(g_AtelCardDirEntry.name);\n\n            SAVE_TRACE(g_MenuSaveTraceCacheEntry, slot);\n"
         "            /* EE variable shifts take the low five bits of the slot. */\n"
         "            g_AtelCardSlotUsedMask[slot / 32] |= 1U << (slot HOST_ONLY(& 31));",
         "            mc_slot_mark(g_AtelCardDirEntry.name);"),
        ("        g_TkMenuSaveSlotStates[g_TkMenuSaveSelectedSlot] = SAVE_SLOT_VALID;\n",
         "        g_TkMenuSaveFileWindow->itemCount = mc_slot_saved(g_TkMenuSaveSelectedSlot);\n"
         "        g_TkMenuSaveSlotStates[g_TkMenuSaveSelectedSlot] = SAVE_SLOT_VALID;\n"),
    ],
    "src/game/atel/atel_cmd_field.c": [
        ("extern s32 g_AtelCardSlotUsedMask[DICT_SLOT_WORDS];",
         "extern int mc_slots;\nvoid mc_slots_clear(int saving);\nvoid mc_slots_done(void);\nvoid mc_slot_mark(const char *name);\n"
         "int mc_slot_used(int slot);"),
        ("        int i;\n        for (i = 0; i < DICT_SLOT_WORDS; i++) {\n            g_AtelCardSlotUsedMask[i] = 0;\n        }",
         "        mc_slots_clear(0);"),
        ("    case DICT_FINISH:\n        poll = ATEL_POLL_DONE",
         "    case DICT_FINISH:\n        mc_slots_done();\n        poll = ATEL_POLL_DONE"),
        ("            int slot = TkParseLast2Digits(g_AtelCardDirEntry.name);\n            ATEL_TRACE(g_AtelTraceCardCacheEntry, slot);\n"
         "            /* EE variable shifts already use the low five bits, like the\n"
         "             * same slot scan in tk_save.c. Explicit masks add two andi. */\n"
         "            g_AtelCardSlotUsedMask[slot / 32] |= 1U << (slot HOST_ONLY(& 31));",
         "            mc_slot_mark(g_AtelCardDirEntry.name);"),
        ("op->card.slot >= SAVE_FILE_COUNT", "op->card.slot >= mc_slots"),
        ("!((g_AtelCardSlotUsedMask[slot / 32] >> (slot HOST_ONLY(& 31))) & 1)", "!mc_slot_used(slot)"),
    ],
    # the battle effects' files: their native code and the pointers in their data (src/overlay.c)
    "src/game/battle/ms_effect.c": [
        ("int MsEffectRead(int chr_id, int eff_id)\n{", "void port_store_need(const char *what);\n\nint MsEffectRead(int chr_id, int eff_id)\n{"),
        ("                op_ovl_effect_init();\n                GetCD()->readFile(idx, (void *)BATTLE", "                op_ovl_effect_init();\n                port_store_need(\"an effect\");\n                GetCD()->readFile(idx, (void *)BATTLE"),
        ("            op_ovl_effect_init();\n            GetCD()->readFile(idx, addr, MsEventEffectReadDone, 0);", "            op_ovl_effect_init();\n            port_store_need(\"an effect of the place\");\n            GetCD()->readFile(idx, addr, MsEventEffectReadDone, 0);"),
        ("void MsEffectReadDone(CdReadRequest *req) {\n", "void overlay_loaded(int index, int size);\n\nvoid MsEffectReadDone(CdReadRequest *req) {\n    overlay_loaded(req->file_id, req->size);\n"),
        ("void MsEventEffectReadDone(CdReadRequest *req) {\n", "void MsEventEffectReadDone(CdReadRequest *req) {\n    overlay_loaded(req->file_id, req->size);\n"),
    ],
    # overlays: the addresses in the packet are numbers here
    "overlays/shared/draw/vu0_overlay.h": [
        ("        u8 *_p = (buf)->cur.p; \\\n", "        u8 *_p = (u8 *)(buf)->cur; \\\n"),
        ("        (buf)->last.p = _p; \\\n", "        (buf)->last = (uptr)_p; \\\n"),
        ("        (buf)->cur.p = _p; \\\n    } while (0)", "        (buf)->cur = (uptr)_p; \\\n    } while (0)"),
    ],
    "overlays/shared/math/point_distance.h": [
        ("    float tmp[4] __attribute__((aligned(16)));\n"
         "    float result;\n"
         "\n"
         "    VU0_LQC2(1, 0, a);\n"
         "    VU0_LQC2(2, 0, b);\n"
         "    VU0_OP(\"vsub.xyzw $vf1, $vf1, $vf2\");\n"
         "    VU0_SQC2(1, 0, tmp);\n"
         "    VU0_LQC2(1, 0, tmp);\n"
         "    if (includeY) {\n"
         "        VU0_OP(\"vmul.xyz $vf1, $vf1, $vf1\");\n"
         "        VU0_OP(\"vaddy.x $vf1, $vf1, $vf1\");\n"
         "    } else {\n"
         "        VU0_OP(\"vmul.xz $vf1, $vf1, $vf1\");\n"
         "    }\n"
         "    VU0_OP(\"vaddz.x $vf1, $vf1, $vf1\");\n"
         "    VU0_OP(\"vsqrt Q, $vf1x\");\n"
         "    VU0_OP(\"vwaitq\");\n"
         "    VU0_OP(\"vaddq.x $vf1, $vf0, Q\");\n"
         "    VU0_QMFC2_TO_FLOAT_A3(result, 1);\n"
         "    return result;\n",
         "    VF_LQ(\"C700\", a);\n    VF_LQ(\"C710\", b);\n    VF(\"vsub.t C700, C700, C710\");\n    if (!includeY) {\n        VF(\"vzero.s S701\");\n    }\n"
         "    VF(\"vdot.t S700, C700, C700\\n\\tvsqrt.s S700, S700\");\n    return VF_OUT(\"S700\");\n"),
    ],
    # the developers' error screen of one effect draws with the PS2's own display buffers: report the error instead
    "overlays/shared/debug/debug_pause.c": [
        ("void effect_debug_error_screen(int error, int file, int line) {\n",
         "void host_fatal(const char *format, ...) __attribute__((noreturn));\nvoid effect_debug_error_screen(int error, int file, int line) {\n"
         "    host_fatal(\"battle effect: %s, file %d, line %d\", g_error_status_names[error], file, line);\n}\n\n"
         "static __inline__ void original_error_screen(int error, int file, int line) {\n"),
    ],
    # the decomp has no C code for the effect's first step (0x01B00558, in front of its first unit): translated from the machine code
    "overlays/group11/09357_flamethrower/scene.c": [
        ("extern void flamethrower_init_aim_seq(W3Task *t);\n", "static void flamethrower_init_aim_seq(W3Task *t);\n"),
        ("int rcef_ovl_init(int eff_id)\n{\n",
         "extern float acosf(float);\n\n"
         "/* the directions of the middle, the first and the last target as seen from the caster, the flames' length from the farthest one */\n"
         "static void flamethrower_init_aim_seq(W3Task *t)\n{\n"
         "    int index[3], i;\n    float from[4], to[4], far = 0.0f;\n    Vec4 d;\n    float *v = (float *)&d;\n\n"
         "    index[0] = g_middle_target_index = g_RcefMainCtx.target_count / 2;\n    index[1] = g_first_target_index = 0;\n"
         "    index[2] = g_last_target_index = g_RcefMainCtx.target_count - 1;\n    rcefGetChrPos(g_RcefMainCtx.caster, 12, from);\n"
         "    for (i = 0; i < 3; i++) {\n        float length, yaw;\n\n"
         "        rcefGetChrPosOpt(g_RcefMainCtx.targets[index[i]], 6, to);\n"
         "        v[0] = to[0] - from[0];\n        v[1] = 0.0f;\n        v[2] = to[2] - from[2];\n        v[3] = 0.0f;\n"
         "        length = rcVec3fLength(&d);\n        if (length > far)\n            far = length;\n        rcVec3fNormalize(&d);\n"
         "        yaw = acosf(v[2]);\n        if (v[0] > 0.0f)\n            yaw = 6.2831855f - yaw;\n"
         "        g_target_yaws_deg[i] = (6.2831855f - yaw) * 57.29578f;\n    }\n"
         "    g_stream2_sweep_frame = 0;\n    g_flame_length_scale = far / 400.0f;\n    g_stream1_sweep_frame = 0;\n    rcefPlayStream(1, 0);\n"
         "    rcefTaskSetSeq(t, flamethrower_wait_ready_seq);\n    rcefTaskCallSeq(t, rcefTaskWaitCueIdleSeq);\n}\n\n"
         "int rcef_ovl_init(int eff_id)\n{\n"),
    ],
    # calls that leave out an argument: on the EE the callee finds the caller's own first argument in the register
    "overlays/shared/camera/camera_callback.c": [
        ("    effect_camera_update_all();", "    ((void (*)(P8Task *))effect_camera_update_all)(task);"),
    ],
    "overlays/group11/09351_hellfire/hellfire_effect_init.inc.c": [("    effect_targets_init_battle();", "    effect_targets_init_battle(a0);")],
    "overlays/group11/09351_hellfire/effect_init.c": [
        ("extern void effect_targets_init_battle(void);", "extern void effect_targets_init_battle(s32);"),
    ],
    "overlays/group11/09649_hellfire_short/effect_init.c": [
        ("extern void effect_targets_init_battle(void);", "extern void effect_targets_init_battle(s32);"),
    ],
    "overlays/shared/ego/base_effect_init.c": [
        ("extern void ego_targets_init(void);", "extern void ego_targets_init(int);"),
        ("int ego_effect_init(void)", "int ego_effect_init(int eff_id)"),
        ("    ego_targets_init();", "    ego_targets_init(eff_id);"),
    ],
    "overlays/shared/ego/heap_init.c": [
        ("extern void ego_targets_init(void);", "extern void ego_targets_init(int);"),
        ("int ego_effect_init_512k(void)", "int ego_effect_init_512k(int eff_id)"),
        ("    ego_targets_init();", "    ego_targets_init(eff_id);"),
    ],
    # the sixth argument is what the register held on the EE; the main program makes 1 of anything too small
    "overlays/group11/09088/target_appearance.c": [
        ("extern int MsSetChrDirTarget(int, int, int, int, int);", "extern int MsSetChrDirTarget(int, int, int, int, int, int);"),
        ("    MsSetChrDirTarget(g_targets.caster, 2, p, a1, a2);", "    MsSetChrDirTarget(g_targets.caster, 2, p, a1, a2, 0);"),
    ],
    # calls without a prototype in scope
    "src/game/op/op_texture.c": [
        ("extern u64 g_GsEnvFrameEntry;", "extern u64 g_GsEnvFrameEntry;\nvoid op_packet_add_ot_main(OpChain10 *, int, int, int);"),
    ],
    "include/ffx/btl_menu_window.h": [
        ("static inline void btlSendSkipCommand(", "void TOSeqInitAllScene(int bank);\nstatic inline void btlSendSkipCommand("),
    ],
    # the game's figures in front of a movie: with the picture's place on the screen
    "src/game/sqs/decode.c": [
        ("        scr->f20, scr->f24,\n        scr->f00, scr->f04,\n        scr->f08, scr->f0C);\n    a3->v0[0] = a0[0];\n",
         "        scr->f20, scr->f24,\n        scr->f00, scr->f04,\n        scr->f08, scr->f0C);\n    MoviePort_Camera(a3->m1);\n    a3->v0[0] = a0[0];\n"),
        ("void set_movie_camera_data(float *a0,", "void MoviePort_Camera(float *screen);\n\nvoid set_movie_camera_data(float *a0,"),
    ],
    # movies: the player of src/movie.c in the place of the IPU, the GS and the straight stream of the sound driver
    "include/ffx/movie_work.h": [
        ("extern const u8 g_YiAsciiFont8x16[0x660];", "#include \"ffx/movie_port.h\"\nextern const u8 g_YiAsciiFont8x16[0x660];"),
    ],
    "src/game/movie/movie_str.c": [
        # the disc's movies have 25 pictures a second and their sound in each video mode
        ("    if (FFXGetVideoMode() == 0) {\n        g_MovieStrWork->w50758 = 0x6400;\n    } else {\n        g_MovieStrWork->w50758 = 0x7800;\n    }\n",
         "    g_MovieStrWork->w50758 = 0x7800;\n"),
        # the area behind three read buffers holds the sound, the pictures, and the game's check word before them
        ("    sptr base = (sptr)g_MovieStrWork->p506F4;\n    int step = a << 10;\n    int prod = a * b;\n    sptr p1;\n    sptr p2;\n    sptr p3;\n"
         "    sptr p4;\n    sptr p5;\n    uptr end;\n\n    g_MovieStrWork->w503C0[0] = base;\n    p1 = base + step;\n"
         "    g_MovieStrWork->w503C0[1] = p1;\n    p2 = p1 + step;\n    g_MovieStrWork->w503C8 = p2;\n    p3 = (prod * 0x300) + p2;\n"
         "    g_MovieStrWork->w503CC = p3;\n    p4 = (prod * 0x180) + p3;\n    g_MovieStrWork->w503D0 = p4;\n    p5 = p4 + (((a * 6) + 5) << 4);\n"
         "    g_MovieStrWork->w503D4 = p5;\n    *(s32 *)p5 = 0x12345678;\n    end = g_MovieStrWork->w503D4 + sizeof(s32);\n",
         "    u8 *base = g_MovieStrWork->p506F4;\n    uptr end;\n\n    g_MovieStrWork->w503D4 = (sptr)base;\n    *(s32 *)base = 0x12345678;\n"
         "    movie_memory(base + 64, (u8 *)(host_small() ? EE_ADDR(0x1DFFFFF) : g_MovieStrWork->b5075F == 0 ? EE_ADDR(0x1EFFFFF) : EE_ADDR(0x1FA003F)) + 1, a * 16, b * 16, "
         "g_MovieStrWork->w50758);\n    end = 0; /* movie_memory has checked it */\n"),
        ("        if (_movm_D_0030DDF0->b5075F != 0) {\n            _movm_D_0030DDF0->w50754 = 5;\n        }\n", ""),
        # smaller read buffers: with figures in front of the movie the area ends earlier, and three pictures must fit behind them. On a PSP-1000 it ends where figures
        # are (port_store.c); the largest chunk of the disc's movies has 140 KB
        ("    if (flag == 0) {\n        g_MovieStrWork->w506F8 = 0xE3000;\n        g_MovieStrWork->w506FC = 0xE4000;\n    } else {\n"
         "        g_MovieStrWork->w506F8 = 0xFF000;\n        g_MovieStrWork->w506FC = 0x100000;\n    }\n",
         "    g_MovieStrWork->w506F8 = movie_file_on() ? 0x1000 : host_small() ? 0x37000 : 0x9F000;\n    g_MovieStrWork->w506FC = movie_file_on() ? 0x1000 : host_small() ? 0x38000 : 0xA0000;\n"),
        # converted movies: the game's loop gets chunks without pictures and sound; one that cannot be played begins again as the next in the list
        ("int MovieRead(int fd, int n, u8 *buf, int *out, MovieStrWork *s)\n{\n    FlushCache(0);\n",
         "int MovieRead(int fd, int n, u8 *buf, int *out, MovieStrWork *s)\n{\n    if (MoviePort_Read(n, buf)) {\n        *out = 0;\n        return 1;\n    }\n    FlushCache(0);\n"),
        ("int syncStrPcSelect(int unused, int a, MovieStrWork *s)\n{\n", "int syncStrPcSelect(int unused, int a, MovieStrWork *s)\n{\n    if (movie_file_on()) {\n        return 1;\n    }\n"),
        ("int syncStrCheck(MovieStrWork *s)\n{\n", "int syncStrCheck(MovieStrWork *s)\n{\n    if (movie_file_on()) {\n        return 0;\n    }\n"),
        ("    FlushCache(0);\n    for (i = 0; i < 0x40; i++) {\n        g_MovClutBufA[i]", "    FlushCache(0);\n    MoviePort_Sizes(g_MovieStrWork);\n    for (i = 0; i < 0x40; i++) {\n        g_MovClutBufA[i]"),
        ("        g_MovieStrWork->w50544 = movieOpenCd(g_MovieStrWork);\n", "        g_MovieStrWork->w50544 = movie_file_on() ? 1 : movieOpenCd(g_MovieStrWork);\n"),
        ("    int n;\n    int prev;\n\n    {\n", "    int n;\n    int prev;\n    int again = 0;\n\n    {\n"),
        ("            if ((_movm_D_0030DDF0->w505C0 & 8) != 0) {\n                break;\n            }\n        }\n    end_outer:\n        mpegstrendsub(_movm_D_0030DDF0, 1);\n",
         "            if ((_movm_D_0030DDF0->w505C0 & 8) != 0) {\n                break;\n            }\n            if (movie_file_again()) {\n                again = 1;\n                break;\n            }\n        }\n"
         "    end_outer:\n        mpegstrendsub(_movm_D_0030DDF0, 1);\n        if (again && (_movm_D_0030DDF0->w505C0 & 8) == 0) {\n            int flags = _movm_D_0030DDF0->w505C0 & 0x12080;\n\n"
         "            again = 0;\n            MovieViewer_Init(_movm_D_0030DDF0, 0, 0, _movm_D_0030DDF0->b5075F);\n            _movm_D_0030DDF0->w505C0 |= flags;\n            continue;\n        }\n"),
        ("    g_MovieStrWork->p50560[3] = (u8 *)0x800000;\n    g_MovieStrWork->p50560[4] = (u8 *)0x800000 + g_MovieStrWork->w506FC;\n", ""),
        # a movie may be ended before its first chunk is there (a scene is skipped): then there is no check word yet
        ("    g_MovieStrWork->w50708 = 0xFFFF;\n", "    g_MovieStrWork->w50708 = 0xFFFF;\n    g_MovieStrWork->w503D4 = 0;\n"),
        ("    _movm_D_0030DDF0->w506DC = 0;\n    if (*(s32 *)_movm_D_0030DDF0->w503D4 != 0x12345678) {\n",
         "    _movm_D_0030DDF0->w506DC = 0;\n    if (_movm_D_0030DDF0->w503D4 != 0 && *(s32 *)_movm_D_0030DDF0->w503D4 != 0x12345678) {\n"),
        ("    int v;\n\n    if (g_MovieStrWork->b5075C != 0) {\n        if (g_MovieStrWork->b5075D == 0) {\n",
         "    int v;\n\n    movie_release(g_MovieStrWork->p50560[0], 3 * g_MovieStrWork->w506FC);\n    if (g_MovieStrWork->b5075C != 0) {\n"
         "        if (g_MovieStrWork->b5075D == 0) {\n"),
        ("                _movm_D_0030DDF0->w50588[prev] = 0;\n",
         "                movie_release(_movm_D_0030DDF0->p50560[prev], _movm_D_0030DDF0->w506FC);\n                _movm_D_0030DDF0->w50588[prev] = 0;\n"),
        ("    sceGsSyncPath(0, 0);\n    sceIpuInit();\n    movieHardWareInit();\n    MovReorderQuantMatrix(g_MovieStrWork->quantMatrix[0], g_MovClutBufA, 0);\n"
         "    MovReorderQuantMatrix(g_MovieStrWork->quantMatrix[1], g_MovClutBufB, 0);\n    FlushCache(0);\n"
         "    TexAnim_LoadImage101((sptr)g_MovieStrWork->quantMatrix[0], 0x40);\n    IPU_CMD = 0x50000000;\n    while (DMA_BUSY(D3_CHCR)) {\n    }\n"
         "    while (IPU_BUSY) {\n    }\n    TexAnim_LoadImage101((sptr)g_MovieStrWork->quantMatrix[1], 0x40);\n    IPU_CMD = 0x58000000;\n"
         "    while (DMA_BUSY(D3_CHCR)) {\n    }\n    while (IPU_BUSY) {\n    }\n",
         "    movie_start(g_MovClutBufA, g_MovClutBufB);\n"),
        # one picture of the stream; the sound comes with it
        ("    IpuInitBlockPointers();\n    IPU_CTRL = 0x40000000;\n    if (g_MovieStrWork->p5059C[8] == 0) {\n"
         "        runMovieDecoder(g_MovieDecodeWork->decoderStack, sizeof(g_MovieDecodeWork->decoderStack), MovieViewer_IntraDecode, 0);\n"
         "    } else {\n        runMovieDecoder(g_MovieDecodeWork->decoderStack, sizeof(g_MovieDecodeWork->decoderStack), MovieViewer_PredictedDecode, 0);\n"
         "    }\n", "    MoviePort_Picture();\n"),
        ("            MovieViewer_PictureSetup();\n            MOVIE_CALL(_movm_D_0030DDF0, MovieDecoder_runCommand);\n",
         "            MovieViewer_PictureSetup();\n"),
        # drawn once in each frame of the game, until the next picture's time has come
        ("            MovieViewer_FrameOutWithMessage();\n            n = *(s32 *)(_movm_D_0030DDF0->p5059C + 8);\n",
         "            n = *(s32 *)(_movm_D_0030DDF0->p5059C + 8);\n"),
        ("                        audioStop(_movm_D_0030DDF0);\n                        movie_wait();\n",
         "                        audioStop(_movm_D_0030DDF0);\n                        MovieViewer_FrameOutWithMessage();\n                        movie_wait();\n"),
        ("                audioStop(_movm_D_0030DDF0);\n                movie_wait();\n                while ((_movm_D_0030DDF0->w505C0 & 0x40) != 0) {\n",
         "                audioStop(_movm_D_0030DDF0);\n                MovieViewer_FrameOutWithMessage();\n                movie_wait();\n"
         "                while ((_movm_D_0030DDF0->w505C0 & 0x40) != 0) {\n"),
        ("                AudioStartOnce(_movm_D_0030DDF0);\n                movie_wait();\n",
         "                AudioStartOnce(_movm_D_0030DDF0);\n"
         "                while (!movie_due(_movm_D_0030DDF0->w50528) && (_movm_D_0030DDF0->w505C0 & 0x4048) == 0) {\n"
         "                    MovieViewer_FrameOutWithMessage();\n                    movie_wait();\n                }\n"),
        ("#ifndef FFX_TARGET_JP\n    if (FFXGetVideoMode() != 0) {\n        while ((TkGetGsRegisterCSR() & 0x2000) == 0) {\n"
         "            TkSyncV(0);\n        }\n    }\n#endif\n    IPU_CTRL = 0x40000000;\n    MovieSetFrameOutFlag();\n"
         "    SaCallOnStack(g_MovieDecodeWork->decoderStack, sizeof(g_MovieDecodeWork->decoderStack), MovieViewer_FrameOut, 0);\n",
         "    MovieSetFrameOutFlag();\n    movie_draw();\n"),
        # movies on textures. The renderer may read an upload one frame later: two places for the pixels
        ("    u32 frame;\n\n    buf_idx = 0;\n", "    u32 frame;\n    IpuStream movie;\n    int second = size * 2 <= sizeof(arg->pixels) ? size : 0;\n\n    buf_idx = 0;\n"),
        ("(uptr)arg->displayTags[1], (uptr)arg, psm,", "(uptr)arg->displayTags[1], (uptr)arg + second, psm,"),
        ("        GsRefTags((uptr)arg->inputTags, (uptr)data, p->bytes);\n", ""),
        ("        IpuToDmaStartChain((sptr)arg->inputTags);\n", "        movie = (IpuStream){ data, p->bytes, ipu_ctrl | 0x1200000, 0 };\n"),
        ("            IPU_CMD = (arg->output16 << 27) | 0x10000000 | (dither << 26) | 0x10000;\n            frame++;\n            loadImage(arg, size);\n",
         "            frame++;\n"),
        ("            if (frame < p->frames) {\n                IPU_CMD = 0x40000020;\n            }\n            sceGsSyncPath(0, 0);\n"
         "            if (arg->flags & 0x400) {\n"
         "                EE_PROTO(void (*)(s32 *), Sg_GetDBuffDC)(&buf_idx); /* no result is reserved here, other callers use it */\n"
         "                buf_idx = (buf_idx + 1) & 1;\n            }\n            GsGifDmaStartChain((sptr)arg->displayTags[buf_idx]);\n",
         "            if (arg->flags & 0x400) { /* the background of the picture */\n"
         "                movie_background(&movie, frame - 1, g_MovIntraQuantMatrix, w, h, arg->pixels);\n            } else {\n"
         "                movie_tiles(&movie, g_MovIntraQuantMatrix, w, h, arg->output16 ? IPU_RGB16 : IPU_RGB32, arg->pixels + buf_idx * second);\n"
         "                GsGifDmaStartChain((sptr)arg->displayTags[buf_idx]);\n                movie.pos += 32;\n            }\n"),
        ("    exit:\n        sceGsSyncPath(0, 0);\n        arg->stop = 0;\n", "    exit:\n        movie_background_end();\n        arg->stop = 0;\n"),
        ("    MovieChunk *p;\n    int w;\n    int h;\n    int size;\n", "    MovieChunk *p;\n    int w;\n    int h;\n    int size;\n    IpuStream movie;\n    u8 *pixels;\n"),
        ("        GsRefTags((uptr)arg->state.inputTags, (uptr)data, p->bytes);\n", ""),
        ("        IpuToDmaStartChain((sptr)arg->state.inputTags);\n", "        movie = (IpuStream){ data, p->bytes, ipu_ctrl | 0x1200000, 0 };\n"),
        ("                IPU_CMD = 0x10010000;\n                frame++;\n                loadImage(arg, size);\n                task_wait(1);\n"
         "                if (frame < p->frames) {\n                    IPU_CMD = 0x40000020;\n                }\n                sceGsSyncPath(0, 0);\n",
         "                frame++;\n                task_wait(1);\n"
         "                pixels = arg->state.pixels + (size * 2 <= sizeof(arg->state.pixels) ? (arg->state.frame & 1) * size : 0);\n"
         "                movie_tiles(&movie, g_MovIntraQuantMatrix, w, h, IPU_RGB32, pixels);\n                movie.pos += 32;\n"
         "                MovieViewer_TiledUpload((uptr)arg->state.displayTags, (uptr)pixels, 0x400, w, h, 0x3400, SCE_GS_PSMCT32, 0);\n"),
    ],
    # a step that is not drawn (src/pace.h): textures, palettes and animations go on, figures and nodes of the map stay out
    # something reads a figure's vertices: the CPU makes them, now and in the next pictures (port_figure.c)
    "src/game/chr/ch_func_model.c": [
        ("sptr Ch_ModelGetNromPtr(Chr *chr, s32 i)\n{\n", "void port_lend(Chr *chr);\n\nsptr Ch_ModelGetNromPtr(Chr *chr, s32 i)\n{\n    port_lend(chr);\n"),
        ("sptr Ch_ModelGetVtexPtr(Chr *chr, s32 i)\n{\n", "sptr Ch_ModelGetVtexPtr(Chr *chr, s32 i)\n{\n    port_lend(chr);\n"),
    ],
    "include/ffx/mdc_model.h": [
        ("static inline struct OmdH *mdcModel(const MdcModelEntry *entry)\n{\n",
         "void port_lent(const u8 *packet);\n\nstatic inline struct OmdH *mdcModel(const MdcModelEntry *entry)\n{\n    port_lent(entry->pkt);\n"),
    ],
    "src/game/chr/ch_draw.c": [
        ("    entry = &chr->ents[index];\n    sg_setvtex_and_normal(", "    port_lend(chr);\n    entry = &chr->ents[index];\n    sg_setvtex_and_normal("),
        ("void Ch_ModelCreateEffectPacket(Chr *chr, s32 index, sptr value)\n{\n", "void port_lend(Chr *chr);\n\nvoid Ch_ModelCreateEffectPacket(Chr *chr, s32 index, sptr value)\n{\n"),
        # game/src/game/chr/port_figure.c draws a figure and gives its textures to the renderer: no packets
        ("QwPkt *Ch_TextureUploadDynamic(Chr *chr, QwPkt *pkt)\n{\n", "QwPkt *Ch_TextureUploadDynamic(Chr *chr, QwPkt *pkt);\n#if 0\n"
         "QwPkt *Ch_TextureUploadDynamic(Chr *chr, QwPkt *pkt)\n{\n"),
        ("s8 Ch_TextureGetFixedUploaded(void)\n{\n", "#endif\n\ns8 Ch_TextureGetFixedUploaded(void)\n{\n"),
        ("            g_ChrTexDynBase = g_ChrTexDynCursor = 0x3C00;\n", "            Ch_TextureUploadBegin();\n            g_ChrTexDynBase = g_ChrTexDynCursor = 0x3C00;\n"),
        ("void Ch_DrawSetPacketParams(Chr *chr, void *unused)\n{\n", "void Ch_DrawSetPacketParams(Chr *chr, void *unused);\n#if 0\n"
         "void Ch_DrawSetPacketParams(Chr *chr, void *unused)\n{\n"),
        ("void Sg_DbColor8(s32 a);\nvoid Sg_DbVertex", "#endif\n\nvoid Sg_DbColor8(s32 a);\nvoid Sg_DbVertex"),
        ("void Ch_DrawMain(void)\n{\n", "extern int gfx_skip;\ns32 chr_hidden(Chr *chr); /* the picture shows nothing of it */\nvoid port_cloth(Chr *chr);\nvoid Ch_TextureUploadBegin(void);\nvoid prof_in(void);\nvoid prof_out(int part);\n\n"
         "void Ch_DrawMain(void)\n{\n"),
        ("            Apply_Envelope(p);\n            Sg_ClothStep(p);\n",
         "            if ((!gfx_skip && !chr_hidden(p)) || (FLAGS_BIT(p, 21) && FLAGS_BIT(p, 22))) { /* clothes and hair hang on the vertices */\n"
         "                prof_in();\n                Apply_Envelope(p);\n                prof_out(27);\n            }\n            prof_in();\n            port_cloth(p);\n            prof_out(28);\n"),
        ("s32 Ch_CullByDistance(Chr *chr)\n{\n", "s32 port_sight(Chr *chr); /* too far away, by the player's settings */\nint freecam_eye(float *at); /* src/freecam.c */\n\ns32 Ch_CullByDistance(Chr *chr)\n{\n"),
        ("            chr->hideFlags |= 0x20;\n            return 1;\n        }\n    }\n", "            chr->hideFlags |= 0x20;\n            return 1;\n        }\n    }\n    if (port_sight(chr)) {\n        chr->hideFlags |= 0x20;\n        return 1;\n    }\n"),
        ("    MsCameraGetPosNow(1, &cam.x);\n    v.x -= cam.x;", "    MsCameraGetPosNow(1, &cam.x);\n    free = freecam_eye(&cam.x);\n    v.x -= cam.x;"),
        ("    s32 out[4];\n    float d;\n    s32 r;\n\n    chr->hideFlags &= 0xD7;", "    s32 out[4];\n    float d;\n    s32 r, free;\n\n    chr->hideFlags &= 0xD7;"),
        ("        if (chr->clipZ < d) {", "        if (chr->clipZ < d && !free) {"),
        ("        if (count != 0) {\n            qsort(", "        if (count != 0 && !gfx_skip) {\n            qsort("),
    ],
    # the developers' message box: only the log gets it, and the game goes on where it did after a button
    "src/game/yi/yiPrint.c": [
        ("  HOST_ONLY(va_end(ap);)\n  printf(g_YiAssertMsgEndStr);\n",
         "  HOST_ONLY(va_end(ap);)\n  printf(g_YiAssertMsgEndStr);\n  if (cont != 0) {\n    return;\n  }\n"),
    ],
    "src/game/yi/yiRender.c": [
        ("(u64)col[0] | ((u64)col[1] << 8) | ((u64)col[2] << 16)", "(u32)(int)col[0] | (u32)(int)col[1] << 8 | (u32)(int)col[2] << 16"), # 0 to 255: no doubles
        ("void yiRender_draw(void *p, int v)\n{\n", "extern int gfx_skip;\nvoid *port_map_frame(YiRenderWork *s, int group, u32 *quadwords); /* port_map_stream.c */\n\nvoid yiRender_draw(void *p, int v)\n{\n"),
        ("                    r778_ref(s, s->grp[i].frames[s->grp[i].frame].packet, s->grp[i].frames[s->grp[i].frame].qwc);\n", "                    u32 quadwords;\n                    void *const picture = port_map_frame(s, i, &quadwords);\n\n                    r778_ref(s, picture, quadwords);\n"),
        ("    s->chainEnd = s->chain;\n    sceVu0MulMatrix(m50, s->screenMatrix.m, s->cameraMatrix.m);\n",
         "    s->chainEnd = s->chain;\n    if (gfx_skip) {\n        return;\n    }\n    sceVu0MulMatrix(m50, s->screenMatrix.m, s->cameraMatrix.m);\n"),
        # what the picture shows of the map's objects: game/src/game/yi/port_map.c
        ("void yiRender_setfrustum(float a, float b)\n{\n", "void port_map_objects(YiRenderWork *s, int v, u32 *constants);\n#define sqrt(x) __builtin_sqrtf(x)\n\nvoid yiRender_setfrustum(float a, float b)\n{\n"),
        # by what MsSetScreen gives the cameras: 0.8 * WIDE_VIEW, 0.8 * 14 / 15. The original left out what a television hides at the top and at the bottom
        ("((b * 3.0f + 512.0f) / 1.6f) / a;", "((b * 3.0f + 512.0f) * 1.02f / (1.6f * WIDE_VIEW)) / a;"),
        ("((b * 3.0f + 416.0f) / 1.6f) / a;", "((b * 3.0f + 416.0f) * 1.02f / (1.6f * 14.0f / 15.0f)) / a;"),
        ("    tail = 0;\n    head = 0;\n    zmin = 3.402823466e+38f;\n", "    yiRender_sendTagsToMFIFO(s);\n    s->chainCount = 0;\n    s->chainEnd = s->chain;\n"
         "    port_map_objects(s, v, prm);\n#if 0\n    tail = 0;\n    head = 0;\n    zmin = 3.402823466e+38f;\n"),
        ("    yiRender_addZbufTest2(s);\n    r778_pkt(s, g_YiVifFlushEndPacket);\n", "#endif\n    yiRender_addZbufTest2(s);\n    r778_pkt(s, g_YiVifFlushEndPacket);\n"),
    ],
    "src/game/sa/sa_task.c": [
        ("void sa_task_delete_in_group(int n)\n{\n", "void movie_background_end(void);\n\nvoid sa_task_delete_in_group(int n)\n{\n"),
        ("    SaTaskGroup *task = slot->group;\n", "    SaTaskGroup *task = slot->group;\n\n    movie_background_end(); /* a task may leave its decoder at work */\n"),
    ],
    # the light of a lamp on the characters: squares are not worth a pow with doubles
    "src/game/chr/ch_draw_light.c": [
        ("            if (pl->attenuation != 0.0f) {\n", "            if (pl->attenuation == 2.0f) {\n                att = 1.0f - att / pl->radius;\n                att = 1.0f - att * att;\n"
         "            } else if (pl->attenuation != 0.0f) {\n"),
    ],
    "src/game/movie/movie_upload.c": [
        # game/src/game/chr/port_figure.c gives them to the renderer
        ("u32 *setLoadImageTagsTexAnim(u32 *tag, u32 *data, u32 x, u32 y, int w, int h, int tbw, u32 tbp)\n{\n", "#if 0\n"
         "u32 *setLoadImageTagsTexAnim(u32 *tag, u32 *data, u32 x, u32 y, int w, int h, int tbw, u32 tbp)\n{\n"),
        ("void GsPackTag(u64 *p, u32 a, u32 b, u32 c)\n{\n", "#endif\n\nvoid GsPackTag(u64 *p, u32 a, u32 b, u32 c)\n{\n"),
        ("    *(volatile int *)EE_HW(0x1000A000) = 0x105; /* volatile: DMA D2_CHCR (GIF) (HW MMIO) */\n", "    eeGifChain();\n"),
        ("(u8 *)(tag | 0x20000000)", "(u8 *)tag"),
        ("(u64 *)(tag_addr | 0x20000000U)", "(u64 *)tag_addr"),
    ],
    # hotkeys, soft reset and boosters (game/src/game/port_keys.c)
    # the International disc's language is an option of the port (port_language.c)
    "src/game/battle/ms_save.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("void MsSetSaveConfigEnglish(int on) {\n    int lang = FFXGetLang();\n",
         "void MsSetSaveConfigEnglish(int on) {\n    int lang = FFXGetLang();\n\n#ifdef FFX_TARGET_JP_INTL\n    on = port_english;\n#endif\n"),
    ],
    "src/game/atel/atel_cmd_config.c": [
        ("    if (on != TkGetSaveConfigEnglish()) {\n        op->args.v0 = LANGUAGE_SWAP_PENDING;\n", "    if (0) { /* the option has decided */\n        op->args.v0 = LANGUAGE_SWAP_PENDING;\n"),
    ],
    # PSP and Memory Stick instead of PlayStation 2 and memory card (port_words.c)
    "src/game/atel/atel_text.c": [
        ("#include \"common.h\"\n", "#include \"common.h\"\n#include \"ffx/types.h\"\n\nu8 *port_words(u8 *text);\n"),
        ("        text = g_AtelEmptyMessage;\n    }\n    return text;\n",
         "        text = g_AtelEmptyMessage;\n    }\n    return (char *)port_words(text);\n"),
    ],
    "src/game/battle/ms_menu.c": [
        ("u8 *MsMenuGetText(int kind, int id, int hira)\n{\n", "u8 *port_words(u8 *text);\n\nu8 *MsMenuGetText(int kind, int id, int hira)\n{\n"),
        ("    return res;\n}\n\nu8 *MsMenuGetHelp(int kind", "    return kind == 3 || kind == 16 || kind == 0 ? port_words(res) : res; /* 0: battle, Lulu */\n}\n\nu8 *MsMenuGetHelp(int kind"),
    ],
    # the figures of the place may have to wait until the result is closed (port_store.c)
    "src/game/menu/tk/tk_result.c": [
        ("static inline void TkBtlEnd_Step(s32 *state, int step, int pad, int rep, int trg)\n{\n",
         "extern int port_figures_waiting;\n\nstatic inline void TkBtlEnd_Step(s32 *state, int step, int pad, int rep, int trg)\n{\n"),
        ("        if (AtelCheckMenuOtakaraFlag() == 0) {\n", "        if (AtelCheckMenuOtakaraFlag() == 0 || port_figures_waiting) {\n"),
    ],
    "src/game/atel/atel_battle.c": [
        # the place's map and figures wait, if the result of the battle has their memory (port_store.c)
        ("int Atel_BattleEndMapStep(s32 *state)\n{\n", "int port_figures_wait(void);\n\nint Atel_BattleEndMapStep(s32 *state)\n{\n"),
        ("        ATEL_TRACE(g_AtelTraceReadFieldTex, TkGetNowEventJumpMapNo());\n", "        if (port_figures_wait()) {\n            break;\n        }\n        ATEL_TRACE(g_AtelTraceReadFieldTex, TkGetNowEventJumpMapNo());\n"),
        ("int Atel_ChrRegCallback(s32 *st)\n{\n    int ret;\n    EvGameState *saved = AtelChangeCurrentCtrl(ATEL_EVENT_CTRL);\n\n",
         "int Atel_ChrRegCallback(s32 *st)\n{\n    int ret;\n    EvGameState *saved;\n\n    if (port_figures_wait()) {\n        return 0;\n    }\n    saved = AtelChangeCurrentCtrl(ATEL_EVENT_CTRL);\n"),
        ("#include \"ffx/atel_expansion.h\"\n", "#include \"ffx/atel_expansion.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("int TkCheckSoftWareReset(void)\n{\n"
         "    enum { RESET_BUTTONS = OP_PAD_SELECT | OP_PAD_START | OP_PAD_L1 | OP_PAD_R1 | OP_PAD_L2 | OP_PAD_R2 };\n    int ret = 1;\n"
         "    int i;\n\n#ifndef FFX_TARGET_JP\n",
         "int TkCheckSoftWareReset(void)\n{\n"
         "    enum { RESET_BUTTONS = OP_PAD_SELECT | OP_PAD_START | OP_PAD_L1 | OP_PAD_R1 | OP_PAD_L2 | OP_PAD_R2 };\n    int ret = 1;\n"
         "    int i;\n\n    if (port_reset) {\n        return 1;\n    }\n#ifndef FFX_TARGET_JP\n"),
        # game/src/game/chr/port_memory.c: the last character is as before the battle
        ("        g_AtelCurCtrlWork->ucRecoveryFrames = 3;\n        ret = 1;\n", "        g_AtelCurCtrlWork->ucRecoveryFrames = 3;\n        port_copies_free();\n        ret = 1;\n"),
        ("Chr *Ch_WorkSwap(Chr *pool);\n", "Chr *Ch_WorkSwap(Chr *pool);\nvoid port_copies_free(void);\nint port_actor_left(int i); /* port_leave.c */\n"),
        ("        w->flags34.w &= ~ATEL_ACTOR_BATTLE_RESUMED;\n        if (w->bindingType != ATEL_BIND_CHARACTER) {\n", "        w->flags34.w &= ~ATEL_ACTOR_BATTLE_RESUMED;\n        if (w->bindingType != ATEL_BIND_CHARACTER || port_actor_left(i)) {\n"),
        ("    AtelSetEventJumpNoFade(0x17, 0);\n", "    port_reset_done();\n    AtelSetEventJumpNoFade(0x17, 0);\n"),
    ],
    "src/game/battle/ms_battle.c": [
        ("void MsBattleExe(int flag, int field, int enc, int grp)\n{", "void port_actors_leave(void); /* port_leave.c */\nvoid port_battle_effects(void); /* ms_effect_common.c */\nvoid port_store_leave(void);\nvoid port_store_left(void);\nvoid port_store_back(void);\n\nvoid MsBattleExe(int flag, int field, int enc, int grp)\n{"),
        ("        MsBtlChrGetMem();\n        MsBtlGetItemMem();\n        MsNumberGetMem();\n", "        port_actors_leave();\n        port_battle_effects();\n        MsBtlChrGetMem();\n        MsBtlGetItemMem();\n        MsNumberGetMem();\n        port_store_left();\n"),
        # the monsters' commands: with little memory only in battles
        ("extern s32 g_MsVideoMode;\n", "extern s32 g_MsVideoMode;\nint host_small(void);\nvoid port_monster_commands(int on);\n"),
        ("int MsBattlePreloadMenuText(int idx) {\n",
         "void port_monster_commands(int on)\n{\n    int i;\n\n    if (!host_small()) {\n        return;\n    }\n    if (on && btl.monsterCommand2Table == 0) {\n        s_monsters = 1;\n        for (i = 4; i < 6; i++) {\n"
         "            Kernel_LoadTables(i);\n            GetCD()->f8(0);\n        }\n        s_monsters = 0;\n    } else if (!on && btl.monsterCommand2Table != 0) {\n        user_free(btl.monsterCommand1Table, 5);\n"
         "        user_free(btl.monsterCommand2Table, 5);\n        btl.monsterCommand1Table = btl.monsterCommand2Table = 0;\n    }\n}\n\nint MsBattlePreloadMenuText(int idx) {\n"),
        ("int Kernel_LoadTables(int which) {\n", "static int s_monsters;\n\nint Kernel_LoadTables(int which) {\n"),
        ("    case 4:\n        id = MsGetFileSize(13, 7, 19);\n", "    case 4:\n        if (host_small() && !s_monsters) {\n            break;\n        }\n        id = MsGetFileSize(13, 7, 19);\n"),
        ("    case 5:\n        id = MsGetFileSize(13, 7, 20);\n", "    case 5:\n        if (host_small() && !s_monsters) {\n            break;\n        }\n        id = MsGetFileSize(13, 7, 20);\n"),
        ("    user_free(btl.monsterCommand1Table, 5);\n    user_free(btl.monsterCommand2Table, 5);\n", "    port_monster_commands(0);\n    if (!host_small()) {\n        user_free(btl.monsterCommand1Table, 5);\n        user_free(btl.monsterCommand2Table, 5);\n    }\n"),
        ("    MsEventEffectFree();\n    btl.encountRequest = 0;\n", "    MsEventEffectFree();\n    port_store_leave(); /* effects need that memory */\n    btl.encountRequest = 0;\n"),
        ("void MsBtlBridgeBtl2Event(void) {\n    int flag;", "void port_store_back(void);\n\nvoid MsBtlBridgeBtl2Event(void) {\n    int flag;"),
        ("    for (i = 0; i < 0x1F; i++) {\n        MsStatusEffectClear(i);\n    }\n    for (i = 0; i < 0x5D; i++) {\n        tmp = MsGetChr(i);\n        handle = tmp->chr;\n",
         "    port_monster_commands(0);\n    port_store_back();\n    for (i = 0; i < 0x1F; i++) {\n        MsStatusEffectClear(i);\n    }\n    for (i = 0; i < 0x5D; i++) {\n        tmp = MsGetChr(i);\n        handle = tmp->chr;\n"),
        ("#ifdef FFX_BTL_US\n    g_MsBattleDataLang = 0;\n#else\n    g_MsBattleDataLang = MsGetSaveConfigEnglish();\n#endif\n",
         "    MsSetSaveConfigEnglish(0); /* the option decides */\n    g_MsBattleDataLang = MsGetSaveConfigEnglish();\n"),
        ("    int step;\n\n    if (btl.encountRequest == 2) {\n        return 0;\n    }\n", "    int step;\n\n    if (btl.encountRequest == 2 || boost_encounters == 1) {\n"
         "        return 0;\n    }\n    dt *= boost_encounters == 2 ? 2.0f : 1.0f;\n"),
        ("int MsBattleEncountExe(int field_id, int enc, float dt)\n{\n", "extern int boost_encounters;\n\nint MsBattleEncountExe(int field_id, int enc, float dt)\n{\n"),
    ],
    "src/game/battle/ms_damage_info.c": [
        ("    return MsGetExcelData(a & 0xFFF, g_MsRomMonCommand1Table, pos);\n", "    port_monster_commands(1);\n    return MsGetExcelData(a & 0xFFF, g_MsRomMonCommand1Table, pos);\n"),
        ("    return MsGetExcelData(a & 0xFFF, g_KernelMonMagic2, pos);\n", "    port_monster_commands(1);\n    return MsGetExcelData(a & 0xFFF, g_KernelMonMagic2, pos);\n"),
        ("BattleActionData *MsGetRomMonCommand1(int a, u8 **pos) {\n", "void port_monster_commands(int on); /* ms_battle.c */\n\nBattleActionData *MsGetRomMonCommand1(int a, u8 **pos) {\n"),
    ],
    "src/game/battle/ms_battle_loop.c": [
        ("#include \"ffx/battle_excel.h\"\n", "#include \"ffx/battle_excel.h\"\n#include \"ffx/port_keys.h\"\n"),
        ("                cue->cueState = BTL_CUE_RUNNING;\n                c->inputCueIndex = 0;\n",
         "                cue->cueState = BTL_CUE_RUNNING;\n                port_turn();\n                c->inputCueIndex = 0;\n"),
        ("    MsOrderInit();\n    for (i = 0; i < BTL_CHR_MAX; i++) {\n        c = MsGetChr(i);\n",
         "    MsOrderInit();\n    for (i = 0; i < BTL_CHR_MAX; i++) {\n        c = MsGetChr(i);\n        if (port_cheat_on(CHEAT_TURN, i) && c->actionOn != 0) {\n            c->params.ctb = 0;\n        }\n"),
        ("                if (need_menu != 0) {\n                    if (MsCheckAutoInput(id, c) == 0 || btl.autoOff != 0) {\n",
         "                if (need_menu != 0 && boost_auto && id < 18) {\n                    MsSetBerserkCommand(id, c, &ent, cue->sub, 0);\n                    need_menu = 0;\n                }\n"
         "                if (need_menu != 0) {\n                    if (MsCheckAutoInput(id, c) == 0 || btl.autoOff != 0) {\n"),
    ],
    "src/game/atel/atel_cmd_voice.c": [
        ("    if (TkSndIsStandbyVoice() != 0) {\n        ATEL_TRACE(g_AtelTraceVoiceAlreadyStandby);",
         "    if (TkSndIsStandbyVoice() != 0 || port_skipping) {\n        ATEL_TRACE(g_AtelTraceVoiceAlreadyStandby);"),
        ("int Native_00d6_VoiceStart_Poll(Actor *a, AtelOpState *op)\n{\n    int r = 0;\n    SysVt *cd = GetCD();\n"
         "    int v = SndSqsIopSoundSystemStatus();\n\n#ifdef FFX_TARGET_JP\n"
         "    if (!(v & 0x10000) && cd->f8(1) == 0 && TkSndReportStatus() == 0 && MovieIsActive() == 0) {\n"
         "        r = ATEL_POLL_DONE | ATEL_POLL_CONTINUE;\n    }\n#else\n",
         "int Native_00d6_VoiceStart_Poll(Actor *a, AtelOpState *op)\n{\n    int r = 0;\n    SysVt *cd = GetCD();\n"
         "    int v = SndSqsIopSoundSystemStatus();\n\n    if (port_skipping) {\n        return ATEL_POLL_DONE | ATEL_POLL_CONTINUE;\n    }\n"
         "#ifdef FFX_TARGET_JP\n    if (!(v & 0x10000) && cd->f8(1) == 0 && TkSndReportStatus() == 0 && MovieIsActive() == 0) {\n"
         "        r = ATEL_POLL_DONE | ATEL_POLL_CONTINUE;\n    }\n#else\n"),
        ("    s32 v = AtelGetVoicePan();\n\n", "    s32 v = AtelGetVoicePan();\n\n    if (port_skipping) {\n        return 0;\n    }\n"),
        ("void Native_00d5_VoiceStandby(Actor *a,", "extern volatile int port_skipping;\n\nvoid Native_00d5_VoiceStandby(Actor *a,"),
    ],
    # half of a room's loading was unpacking (game/include/ffx/port_lz.h)
    "src/game/sa/sa_lz_c.h": [
        ("/* distanceBits: bits of the distance", "#include \"ffx/port_lz.h\"\n\n/* distanceBits: bits of the distance"),
        ("        int code = saLzByte(in);\n        int count;\n", "        int code, count;\n\n        if (port_lz(in, &out, start, distanceBits)) {\n"
         "            return out;\n        }\n        code = saLzByte(in);\n"),
    ],
    # loading goes on when the disc is ready, not once in a vertical blank (game/src/game/port_pace.c)
    "src/game/libmscd.c": [
        # a file that is shorter than the packed one of the disc is there as it is, behind 5 bytes. No file of a disc is like that, and the original loses
        # 5 bytes at the end of the whole sectors; ffxprep makes such ones for PSP_OPTIMIZED.BIN (Optimize.cs)
        ("                memcpy(vrec->buffer.dst, vrec->buffer.dst + 5, aligned);\n", "                __builtin_memmove(vrec->buffer.dst, vrec->buffer.dst + 5, aligned - 5);\n"),
        ("                memcpy(vrec->buffer.dst + aligned, g_CdReadBuffer, len - 5);\n", "                memcpy(vrec->buffer.dst + aligned - 5, g_CdReadBuffer, len);\n"),
        ("void Cd_AllocHddInstallTable(void) {\n", "int host_small(void);\n\nvoid Cd_AllocHddInstallTable(void) {\n    int entries = host_small() ? 1 : 512; /* there is no hard disk */\n\n"),
        ("user_malloc(512 * sizeof(HddInstallEntry), 10, g_CdSrcFileName, 0x203", "user_malloc(entries * sizeof(HddInstallEntry), 10, g_CdSrcFileName, 0x203"),
        ("memset(g_CdHddInstallTable, 0, 512 * sizeof(HddInstallEntry));", "memset(g_CdHddInstallTable, 0, entries * sizeof(HddInstallEntry));"),
        ("        g_CdTaskGroup->enter.fn();\n        TkSyncV(0);\n", "        g_CdTaskGroup->enter.fn();\n        pace_load();\n"),
        ("        dst = p + out_sz - 1;\n        i = 0;\n        if (rem > 0) {\n            do {\n                *dst-- = p[rem - i - 1];\n"
         "                i++;\n            } while (i < rem);\n        }\n        dst++;\n", "        dst = __builtin_memmove(p + out_sz - rem, p, rem);\n"),
        ("        u8 *dst;\n        int i;\n\n        __builtin_memcpy(g_CdReadBuffer, p + rem, 0x1800);", "        u8 *dst;\n\n        __builtin_memcpy(g_CdReadBuffer, p + rem, 0x1800);"),
        ("void MovieCdReadTaskLoop(void)\n{", "void pace_load(void);\n\nvoid MovieCdReadTaskLoop(void)\n{"),
        # a prepared voice does not hold up the other files: the PS2 had one drive for both, a file waited until the voice had been started, and the
        # start of a voice while a file waited was an error that stopped the game. With the speed booster the game comes to that point: the file is
        # read now, and the voice starts after it
        ("    while (TkSndIsRead_thunk() != 0) {\n", "    while (TkSndIsRead_thunk() != 0 && (g_SndStandbyBusy | g_SndDataSendingFlag | g_SndStreamBusyFlags) != 0) {\n"),
        ("            if (TkSndIsStandbyVoice() != 0) {\n"
         "                movie_err(g_CdAssertZeroStr, (char *)g_CdSrcFileName, 0x642 + CD_READ_LINE);\n            }\n            break;\n",
         "            break;\n"),
        ("                if (TkSndIsStandbyVoice() != 0) {\n"
         "                    movie_err(g_CdAssertZeroStr, (char *)g_CdSrcFileName, 0x67E + CD_READ_LINE);\n                }\n"
         "                return 1;\n",
         "                return 1;\n"),
    ],
    "src/game/atel/atel_script.c": [
        # long scripts in pages (port_script.c)
        ("int Math_FacingWithin(", "#include \"port_script.h\"\n\nint Math_FacingWithin("),
        ("int AtelFetchCommandMain(int forceOperand, u8 *pc) {\n    int opcode = pc[0];\n    int operand;\n",
         "int AtelFetchCommandMain(int forceOperand, u8 *at) {\n    const u8 *pc = PORT_SCRIPT_AT(at);\n    int opcode = pc[0];\n    int operand;\n"),
        ("        opcode = *(u8 *)AtelGetBindPC(actor, bind);\n", "        opcode = *PORT_SCRIPT_AT(AtelGetBindPC(actor, bind));\n"),
    ],
    "src/game/atel/atel_event.c": [
        ("    eventData = TkCdReadWithMallocWithMessage(ATEL_EVENT_FILE_GROUP, id * ATEL_FILES_PER_EVENT);\n",
         "    eventData = port_script_event(id * ATEL_FILES_PER_EVENT);\n    if (eventData == 0) {\n        eventData = TkCdReadWithMallocWithMessage(ATEL_EVENT_FILE_GROUP, id * ATEL_FILES_PER_EVENT);\n    }\n"),
        ("    AtelPs2DebugString(g_AtelSetupMsgLoadEvent);\n", "    AtelPs2DebugString(g_AtelSetupMsgLoadEvent);\n    port_store_next();\n"),
        ("    AtelPs2DebugString(g_AtelSetupMsgLoadEventDone);\n", "    AtelPs2DebugString(g_AtelSetupMsgLoadEventDone);\n    port_store_room((u8 *)eventData, Sg_MemGetSize((u8 *)eventData));\n"),
        ("void AtelEventSetUp(int id)\n{", "#include \"port_script.h\"\nvoid port_store_next(void); /* port_store.c */\nvoid port_store_room(const u8 *event, int size);\nint Sg_MemGetSize(u8 *p);\n\nvoid AtelEventSetUp(int id)\n{"),
        ("    if (gs->activeFrames < 3) {\n        on = 0;\n    }\n", "    if (gs->activeFrames < 3 || !boost_map) {\n        on = 0;\n    }\n"),
        ("void AtelDrawSemiTrans(void)\n{\n", "extern int boost_map;\n\nvoid AtelDrawSemiTrans(void)\n{\n"),
    ],
    "src/game/movie/moviefunc.c": [
        ("#include \"ffx/chr_motion_names.h\"\n", "#include \"ffx/chr_motion_names.h\"\n#include \"ffx/menu_work_addr.h\"\nuptr port_movie_memory(void);\n"),
        ("    g_MovieTaskGroup = sa_task_init2(1, (void *)EE_ADDR(0x1B00000), 0);\n", "    g_MovieTaskGroup = sa_task_init2(1, (void *)port_movie_memory(), 0);\n"),
        ("        SaTaskGroup *group = sa_task_init2(1, (void *)EE_ADDR(0x1B00000), 0);\n", "        SaTaskGroup *group = sa_task_init2(1, (void *)port_movie_memory(), 0);\n"),
        ("    MovieGetBuildDateString();\n    printf_write();\n    BREAK();\n", "    host_fatal(\"a check of the game failed: libmscd.c or movie.c, line %d\", line);\n"),
        ("void movie_err(void *a, void *b, int line)\n", "void host_fatal(const char *format, ...) __attribute__((noreturn));\n\nvoid movie_err(void *a, void *b, int line)\n"),
        ("int Native_b003_MovieGetFrame(void)\n{\n#ifdef FFX_TARGET_JP\n    return g_MovieFrameNo;\n#else\n    if (!FFXGetVideoMode()) {\n"
         "        return g_MovieFrameNo;\n    }\n    return g_MovieFrameNo * 30 / 25;\n#endif\n}\n",
         "int port_movie_picture(int number);\n\nint Native_b003_MovieGetFrame(void)\n{\n#ifdef FFX_TARGET_JP\n    return g_MovieFrameNo;\n#else\n"
         "    return port_movie_picture(g_MovieFrameNo) * 30 / 25;\n#endif\n}\n"),
        # a skipped movie ends where the script waits for that, too, and not only where it asks for the picture's number
        ("        if (*p == 0) {\n            if (g_MovieWork->w505C0 & 0x8000) {",
         "        if (*p == 0) {\n            if (port_skipping && g_MovieReady != 0) {\n                MovieSetFlags(8);\n            }\n"
         "            if (g_MovieWork->w505C0 & 0x8000) {"),
        ("    return (g_MovieWork->w505C0 & 0x1000) ? ATEL", "    return port_skipping || (g_MovieWork->w505C0 & 0x1000) ? ATEL"),
        ("int Native_b001_MovieWait_Poll(int a, int *p)\n{", "extern volatile int port_skipping;\n\nint Native_b001_MovieWait_Poll(int a, int *p)\n{"),
        ("void Native_b00b_MovieDestroyWait(void) {", "extern volatile int port_skipping;\n\nvoid Native_b00b_MovieDestroyWait(void) {"),
        ("int Native_b00f_DebugPrint(void) {\n    return g_MovieFrameNo;\n", "int Native_b00f_DebugPrint(void) {\n    return port_movie_picture(g_MovieFrameNo);\n"),
        ("    if (!FFXGetVideoMode()) {\n        return g_MovieFrameNo;\n    }\n", ""),
        ("    if ((tmp >> 7) != 0) {\n        g_MovieDolbyFlag = 1;\n    } else {\n        g_MovieDolbyFlag = 0;\n    }\n",
         "    g_MovieDolbyFlag = 0; /* no digital sound output */\n"),
        # before the game's own work gets its place: a long movie of the HD Remaster needs more
        ("    s0 = sa_task_buff_size_get(1);\n", "    port_movie_memory(); /* the movie file's memory is free */\n    MovieGetCdFileInfo(a0, &v80, &v84);\n    GetCD()->f10(v80);\n    movie_file_begin(a0, GetCD()->f04(v84 + 1));\n    s0 = sa_task_buff_size_get(1);\n"),
        ("    g_MovieWorkBase = 0;\n    if (D_0058FE68 != 0) {\n", "    movie_close();\n    g_MovieWorkBase = 0;\n    if (D_0058FE68 != 0) {\n"),
        ("buf + EE_ADDR(0x1B00000)", "buf + (sptr)g_MovieTaskGroup"),
        ("base += EE_ADDR(0x1B00000);", "base += (sptr)group;"),
        ("s0 += EE_ADDR(0x1B00000);", "s0 += (sptr)g_MovieTaskGroup;"),
    ],
}

import patches_wide
for file, changes in patches_wide.PATCHES.items():
    PATCHES.setdefault(file, []).extend(changes)
