/* The calls of vu0_test.c: CASE(name, how many numbers of the output count, code), WHOLE the same for
 * whole numbers that may be one step apart. in and bits are the inputs, o is the output. */

/* include/vu0_math.h */
CASE(div, 4, OF(0) = vu0m_div(F(0), F(1)); OF(1) = vu0m_div(1.0f, F(2)); OF(2) = vu0m_div(F(3), 0.0f); OF(3) = vu0m_div(-1.0f, -0.0f);)
CASE(clamp, 1, OF(0) = vu0m_clamp(F(0) * F(1));)
CASE(sqrt, 1, OF(0) = vu0m_sqrt(F(0));)
CASE(ftoi, 1, OF(0) = vu0m_ftoi(F(0));)
CASE(addv, 8, *O(0) = vu0m_addv(*I(0), *I(1), 4); *O(1) = vu0m_addv(*I(2), *I(3), 2);)
CASE(subv, 8, *O(0) = vu0m_subv(*I(0), *I(1), 4); *O(1) = vu0m_subv(*I(2), *I(3), 3);)
CASE(mulv, 8, *O(0) = vu0m_mulv(*I(0), *I(1), 4); *O(1) = vu0m_mulv(*I(2), *I(3), 1);)
CASE(scalev, 8, *O(0) = vu0m_scalev(*I(0), F(4), 4); *O(1) = vu0m_scalev(*I(2), F(5), 3);)
CASE(dot3v, 1, OF(0) = vu0m_dot3v(*I(0), *I(1));)
CASE(len3v, 1, OF(0) = vu0m_len3v(*I(0));)
CASE(xform, 4, *O(0) = vu0m_xform(I(0), F(16), F(17), F(18), F(19));)
CASE(ftoiv, 12, Vu0Vec v = vu0m_ftoiv(*I(0), 0, 4); INTS(0, &v, 4); v = vu0m_ftoiv(*I(1), 4, 3); INTS(4, &v, 3); OF(7) = v.f[3];
     v = vu0m_ftoiv(*I(2), 12, 2); INTS(8, &v, 2); OF(10) = v.f[2]; OF(11) = v.f[3];)
CASE(itofv, 8, const Vu0Vec *b = (const Vu0Vec *)bits; *O(0) = vu0m_itofv(b[0], 0, 4); *O(1) = vu0m_itofv(b[1], 12, 3); OF(7) = 0;)
CASE(crossv, 4, *O(0) = vu0m_crossv(*I(0), *I(1));)
CASE(load4, 16, vu0m_load4(O(0), I(0));)
CASE(copy, 4, vu0m_copy(O(0), I(0));)
CASE(zero, 24, vu0m_zero(O(0), 16); vu0m_zero(O(1), 64); vu0m_zero(O(5), 8);)
CASE(unit_w, 4, vu0m_unit_w(O(0));)
CASE(add, 12, vu0m_add(O(0), I(0), I(1), 4); vu0m_add(O(1), I(0), I(1), 3); vu0m_add(O(2), I(0), I(1), 2);)
CASE(sub, 12, vu0m_sub(O(0), I(0), I(1), 4); vu0m_sub(O(1), I(0), I(1), 3); vu0m_sub(O(2), I(0), I(1), 2);)
CASE(mul, 12, vu0m_mul(O(0), I(0), I(1), 4); vu0m_mul(O(1), I(0), I(1), 3); vu0m_mul(O(2), I(0), I(1), 2);)
CASE(scale, 16, vu0m_scale(O(0), I(0), F(4), 4); vu0m_scale(O(1), I(0), F(5), 3); vu0m_scale(O(2), I(0), F(6), 2); vu0m_scale(O(3), I(0), 0.25f, 4);)
CASE(scale_by_quotient, 4, vu0m_scale(O(0), I(0), vu0m_div(1.0f, F(4)), 4);)
CASE(dot3, 1, OF(0) = vu0m_dot3(I(0), I(1));)
CASE(len3, 1, OF(0) = vu0m_len3(I(0));)
CASE(dist2, 1, OF(0) = vu0m_dist2(I(0), I(1));)
WHOLE(store_ftoi, 8, vu0m_store_ftoi(O(2), I(0), 4); INTS(0, O(2), 4); vu0m_store_ftoi(O(2), I(1), 0); INTS(4, O(2), 4);)
CASE(apply, 4, vu0m_apply(O(0), I(0), I(4));)
CASE(apply_point, 4, vu0m_apply_point(O(0), I(0), I(4));)
CASE(mul_matrix, 16, vu0m_mul_matrix(O(0), I(0), I(4));)
CASE(normalizev, 4, *O(0) = vu0m_normalizev(*I(0));)
CASE(clampv, 8, *O(0) = vu0m_clampv(*I(0), -0.5f, F(4) < -0.5f ? -0.5f : F(4), 4); *O(1) = vu0m_clampv(*I(2), 0.0f, 255.0f, 3);)
WHOLE(pack_color, 4, Vu0Vec v = vu0m_unpack_u8x4(vu0m_pack_color(vu0m_scalev(*I(0), 100.0f, 4))); INTS(0, &v, 4);)
CASE(store3, 8, vu0m_store3(O(0), *I(0)); vu0m_store2(O(1), *I(1));)
CASE(len_xy, 1, OF(0) = vu0m_len_xy(*I(0));)
CASE(diagonal, 24, vu0m_diagonal(O(0), F(0), F(1), F(2)); vu0m_diagonal(O(2), 1.0f, F(3), 1.0f);)

/* include/vu0.h */
CASE(lerp3_256, 4, VU0_LERP3_256(O(0), I(0), I(1), I(2));)
WHOLE(ftoi0_clamp255_sb, 4, u8 b[4]; int k; for (k = 0; k < 4; k++) { float f = F(k) * 100.0f; VU0_FTOI0_CLAMP255_SB(b, k, &f, 0); OF(k) = b[k]; })
WHOLE(abm_ftoi4xy, 4, VU0_ABM_FTOI4XY(O(1), I(0)); INTS(0, O(1), 4);)
CASE(abm_pack_xyz1, 4, VU0_ABM_PACK_XYZ1(O(0), bits);)
CASE(abm_pack_xy_ofs, 4, VU0_ABM_PACK_XY_OFS(O(0), bits, bits + 1);)
CASE(abm_pack_xy_fix12, 4, VU0_ABM_PACK_XY_FIX12(O(0), bits);)
CASE(abm_xform_xy4, 4, vu0m_load4(VF_(28), I(0)); VU0_ABM_XFORM_XY4(O(0), bits);)
WHOLE(morph_s16_point, 3, s16 p[4]; vu0m_morph_s16_point(p, (const s16 *)bits, (const s16 *)bits + 4, (bits[5] & 0xFF) / 256.0f); OF(0) = p[0]; OF(1) = p[1]; OF(2) = p[2];)
CASE(ke_scale_xyz, 4, VU0_KE_SCALE_XYZ(O(0), I(0), F(4));)
CASE(ke_ftoi0_sb4, 4, u8 b[4]; int k; Vu0Vec v; for (k = 0; k < 4; k++) v.f[k] = (bits[k] & 0xFFFF) / 256.0f; VU0_KE_FTOI0_SB4(b, &v); for (k = 0; k < 4; k++) OF(k) = b[k];)
CASE(tail, 23, vu0m_load4(VF_(2), I(0)); vu0m_load4(VF_(6), I(4)); vu0m_load4(VF_(10), I(8)); vu0m_load4(VF_(14), I(12)); vu0m_load4(VF_(26), I(16));
     VU0_TAIL_AXES_POS(I(20)); VU0_TAIL_ROLL_AXES(I(21)); { Vu0Vec b[24]; VU0_TAIL_STORE(b); vu0m_load4(O(0), b + 12); }
     VU0_TAIL_LERP(I(22)); *O(4) = *VF_(29); VU0_TAIL_SEG_LENGTH(O(5)); OF(21) = OF(20); OF(22) = 0;)
CASE(tail_next, 12, vu0m_load4(VF_(26), I(0)); VU0_TAIL_NEXT(I(4)); *O(0) = *VF_(26); *O(1) = *VF_(27); *O(2) = *VF_(28);)
CASE(yir_cull, 8, vu0m_load4(VF_(1), I(0)); YIR_CULL_XFORM(I(4), I(5), I(6), O(0), O(1));)
CASE(yir_length, 4, vu0m_load4(VF_(1), I(0)); YIR_CULL_XFORM(I(4), I(5), I(6), O(0), O(1)); YIR_VF5_LENGTH(O(0)); OF(2) = OF(3) = 0;)
CASE(div_xyz_inplace, 4, *O(0) = *I(0); VU0_DIV_XYZ_INPLACE(O(0), F(4));)
CASE(zero_mat4, 20, MMI_ZERO_MAT4(O(0));)
CASE(weighted_blend, 4, VU0_WEIGHTED_BLEND_XYZ(O(0), I(0), I(1), (bits[0] & 0xFF) / 64.0f, (bits[1] & 0xFF) / 64.0f);)
CASE(apply_basis, 4, vu0_apply_basis_vf4(O(0), I(0), I(4));)
CASE(normalize_step, 8, *O(0) = *I(0); *O(1) = *I(1); vu0_normalize_begin(I(2)); vu0_normalize_length(); vu0_normalize_step(O(1));)
CASE(mul_add_xyz, 4, VU0_MUL_ADD_XYZ_VF10(O(0), I(0), I(1));)
CASE(scale_basis, 12, vu0_scale_basis_vf9(O(0), I(0), I(4));)
CASE(length_xyz_to, 1, vu0_length_xyz_to(O(0), I(0));)
CASE(distance_xyz, 2, VU0_DISTANCE_XYZ_VF9(OF(0), I(0), I(1)); OF(1) = vu0_distance_xyz_gpr(I(2), I(3));)
CASE(normalize_xyz, 5, *O(0) = *I(0); OF(4) = vu0_normalize_xyz_vf8(O(0));)
CASE(clip_flags, 6, int f = vu0m_clip_flags(I(0), I(4)); int k; for (k = 0; k < 6; k++) OF(k) = f >> k & 1;)
CASE(ribbon_basis, 16, vu0_ribbon_basis(I(0), O(0), I(1));)
CASE(unit_matrix, 16, VU0_UNIT_MATRIX_VF4(O(0));)
CASE(translate_matrix, 16, vu0_translate_matrix(O(0), I(0), I(4));)
CASE(mul_matrix33, 16, vu0_mul_matrix33(O(0), I(0), I(4));)
WHOLE(project_point_ftoi4, 3, vu0_project_point_ftoi4(O(1), I(0), I(4)); INTS(0, O(1), 3);)
CASE(normalize_basis, 12, vu0_normalize_basis(O(0), I(0));)
CASE(scale_vec3, 4, vu0_scale_vec3_vf30(O(0), I(0), F(4));)
CASE(direction, 4, vu0_direction(O(0), I(0), I(1));)

/* include/ffx/rc_vu0.h, vu0_lib.h, vu0_sg.h */
CASE(rc_itof0, 4, RC_VEC4_ITOF0(O(0), bits);)
CASE(rc_add, 4, RC_VEC3_ADD_VF31(I(0), I(1)); *O(0) = *VF_(31);)
CASE(lib_normalize, 4, libvu0_normalize(O(0), I(0));)
CASE(lib_transpose, 16, libvu0_transpose(O(0), I(0));)
CASE(lib_inverse_rigid, 16, libvu0_inverse_rigid(O(0), I(0));)
CASE(lib_div, 8, libvu0_div(O(0), I(0), F(4)); libvu0_div_xyz(O(1), I(0), F(5));)
CASE(lib_lerp, 8, libvu0_lerp(O(0), I(0), I(1), F(8)); libvu0_lerp_xyz(O(1), I(0), I(1), F(9));)
CASE(lib_translate, 16, libvu0_translate(O(0), I(0), I(4));)
CASE(lib_copy_matrix, 16, libvu0_copy_matrix(O(0), I(0));)
CASE(lib_itof, 8, libvu0_itof4(O(0), bits); libvu0_itof0(O(1), bits + 4);)
CASE(lib_unit_matrix, 16, libvu0_unit_matrix(O(0));)
CASE(lib_clamp, 4, libvu0_clamp(O(0), I(0), -0.5f, F(4) < -0.5f ? -0.5f : F(4));)
WHOLE(lib_project_point, 6, libvu0_project_point(O(2), I(0), I(4), 0); INTS(0, O(2), 3); libvu0_project_point(O(2), I(0), I(4), 1); INTS(3, O(2), 3);)
WHOLE(lib_project_points, 12, libvu0_project_points(O(3), I(0), I(4), 3, 1); INTS(0, O(3), 3); INTS(4, O(4), 3); INTS(8, O(5), 3); OF(3) = OF(7) = OF(11) = 0;)
CASE(lib_clip_screen3, 1, Vu0Vec v[3]; int k; for (k = 0; k < 12; k++) v[k / 4].f[k % 4] = F(k) * 1500.0f + 2000.0f;
     OF(0) = !libvu0_clip_screen3(&v[0], &v[1], &v[2]);)
CASE(lib_all_outside, 1, Vu0Vec lo = *I(9), hi = *I(10); lo.f[3] = -50.0f; hi.f[3] = 50.0f; OF(0) = libvu0_m_all_outside(&lo, &hi, I(0), I(4), 4) != 0;)
WHOLE(sg_perspective, 9, const u16 index[6] = { 2, 0, 0, 0, 1, 0 }; const u16 *p = index; void *d = O(3); int n = 3; 
     g_SgVtexTable = (sptr)(uptr)I(4); vu0m_load4(VF_(4), I(0)); VU0_SG_PERSPECTIVE_INDEXED(d, p, n, 2);
     INTS(0, O(3), 3); INTS(3, O(4), 3); INTS(6, O(5), 3);)

/* include/ffx/yi_vu0.h */
#define YI_PIXELS() Vu0Vec px[4]; int k; for (k = 0; k < 16; k++) px[k / 4].i[k % 4] = k % 4 == 3 ? 0 : bits[k] & 0xFF; \
    vu0m_load4(VF_(4), I(0)); vu0m_load4(VF_(8), I(4)); vu0m_load4(VF_(12), I(8)); VF_(12)->f[1] = 255.0f;
WHOLE(yi_mul_add, 16, YI_PIXELS() yi_vu0m_mul_add(px, 4); INTS(0, px, 16);)
WHOLE(yi_lut, 3, YI_PIXELS() for (k = 0; k < 256; k++) vu0_data_mem[k].f[0] = k * 0.5f; yi_vu0m_lut(px); INTS(0, px, 3);)
WHOLE(yi_contrast, 16, YI_PIXELS() yi_vu0m_contrast_x4(px); INTS(0, px, 16);)
CASE(yi_triangle, 12, vu0m_load4(VF_(1), I(0)); vu0m_load4(O(0), I(4)); yi_transform_triangle(O(0));)

/* src/game/op/op_vu0.h */
#define BYTES(k, word) do { Vu0Vec _b = vu0m_unpack_u8x4(word); INTS(k, &_b, 4); } while (0)
WHOLE(op_pack_rgba, 4, vu0m_scale(O(1), I(0), 100.0f, 4); BYTES(0, vu0m_pack_rgba(O(1)));)
CASE(op_rgba_to_shade, 4, op_rgba_to_shade((float *)O(0), bits[0]);)
CASE(op_status_shade, 4, OpCharacterStatus s; s.primaryRgba = bits[0]; s.secondaryRgba = bits[1]; op_status_shade((float *)O(0), &s);)
CASE(op_light_from_slot, 8, static ScriptSub t[2]; vu0m_copy(t[0].pos, I(0)); vu0m_copy(t[1].pos, I(1)); vu0m_copy(&t[1].params[0], I(2)); op_light_from_slot(O(0), &t[0], &t[1]);)
CASE(op_light_blend, 8, float limit = 3.0f; u32 b; memcpy(&b, I(5), 4); *O(0) = *I(0); *O(1) = *I(1); op_light_blend_direction(O(0), I(2), F(16), b); memcpy(&b, &limit, 4);
     op_light_blend_color(O(0), I(2), b);)
CASE(opus_motion, 24, vu0m_load4(O(0), I(0)); vu0m_load4(O(4) - 2, I(4) - 2); OPUS_MOTION_LOAD_POSITION(O(0)); OPUS_MOTION_LOAD_VELOCITY(O(0)); VF_(26)->f[0] = F(40);
     { Vu0Vec b[8]; memcpy(b, o, 96); b[4] = *I(8); b[5] = *I(9); OPUS_MOTION_INTEGRATE(b); OPUS_MOTION_STORE_POS(b); memcpy(o, b, 64); *O(4) = b[6]; } *O(5) = *VF_(21);)
CASE(op_fifo_length, 5, Vu0Vec v[2]; v[0] = *I(0); v[1] = *I(1); vu0_regs.vf[28].f[0] = F(8); OP_FIFO_LENGTH_ADD(v, 0, 1); *O(0) = v[1]; OF(4) = vu0_regs.vf[28].f[0];)
CASE(op_grow_box, 7, *VF_(16) = *I(5); *VF_(17) = *I(6); vu0m_grow_box(I(0), I(4)); *O(0) = *VF_(16); *O(1) = *VF_(17); OF(3) = 0;)
CASE(op_bbox, 7, const Vu0Vec *v = I(6); int k = 5; *VF_(16) = *I(4); *VF_(17) = *I(5); OP_MD_BBOX_TRANSFORM_VERTS(I(0), v, k); *O(0) = *VF_(16); *O(1) = *VF_(17); OF(3) = 0;)
CASE(op_flip_directions, 12, vu0m_load4(O(0), I(0)); op_light_flip_directions(O(0));)
WHOLE(op_color_pack, 4, BYTES(0, vu0m_light_color_pack(I(0), 0xFFFFFFFF));)
CASE(op_mirror, 3, Vu0Vec d, save; OP_MIRROR_BEGIN(&d, I(0), I(1), &save); OP_MIRROR_END(O(0), I(0), &d, &save);)

/* src/game/op/opp_vu0.h */
CASE(opp_copy_matrix, 16, OPP_COPY_MATRIX(O(0), I(0));)
WHOLE(opp_pack_color, 4, TestSub s; u32 c; vu0m_scale(&s.params[1], I(0), 100.0f, 4); OPP_PACK_COLOR(c, &s); BYTES(0, c);)
WHOLE(opp_clamp_byte, 2, OF(0) = vu0m_clamp_byte(F(0) * 100.0f); OF(1) = vu0m_clamp_byte(F(1));)
CASE(opp_unpack_color, 4, OPP_UNPACK_COLOR(O(0), bits);)
CASE(opp_color_scaled, 4, Vu0Vec w; OPP_COLOR_SCALED(O(0), &w, bits[0], 0x3C800000);)
CASE(opp_parallel_light, 8, vu0m_parallel_light(I(0), I(1), F(8), F(9), bits[0], O(0), O(1));)
CASE(opp_parallel_light_0, 8, vu0m_parallel_light(I(0), I(1), F(8), 0.0f, bits[0], O(0), O(1));)
CASE(opp_point_light_color, 4, vu0m_point_light_color(bits[0], F(0), O(0));)
CASE(opp_point_light, 8, vu0m_point_light(I(0), F(4), bits[0], O(0), O(1));)
CASE(opp_trail_lerp, 8, TestThread t; OPP_TRAIL_LERP(&t, I(0), I(1), F(8), 0); vu0m_copy(O(0), t.drawMatrix[3]); OPP_TRAIL_LOAD_A(I(0)); OPP_TRAIL_LOAD_B(I(0));
     OPP_TRAIL_LOAD_T(F(9)); OPP_TRAIL_LERP_LOADED(&t); vu0m_copy(O(1), t.drawMatrix[3]);)
CASE(opp_trail_follow, 9, s32 hits = 3; *O(0) = *I(0); *O(1) = *I(1); vu0m_trail_follow(O(0), I(2), F(12), F(13), F(14), &hits); OF(8) = hits;)
WHOLE(opp_trail_ramp, 16, Vu0Vec c; Vu0Vec s; vu0m_trail_color_ramp(&c, &s, bits[0], bits[1], 3 + bits[2] % 20, bits[3] % 3); *O(0) = c; *O(1) = s;
     BYTES(8, vu0m_trail_color_next(&c, &s)); *O(3) = c;)
CASE(opp_trail_ramp_0, 8, vu0m_trail_color_ramp(O(0), O(1), bits[0], bits[1], 0, 0);)
#define ANM_SETUP() TestThread t, e; memcpy(&t, I(0), sizeof t); memcpy(&e, I(12), sizeof e); vu0m_load4(VF_(16), I(24)); vu0m_load4(VF_(28), I(28));
CASE(opp_anm_move, 14, ANM_SETUP() OPP_ANM_LOAD(18, &e, position); vu0m_anm_move(O(0), O(1)); *O(2) = *VF_(16); OF(12) = VF_(17)->f[0]; OF(13) = VF_(17)->f[3]; OF(3) = OF(7) = 0;)
CASE(opp_anm_scale, 8, ANM_SETUP() OPP_ANM_SCALE_KEPT(); OPP_ANM_SCALE_VF27(0x3D800000); *O(0) = *VF_(16); OPP_ANM_ADD_VF30_SCALE(); *O(1) = *VF_(16);)
CASE(opp_anm_polar, 8, ANM_SETUP() OPP_ANM_LOAD_POLAR(&t); OPP_ANM_ADD_VF30_SCALE(); *O(0) = *VF_(16); vu0m_anm_add_lerp(I(33), I(34)); OPP_ANM_SAVE(&t); OPP_ANM_RELOAD(&t); *O(1) = *VF_(16);)
CASE(opp_anm_matrix, 16, static float sines[4096]; int k; for (k = 0; k < 4096; k += 256) sines[k] = (k >> 8) * 0.1f - 0.7f; vu0m_load4(VF_(16), I(24));
     vu0m_anm_matrix(O(0), I(0), I(4), sines, (s16)(bits[0] & 0xFF00), (s16)bits[1]);)

/* src/game/op/opu/opu_vu0.h */
CASE(opu_lerp_scaled, 4, vu0m_lerp_scaled(O(0), I(0), I(1), F(8), F(9));)
CASE(opu_lerp_pos, 4, vu0m_lerp_pos(O(0), I(0), I(1), F(8), F(9), 1.0f / 4096.0f);)
CASE(opu_normalize_basis, 16, vu0m_load4(O(0), I(0)); vu0m_normalize_basis(O(0));)
CASE(opu_velocity, 4, TestSub s; vu0m_copy(s.pos, I(0)); OPU_VELOCITY_FROM_POINT(&s, I(1)); memcpy(O(0), s.velocity[1].xyz, 12);)
CASE(opu_length_xyz, 1, TestThread t; memcpy(&t.result, I(0), 32); OPU_LENGTH_XYZ(&t); OF(0) = t.result.vectors[1].x;)
WHOLE(opu_color, 12, u32 c; TestSub s; vu0m_scale(&s.params[2], I(0), 100.0f, 4); vu0m_color_shade(I(1)); *O(2) = *VF_(31); OPU_COLOR_LOAD_PARAM(&s, 2); OPU_COLOR_PACK(c); BYTES(0, c);
     OPU_COLOR_LOAD_RESULT(&s.params[2]); OPU_COLOR_STORE_UNIT(O(1));)
WHOLE(opu_color_words, 8, TestSub s; Vu0Vec w; u32 c; int k; for (k = 0; k < 4; k++) w.i[k] = bits[k] & 0x1FF; OPU_COLOR_LOAD_WORDS(&w); OPU_COLOR_PACK(c); BYTES(0, c);
     vu0m_scale(&w, I(0), 100.0f, 4); OPU_COLOR_PACK_RESULT(&w, &s); BYTES(4, s.data.draw.color.word);)
CASE(opu_unpack_uv, 4, vu0m_unpack_uv(O(0), bits[0]);)
#define PIECE() static MdcBreakPiece e; int k; for (k = 0; k < 3; k++) vu0m_copy(e.vertices[k], I(k)); vu0m_copy(e.centroid, I(3)); vu0m_load4(VF_(16), I(4)); *VF_(12) = *I(8);
CASE(opu_break_place, 24, PIECE() vu0m_break_place_piece(&e); for (k = 0; k < 3; k++) vu0m_copy(O(k), e.vertices[k]); vu0m_copy(O(3), e.centroid); vu0m_copy(O(4), e.direction); vu0m_copy(O(5), e.rotation);)
CASE(opu_break_move, 3, PIECE() vu0m_copy(e.direction, I(9)); e.distance = F(40); e.verticalOffset = F(41); vu0m_break_move(&e, I(11)); memcpy(O(0), e.centroid, 12);)

/* src/game/battle/ms_vu0.h */
CASE(ms_transform, 4, vu0m_load4(VF_(4), I(0)); *VF_(12) = *I(4); MS_TRANSFORM(13, 12); *O(0) = *VF_(13);)
CASE(ms_direction, 5, ms_load_direction(I(0), I(1), F(8)); ms_normalize(); ms_store_scaled(O(0)); OF(4) = ms_length_xyz();)
CASE(ms_delta, 6, MS_LOAD_DELTA_XYZ(I(0), I(1)); *O(0) = *VF_(4); OF(4) = ms_length_xyz(); OF(5) = ms_length_xz();)
CASE(ms_translation, 16, ms_load_translation(I(0)); ms_store_translation(O(0));)
CASE(ms_project_point, 4, ms_project_point(O(0), I(0), I(4));)
CASE(ms_rotate_matrix, 16, MS_ROTATE_MATRIX_X(O(0), I(0), I(4), I(5)); MS_ROTATE_MATRIX_Y(O(0), O(0), I(6), I(7)); MS_ROTATE_MATRIX_Z(O(0), O(0), I(8), I(9));)
CASE(ms_polar, 4, ms_polar_to_vector(I(0), I(1), F(8)); ms_add_origin(I(3)); *O(0) = *VF_(7);)
CASE(ms_lengths, 6, *VF_(6) = *I(0); ms_sub_origin(I(1)); ms_store_vector_lengths(O(0), O(1));)
CASE(ms_scale_about, 4, ms_scale_load(I(0), I(1)); ms_scale_sub_center(I(2)); ms_scale_store(O(0));)
CASE(ms_div_xyzw, 4, *O(0) = *I(0); ms_div_xyzw(O(0), F(4));)
CASE(ms_cross, 4, ms_cross(O(0), I(0), I(1));)
CASE(ms_look_at, 16, ms_look_at(O(0), I(0), I(1), I(2), I(3), I(4));)
CASE(ms_screen_matrix, 16, ms_screen_matrix(O(0), I(0), I(1), I(2), I(3), I(4), I(5));)

/* src/game/atel/atel_vu0.h, src/game/tk/tk_vu0.h */
CASE(atel_snd, 13, atel_snd_load_camera(I(0)); atel_snd_transform_start(I(4)); { Vu0Vec b = *I(5); atel_snd_transform_end(O(0), &b); *O(1) = b; } atel_snd_blend(I(6), O(2)); atel_snd_distance_xyz();
     { Vu0Vec d; atel_snd_store_distance(&d); OF(12) = d.f[0]; })
CASE(atel_snd_xz, 1, *VF_(24) = *I(0); atel_snd_distance_xz(); atel_snd_store_distance(O(0));)
CASE(tk_spline3, 8, tk_spline3_point(O(0), I(0), I(1)); tk_spline3_tangent(O(1), I(0), I(1));)
CASE(tk_spline4, 8, tk_spline4_point(O(0), I(0), I(1)); tk_spline4_tangent(O(1), I(0), I(1));)
CASE(tk_segment, 2, Vu0Vec d; tk_segment_begin(I(0), I(1), I(2), O(1)); OF(1) = OF(4); tk_segment_parameter(&d); OF(0) = d.f[0];)

/* src/game/abm/abm_vu0.h */
#define ABM_POINTS() Vu0Vec v[4]; Vu0Vec lo = { { 1728.0f, 1792.0f, 0.0f, 0.0f } }; Vu0Vec hi = { { 2368.0f, 2304.0f, 0.0f, 0.0f } }; u64 high = 0x4510000045140000ULL; u32 f; int k; \
    for (k = 0; k < 16; k++) v[k / 4].f[k % 4] = k % 4 == 3 ? F(k) : F(k) * 400.0f + 2000.0f; VU0_ABM_LOAD_LIMITS(&lo, &hi);
CASE(abm_persp_div, 4, VU0_ABM_PERSP_DIV_TO(O(0), I(0), F(4));)
WHOLE(abm_ftoi4_xy, 2, VU0_ABM_FTOI4_XY(O(1), I(0)); INTS(0, O(1), 2);)
CASE(abm_length, 5, u32 l; VU0_ABM_LENGTH_XYZ(l, I(0)); memcpy(O(1), &l, 4); *O(0) = *I(1); VU0_ABM_NORMALIZE_XYZ(l, O(0)); OF(3) = 0;)
CASE(abm_range, 3, ABM_POINTS() VU0_ABM_RANGE_XY(f, &v[0], high); OF(0) = f != 0; VU0_ABM_RANGE_XY4(f, &v[0], &v[1], &v[2], &v[3], high); OF(1) = f != 0; VU0_ABM_CLIP_XY(f, &v[1], high); OF(2) = f != 0;)

/* src/game/particle/ke_vu0.h */
CASE(ke_screen_flags, 2, Vu0Vec p = vu0m_vec(F(0) * 1500.0f + 2000.0f, F(1) * 1500.0f + 2000.0f, 0.0f, F(3) + 2.0f); int f; OF(0) = vu0m_screen_flags(p) != 0;
     KE_PACK_LOAD(&p); KE_CLIP_XY(1, 2, f); OF(1) = f != 0;)
WHOLE(ke_pack, 12, Vu0Vec v; KE_PACK_LOAD(I(0)); KE_PACK_STORE(2, &v); INTS(0, &v, 4); KE_PACK_LOAD_SUM(I(1), I(2)); KE_PACK_SET_ADC(31, 1); KE_PACK_STORE(31, &v); INTS(4, &v, 4);
      KE_PACK_PERSPECTIVE(&v, I(3)); INTS(8, &v, 4);)
CASE(ke_vectors, 24, KE_COPY_XYZ(O(0), I(0)); KE_ADD_XY(O(1), I(0), I(1)); KE_SUB_XY(O(1), O(1), I(2)); KE_ADD_XYZ(O(2), I(0), I(1)); KE_SUB_XYZ(O(3), I(2), I(3)); KE_NORMALIZE_XY(O(4), I(4));
     KE_LENGTH_XY(OF(20), I(5)); KE_LENGTH_XYZ_TO(O(5), I(6)); KE_SQRT_Y(OF(21), I(7)); KE_SCALE_XY(O(1), O(1), F(30));)
CASE(ke_perspective, 5, Vu0Vec m[4]; Vu0Vec p[1]; int f; screen(m, p, 1, in); KE_PERSPECTIVE(f, O(0), m, p); OF(4) = f != 0;)
WHOLE(ke_ribbon, 121, Vu0Vec m[4]; KeThVtx v[7]; Vu0Vec p[7]; KeThCfg cfg; KeStrip s; static Vu0Vec out[31 + 2 * 21]; Vu0Vec tags[3]; Vu0Vec size = vu0m_vec(20.0f + small(F(40)), 15.0f + small(F(41)), 0.0f, 0.0f); int k;
      struct { float f30; } age = { bits[4] % 9 }; screen(m, p, 7, in); for (k = 0; k < 7; k++) { vu0m_copy(v[k].pos, &p[k]); v[k].f1c = (bits[k] & 0xFF) / 256.0f; }
      for (k = 0; k < 8; k++) { cfg.b00[k] = bits[8 + k]; cfg.b10[k] = bits[16 + k]; } for (k = 0; k < 12; k++) tags[k / 4].i[k % 4] = bits[24 + k] & 0xFFFF;
      cfg.f0C = 1.0f + small(F(42)); cfg.f1C = 0.1f; cfg.f30 = 0.5f; cfg.f38 = 0.3f; s.pkt = (KeQw *)out; s.cur = (u8 *)&v[2]; s.stride = sizeof(KeThVtx); s.left = 2;
      KE_STRIP_SETUP(m, &cfg, &size, I(11), tags); KE_STRIP_AGE_COLORS(&age); KE_STRIP_LOAD_FIRST(&v[0]); KE_STRIP_LOAD_SECOND(&v[1]);
      KE_STRIP_START(&s, tags); OF(0) = s.clip != 0; KE_STRIP_BODY(&s, tags); OF(1) = s.left; OF(2) = (u8 *)s.pkt - (u8 *)out; KE_STRIP_END(&s, tags);
      /* all vertices, but only one number of each position from the third point on */
      INTS(4, out, 52); for (k = 0; k < 55 - 13; k++) OF(56 + k) = out[13 + k].i[k & 3]; for (k = 0; k < 13; k++) OF(98 + k) = out[55 + k].i[k & 3]; OF(3) = 0; for (k = 111; k < 121; k++) OF(k) = out[k - 56].i[3];)
WHOLE(ke_haze, 125, Vu0Vec m[4]; Vu0Vec p[1]; HazeSetup h; KeHazeArg a; Vec4 proj[4]; static Vu0Vec out[38]; Vu0Vec pos; int k; int clip; screen(m, p, 1, in); memcpy(&h, bits, sizeof h);
      h.origin[0] = bits[40] & 0x7FFF; h.origin[1] = bits[41] & 0x7FFF; vu0m_copy(a.pos, p); vu0m_scale(a.color, I(6), 100.0f, 4); vu0m_copy(a.offset, I(7)); memcpy(&a.offset[3], &bits[42], 4);
      a.width = 60.0f + small(F(33)); a.height = 50.0f + small(F(34)); proj[0].x = 1.5f + small(F(35)); proj[1].y = 1.2f + small(F(36)); KE_HAZE_SETUP(&h, proj, m, &a); KE_HAZE_DRAW(clip, &a, out, &pos); OF(0) = clip != 0;
      for (k = 1; k < 125; k++) OF(k) = 0; if (!clip) { memcpy(O(1), &pos, 16); for (k = 0; k < 9; k++) { OF(8 + 12 * k) = out[9 + 3 * k].f[0]; OF(9 + 12 * k) = out[9 + 3 * k].f[1];
      INTS(10 + 12 * k, &out[10 + 3 * k], 4); INTS(14 + 12 * k, &out[11 + 3 * k], 4); OF(18 + 12 * k) = memcmp(out, bits, 0x60) != 0; } INTS(116, &out[8], 4); INTS(120, &out[7], 4); })

/* src/game/op/op_md_c.h, src/game/op/op_light_vu0.h: a model of 5 points and 6 normals, vna = the normals of each point */
#define MODEL(shorts) static union { OmdH h; u8 b[0x100]; } omd; OpMdDrawReq req; ModelRenderScratch scr; Vu0Vec m[4]; Vu0Vec p[8]; Vu0Vec pos[4]; static u16 lists[17] = { 0, 1, 2, 3, 4, 5, 2, 0, 1, 1, 2, 0, 1, 3, 2, 4, 5 }; \
    int k; u32 sh[18]; float curve[4] = { 0.4f, 20.0f, 0.0f, 230.0f }; screen(m, p, 5, in); req.matrix = m; for (k = 0; k < 18; k++) sh[k] = k < 8 ? bits[k] & 0x0FFF0FFF : bits[k]; for (k = 0; k < 4; k++) pos[k] = vu0m_vec(small(F(36 + k)) * 5.0f, 40.0f + k, small(F(40 + k)), 30.0f); \
    req.lightPositions = (Vec4 *)pos; req.lightColors = (Vec4 *)I(16); req.localMatrix = (void *)I(20); req.geometry.points = (void *)(shorts ? (void *)sh : p); \
    req.geometry.normals = (void *)(shorts ? (const void *)(sh + 8) : I(24)); req.baseLevel = bits[60]; req.lightLevel = bits[61]; omd.h.vc = 5; omd.h.nc = 6; omd.h.vna = 0x40; \
    memcpy(omd.b + 0x50, lists, sizeof lists); memcpy(g_OpFogParamScale, curve, 16); memcpy((float *)&g_OpFogParam + 4, curve, 16); scr.vertices = (u8 *)O(0); scr.normals = (u8 *)O(10);
CASE(md_transform_wide, 40, MODEL(0) opMdTransformWide(&omd.h, &req, &scr); for (k = 0; k < 5; k++) { OF(8 * k + 7) = o[2 * k + 1].i[3]; OF(8 * k + 4) = OF(8 * k + 5) = OF(8 * k + 6) = 0; })
CASE(md_light_normal, 12, MODEL(1) OP_MD_LOAD_LIGHT_MATRICES(I(4), &req); for (k = 0; k < 3; k++) OP_MD_LIGHT_NORMAL_S16((const s16 *)bits + 3 * k, O(k));)
CASE(md_transform_light, 64, MODEL(0) for (k = 0; k < 64; k++) OF(k) = 0; opMdTransformAndLight(&req, &omd.h, 5, O(10), O(0));)
CASE(md_light4_matrix, 32, OP_MD_LIGHT4_MATRIX(O(0), I(0), I(4)); OP_MD_LIGHT4_MATRIX_NONEG(O(4), I(0), I(4));)
CASE(md_light_ffx, 24, MODEL(0) scr.normals = (u8 *)O(0); OP_MD_LIGHT_NORMALS_FFX(&omd.h, &req, &scr, (const u8 *)I(40));)
CASE(md_point_light_ffx, 64, MODEL(0) Vu0Vec w[16]; memcpy(w, I(40), sizeof w); w[15] = vu0m_vec(0.0f, 0.0f, 0.0f, 0.0f); OP_MD_POINT_LIGHT_FFX_FOG(&omd.h, &req, &scr, (const u8 *)w, omd.b + 0x5C);
     for (k = 0; k < 5; k++) { OF(8 * k + 7) = o[2 * k + 1].i[3]; OF(8 * k + 4) = OF(8 * k + 5) = OF(8 * k + 6) = 0; })
CASE(md_point_light_s16, 60, MODEL(1) for (k = 0; k < 40; k++) OF(k) = 0; OP_MD_POINT_LIGHT_LOAD(&req); OP_MD_POINT_LIGHT_S16(&omd.h, &req, &scr);)
CASE(md_point_light, 60, MODEL(0) for (k = 0; k < 40; k++) OF(k) = 0; OP_MD_POINT_LIGHT_LOAD(&req); OP_MD_POINT_LIGHT_FLOAT(&omd.h, &req, &scr);)
WHOLE(md_reflect_uv, 44, MODEL(0) Vu0Vec q[8]; for (k = 0; k < 32; k++) q[k / 4].f[k % 4] = k >= 16 ? small(F(k)) * 100.0f : small(F(k)); { Vu0Vec r[8]; memcpy(r, q, sizeof r);
      memcpy(omd.b + 0x50, lists + 6, 22); OP_MD_REFLECT_UV(&omd.h, &req, r, 64, 128); INTS(0, r, 24); omd.h.vna = 0; memcpy(r, q, sizeof r); OP_MD_REFLECT_UV(&omd.h, &req, r, 32, 32); INTS(24, r, 20); })

/* src/game/op/op_md_c.h: the drawers that write whole faces. FACES = a record with three or four corners of the model's points, colors and texture coordinates */
#define SMALL(v, n) do { int _k; for (_k = 0; _k < (n) * 4; _k++) (v)[_k / 4].f[_k % 4] = small((v)[_k / 4].f[_k % 4]); } while (0)
#define FACES(form_) enum { form = form_, corners = form_ & MD_QUAD ? 4 : 3 }; static ModelRenderScratch scr; static Vu0Vec table[6]; OpMdFace face; Vu0Vec rows[8]; Vu0Vec m[4]; Vu0Vec p[8]; int k; memset(&scr, 0, sizeof scr); screen(m, p, 4, in); \
    for (k = 0; k < 4; k++) { face.color[k] = bits[k]; face.uv[k] = bits[4 + k] & 0x7FFF7FFF; face.v[k] = k; face.n[k] = (k + 1) & 3; } for (k = 0; k < 8; k++) { rows[k] = *I(8 + k); } SMALL(rows, 8); \
    for (k = 0; k < 4; k++) { ((Vu0Vec *)&scr.state.shading.color)->f[k] = 1.0f + small(F(16 + k)) * 0.25f; ((Vu0Vec *)&scr.state.shading.specular)->f[k] = small(F(20 + k)) * 20.0f; } scr.state.shading.uvScroll[0] = (s32)bits[8] >> 18; scr.state.shading.uvScroll[1] = (s32)bits[9] >> 18; \
    memcpy(&scr.adTag, I(50), 16); SMALL((Vu0Vec *)&scr.adTag, 1); scr.primitiveTag.control = 0x8000; scr.clipTag.control = 0x8000;
#define FACE_COLOR(n, f) WHOLE(md_face_color_##n, 16, FACES(f) for (k = 0; k < corners; k++) *O(k) = opMdFaceColor(&scr, form, &face, k, rows); for (k = corners * 4; k < 16; k++) OF(k) = 0;)
FACE_COLOR(flat, MD_FLAT)
FACE_COLOR(plain, 0)
FACE_COLOR(lit, MD_LIT | MD_QUAD)
FACE_COLOR(fog, MD_LIT | MD_FOG)
CASE(md_face_uv, 16, FACES(MD_TEX) for (k = 0; k < 4; k++) *O(k) = opMdFaceUv(&scr, form, &face, k, k & 1);)
CASE(md_face_uv_env, 12, FACES(MD_TEX | MD_ENV) for (k = 0; k < 6; k++) { table[k].i[0] = bits[6 + k] & 0xFFFF; table[k].i[1] = bits[12 + k] & 0xFFFF; } *(const Vu0Vec **)((u8 *)&scr + MD_ENV_TABLE) = table; for (k = 0; k < 3; k++) *O(k) = opMdFaceUv(&scr, form, &face, k, 1);)
CASE(md_back_face, 4, FACES(0) scr.state.request.flags = MODEL_REQ_CULL_BACK; for (k = 0; k < 4; k++) p[k] = vu0m_xform(m, p[k].f[0], p[k].f[1], p[k].f[2], 1.0f); OF(0) = opMdBackFace(&scr, 0, p); OF(1) = opMdBackFace(&scr, MD_CLOCKWISE, p); scr.state.request.flags = 0; OF(2) = opMdBackFace(&scr, 0, p); OF(3) = 0;)
#define SIZES(s) Vu0Vec b[4]; int k, n; for (k = 0; k < 16; k++) b[k / 4].f[k % 4] = small(F(k)) + (float)(k % 4) * 0.01f; b[0] = vu0m_vec(small(F(40)) * 0.3f, small(F(41)) * 0.3f, s, 0.0f); { Vu0Vec e[3]; e[0] = b[0]; e[1] = e[2] = vu0m_vec(0.0f, 0.0f, 0.0f, 0.0f); e[1].f[3] = 1.5f; e[2].f[3] = 2.5f; \
    for (n = 0; n < 8; n++) { for (k = 1; k < 4; k++) { b[k].f[n % 3] += (n & 4 ? 1.7f : -1.7f) * (float)(n & 3); } OF(n) = (float)opMdOutside(b + 1, 3, e); } }
CASE(md_outside, 8, SIZES(3.0f))
CASE(md_same_side, 8, Vu0Vec b[4]; int k, n; for (n = 0; n < 8; n++) { for (k = 0; k < 16; k++) b[k / 4].f[k % 4] = small(F(k + n)); for (k = 0; k < 4; k++) b[k].f[n % 3] += b[k].f[3] * (float)((n & 3) - 1) * 1.3f; OF(n) = (float)opMdSameSideOut(b, n & 1 ? 4 : 3); })
#define CUT_POLYGON(from_) OpMdCorner a[4], c[6]; int k, n; for (k = 0; k < 16; k++) { ((Vu0Vec *)a)[k] = *I(k); } SMALL((Vu0Vec *)a, 16); for (k = 0; k < 4; k++) a[k].clip.f[3] = 1.0f + (float)k * 0.1f; vu0m_zero(c, sizeof c); n = opMdCutPolygon(c, a, 3, 1, 1.0f);
CASE(md_cut_polygon, 81, CUT_POLYGON(0) memcpy(O(0), c, 5 * 64); OF(80) = (float)n;)
/* a face with three corners, colors, texture coordinates and normals: to a packet, and cut at the edges of the picture */
#define FACE_RECORD() static u8 packet[0x400] __attribute__((aligned(16))); static OmdGT3L record; const u8 *read = (const u8 *)&record; memset(&record, 0, sizeof record); memcpy(&record, face.color, 12); memcpy(record.vi, face.v, 6); memcpy(record.uv, face.uv, 12); memcpy(record.ni, face.n, 6); vu0m_zero(packet, 0x400);
#define WRITE_FACE(form_) FACES(form_) FACE_RECORD() s32 depth = 0; for (k = 0; k < 3; k++) { p[k] = vu0m_xform(m, p[k].f[0], p[k].f[1], p[k].f[2], 1.0f); p[k].f[3] = vu0m_div(1.0f, p[k].f[3]); for (int c = 0; c < 3; c++) p[k].f[c] *= p[k].f[3]; } \
    *VF_(27) = *VF_(28) = *VF_(29) = vu0m_vec(2048.0f, 2048.0f, 0.0f, 0.0f); VF_(28)->f[3] = VF_(29)->f[3] = 1e6f; VF_(27)->f[2] = 1e6f; opMdWriteFace(packet, &read, &scr, (const u8 *)p, rows, form, &depth);
#define WRITTEN(n, f) WHOLE(md_write_face_##n, 25, WRITE_FACE(f) for (k = 0; k < 3; k++) INTS(k * 8, packet + 0x10 + 0x30 * k, 8); OF(24) = (float)depth;) \
    CASE(md_write_face_st_##n, 12, WRITE_FACE(f) for (k = 0; k < 3; k++) memcpy(O(k), packet + 0x30 * k, 16);)
WRITTEN(lit, MD_TEX | MD_NORMAL | MD_LIT)
WRITTEN(fog, MD_TEX | MD_NORMAL | MD_LIT | MD_FOG)
#define CLIPPED() FACES(MD_TEX) static Vu0Vec clip[4]; static ModelGifTag open[2]; static u8 packet[0x400] __attribute__((aligned(16))); int n = 0; vu0m_zero(packet, 0x400); for (k = 0; k < 4; k++) { clip[k] = vu0m_vec(small(F(24 + 3 * k)) * 0.4f, small(F(25 + 3 * k)) * 0.4f, small(F(26 + 3 * k)) * 0.4f, 1.0f + (float)k * 0.1f); } \
    scr.clip = (void *)clip; scr.vertices = (void *)p; memcpy(&scr.modelMatrix, m, 64); ((u8 *)open)[7] = 3 << 4; scr.activeTag = open; opMdWriteClipped(packet, &scr, &face, form, &n);
WHOLE(md_write_clipped, 41, CLIPPED() for (k = 0; k < 5; k++) INTS(k * 8, packet + 0x20 + 0x30 * k, 8); OF(40) = (float)n;)
CASE(md_write_clipped_st, 20, CLIPPED() for (k = 0; k < 5; k++) memcpy(O(k), packet + 0x10 + 0x30 * k, 16);)
WHOLE(md_init_shading, 16, static ModelRenderScratch scr; OP_MD_UNPACK_COLOR(bits[0]); *O(0) = vu0m_scalev(*VF_(31), 128.0f, 4); OP_MD_UNPACK_SPECULAR(&bits[1], &scr); memcpy(O(1), &scr.state.shading.specular, 16); OP_MD_UNPACK_PRIM_COLOR(&bits[2], &scr); memcpy(O(2), &scr.adTag, 16);
      OP_MD_INIT_FOG_SPECULAR(&bits[4], bits[5] & 0x7F, bits[6], &scr); memcpy(O(3), &scr.state.shading.specular, 16);)
CASE(op_st_plus_one, 4, u8 b[0xD0] __attribute__((aligned(16))); u_long128 q; memcpy(&q, I(0), 16); OP_STORE_ST_PLUS_ONE(b, q); memcpy(O(0), b + 0xC0, 16);)
CASE(rc_scale_vf31, 4, RC_VEC4_SCALE_VF31(I(0), F(4)); *O(0) = *VF_(31);)
CASE(vu0_normalize_length, 1, *VF_(4) = *I(0); vu0_normalize_length(); OF(0) = vu0_regs.q;)
CASE(libvu0_cross, 4, libvu0_cross(O(0), I(0), I(1)); OF(3) = 0;)
#define COLORS() s32 c[4]; float a[3]; int k; for (k = 0; k < 3; k++) c[k] = (bits[k] & 0xFF) << (bits[3] & 1 ? 0 : 4); c[3] = 0; *VF_(1) = vu0m_vec(1.0f / 6.0f, 0.5f, 2.0f, 4.0f); vu0_regs.i = 1.0f / 6.0f; if (c[0] == c[1] || c[1] == c[2] || c[0] == c[2]) { c[0] = 100, c[1] = 200, c[2] = 50; }
CASE(yi_hsv, 3, COLORS() yi_vu0m_rgb_to_hsv(c, &a[0], &a[1], &a[2]); OF(0) = a[0]; OF(1) = a[1]; OF(2) = a[2];)
CASE(yi_hsl, 3, COLORS() yi_vu0m_rgb_to_hsl(c, &a[0], &a[1], &a[2]); OF(0) = a[0]; OF(1) = a[1]; OF(2) = a[2] + 1.0f;)

/* overlays/vu0_overlay.h: REGS = random numbers in all registers, the base colour and I = 255 */
#define REGS() memcpy(VF_(0), I(32), 512); *VF_(0) = vu0m_vec(0.0f, 0.0f, 0.0f, 1.0f); vu0_regs.i = 255.0f;
CASE(ovl_vectors, 24, *O(0) = *I(0); OVL_VEC3_ADD(O(0), I(1), I(2)); *O(1) = *I(0); OVL_VEC3_SUB(O(1), I(1), I(2)); *O(2) = *I(0); OVL_COPY_XYZ(O(2), I(1)); *O(3) = *I(0); OVL_VEC3_SCALE_SPLIT(O(3), I(1), F(12));
     OF(16) = OVL_LENGTH_XZ(OF(17), I(5)); ovl_normalize(O(5), &OF(18), I(6)); OF(19) = 0;)
WHOLE(ovl_whole, 24, const void *v[3]; Vu0Vec d[3]; float f = 255.0f; u32 b; memcpy(&b, &f, 4); v[0] = I(0); v[1] = I(1); v[2] = I(2); OVL_SCALE_FTOI0_REVERSED3(&d[0], &d[1], &d[2], v, 0, b);
      INTS(0, d, 12); OVL_MUL_FTOI0(d, I(3), I(4)); INTS(12, d, 4); ovl_fill_ftoi0(d, F(20)); INTS(16, d, 4); OVL_SCALE_FTOI0_PTR(d, v[0], v, 0); INTS(20, d, 4);)
CASE(ovl_random_velocity, 4, vu0_regs.r = bits[0] & 0x7FFFFF; ovl_random_velocity(O(0), I(0), I(1));)
CASE(ovl_project, 12, ovl_project_point(O(0), I(0), I(4)); { Vu0Vec w; w.i[0] = bits[0] & 0xFFFF; w.i[1] = bits[1] & 0xFFFF; w.i[2] = w.i[3] = 0; ovl_screen_offset(O(1), I(0), I(4), &w); } *O(2) = ovl_perspective(*I(5));)
CASE(ovl_rotate_xy, 8, *O(0) = *I(0); *O(1) = *I(1); ovl_rotate_xy(O(0), I(2));)
CASE(ovl_lerp, 8, ovl_lerp_xyz(O(0), I(0), I(1), F(8)); ovl_plane_point(O(1), I(0), I(1), I(2), I(3));)
CASE(ovl_orbit_axes, 12, ovl_orbit_axes(I(0), I(1), I(2), O(0), O(1), O(2));)
CASE(ovl_point_at_distance, 8, *O(1) = *I(0); ovl_point_at_distance(O(0), O(1), I(1), I(2));)
CASE(ovl_trail_side, 8, ovl_trail_side(O(0), O(1), I(0), I(1));)
CASE(ovl_center_triangle, 24, vu0m_zero(O(1), 16); ovl_center_triangle(O(0), I(0), I(1), I(2));)
CASE(ovl_steps, 28, Vu0Vec k = *I(6); int n; for (n = 0; n < 4; n++) *O(n) = *I(n); ovl_approach_2(O(0), I(4), &k, O(1), I(5)); OF(16) = k.f[1]; ovl_step(O(2), I(4), &k); OF(17) = k.f[1];
     ovl_step_2(O(2), I(4), &k, O(3), I(5)); { Vu0Vec w; ovl_step_y(O(3), I(7), &k, &w); } OF(18) = k.f[0]; OF(19) = 0; vu0m_fill(O(5), F(3)); vu0m_fill(O(6), 1.0f);)
WHOLE(ovl_fade, 8, Vu0Vec v; v.i[0] = bits[0] & 0xFF; v.i[1] = bits[1] & 0x7F; v.i[2] = v.i[3] = 0; ovl_copy_2(O(0), &v, O(1), &v); OVL_FADE_FTOI12(O(0), I(0), I(1)); INTS(0, O(0), 4); OVL_FADE_FIX12(O(1), I(0), I(1));)
CASE(ovl_light_init, 28, Vu0Vec v; v.i[0] = bits[0]; v.i[1] = bits[1]; v.i[2] = bits[2]; v.i[3] = bits[3]; ovl_light_init(&v, O(0), O(1), O(2), O(3), O(4), O(5), O(6));)
CASE(ovl_camera, 28, Vu0Vec n[14]; memcpy(n, I(0), sizeof n); ovl_track(n, 0); ovl_track(n, 1); ovl_shake(n); ovl_camera_back(n, I(16)); *O(0) = n[0]; *O(1) = n[2]; *O(2) = n[3]; *O(3) = n[9]; *O(4) = n[12];
     ovl_camera_reset(n); *O(5) = n[10]; *O(6) = n[4];)
CASE(ovl_project_points, 40, REGS() Vu0Vec p[5]; screen(VF_(1), p, 5, in); ovl_project_points(p, O(0), 5); { u32 h[8]; int k; for (k = 0; k < 8; k++) h[k] = bits[k] & 0x0FFF0FFF; ovl_project_points_s16(h, O(5), 5); })
CASE(ovl_project_points_both, 45, REGS() Vu0Vec p[5]; screen(VF_(1), p, 5, in); ovl_project_points_depth(17, p, O(0), 5, O(5), O(10));)
CASE(ovl_transform_points, 40, Vu0Vec m[4]; Vu0Vec p[5]; screen(m, p, 5, in); ovl_project_points_keep_w(m, p, O(0), 5); memcpy(O(5), I(9), 80); ovl_transform_points(I(14), O(5), 5);)
CASE(ovl_corners, 9, REGS() ovl_load_corners(I(0), I(1), I(2)); ovl_face_normal(O(0)); { Vu0Vec k = vu0m_vec(2.0f, 2.0f, 0.0f, 0.0f); int n; ovl_load_corners(I(3), I(4), I(5)); *VF_(21) = ovl_zero(); *VF_(20) = k; OF(4) = ovl_off_screen() != 0;
     for (n = 0; n < 3; n++) { vu0m_scale(VF_(22 + n), VF_(22 + n), 0.4f, 4); VF_(22 + n)->f[0] += 0.9f; VF_(22 + n)->f[1] += 0.9f; VF_(22 + n)->f[3] += 0.8f; } OF(5) = ovl_off_screen() != 0; } OVL_FACE_NORMAL_VF6(&OF(6), I(0), I(1), I(2));)
CASE(ovl_stq, 20, REGS() OVL_PUT_STQ(22, O(0), I(0)); OVL_PUT_STQ_S16(23, O(1), bits); OVL_PUT_STQ_NORMAL(24, O(2), I(1)); *O(3) = *VF_(18); OVL_XFORM_POINT_VF1(O(4), I(2));)
WHOLE(ovl_lit, 40, REGS() Vu0Vec v[7]; vu0m_scale(VF_(19), VF_(19), 60.0f, 4); vu0m_scale(VF_(22), VF_(22), 500.0f, 4); OVL_PUT_LIT_COLOR(&v[0]); OVL_PUT_LIT_COLOR_NORMAL(&v[1], I(0)); OVL_PUT_LIT_COLOR_VF31(&v[2], I(1));
      OVL_PUT_XYZ(22, &v[3]); OVL_PUT_XYZF(22, &v[4]); INTS(0, v, 20); vu0m_scale(&v[5], I(3), 100.0f, 4); OVL_PUT_LIT_RGBA(&v[0], I(2), &v[5]); OVL_LIT_RGBA_VF31(&v[6], I(4), &v[5]);
      *O(4) = *VF_(18); INTS(20, VF_(31), 4); INTS(24, v, 4); INTS(16, &v[4], 4); OVL_XYZF_VF31(22); INTS(28, VF_(31), 4); OVL_LOAD_STQ_VF31(22, I(5)); *O(8) = *VF_(31); *O(9) = *VF_(18);)
CASE(ovl_project_corner, 24, REGS() Vu0Vec p[3]; VF_(17)->f[0] = 0.3f; VF_(17)->f[1] = 10.0f; ovl_project_corner(22, I(0), I(1), p); *O(0) = p[0]; *O(1) = *VF_(22); INTS(8, &p[2], 4); OVL_PROJECT_CORNER_S16(23, O(3), bits); *O(4) = *VF_(23);
     OVL_PROJECT_S16_VF31(24, bits + 4); *O(5) = *VF_(24);)
CASE(ovl_stq_scroll, 40, REGS() ovl_put_stq_scroll_position(22, O(0), O(1), I(0)); OVL_PUT_STQ_SCROLL(23, O(2), I(1)); { static Vu0Vec p[23]; OVL_PUT_STQ_S16_SHIFTED(24, p, bits); *O(3) = p[11]; OVL_PUT_STQ_NORMAL_S16(24, p, bits + 1); *O(4) = p[22]; }
     *O(5) = *VF_(18); ovl_put_stq_normal_to(22, O(6), O(7), bits + 3); *O(8) = *VF_(18); ovl_env_direction(O(9), I(2));)
CASE(ovl_env_corner, 28, REGS() static Vu0Vec p[11]; ovl_blend(O(0), F(0)); SMALL(VF_(9), 3); SMALL(VF_(18), 1); ovl_put_env_corner(23, p, I(0)); *O(1) = p[0]; INTS(8, &p[1], 4); *O(3) = p[10]; OVL_PROJECT_ORIGIN(I(8), I(1)); *O(4) = *VF_(17);
     *O(5) = *I(2); OVL_NORMALIZE_VF29(O(5)); OVL_XFORM_VF18(O(6), I(3));)
WHOLE(ovl_set_128, 12, Vu0Vec v; ovl_set_128(O(0), O(1), &v); INTS(8, &v, 4);)
CASE(ovl_corner_distances, 12, REGS() ovl_corner_distances_yz(I(0), O(0));)
#define SCREEN(n) Vu0Vec m[4]; Vu0Vec p[n]; screen(m, p, n, in); memcpy(VF_(16), m, 64);
WHOLE(ovl_faded_triangle, 48, SCREEN(3) Vu0Vec t[7]; Vu0Vec q[11]; int k; memcpy(t, I(20), 64); memcpy(&t[4], p, 48); ovl_put_faded_triangle((u8 *)q, (u8 *)t, I(30)); INTS(0, q, 4); *O(1) = q[1];
      for (k = 0; k < 3; k++) { *O(2 + 3 * k) = q[2 + 3 * k]; INTS(12 + 12 * k, &q[3 + 3 * k], 8); } OF(44) = OF(45) = OF(46) = OF(47) = 0;)
WHOLE(ovl_orbit_arc, 16, SCREEN(1) static float sines[4096]; Vu0Vec q[4]; int k; for (k = 0; k < 4096; k += 256) sines[k] = (k >> 8) * 0.1f - 0.7f; ovl_put_orbit_point((u8 *)q, p, small(F(40)), 2.0f + small(F(41)), bits[0] & 0xF00, bits[1], sines);
      p[0].f[3] = 1.0f + 0.1f * small(F(42)); OF(0) = ovl_put_arc_point((u8 *)&q[2], p, sines, bits[2] & 0xF00, bits[3], bits[4]) - (u8 *)q; INTS(0, q, 16);)
CASE(ovl_mesh, 32, ovl_transform_mesh(I(0), I(4), O(0), 5); ovl_fade_by_height(I(0), I(9), O(5), 3, F(56), F(57)); OF(22) = OF(23) = OF(26) = OF(27) = OF(30) = OF(31) = 0;)
CASE(ovl_split_triangle, 192, REGS() ovl_split_triangle_6(I(0), I(1), I(2), (const u8 *)bits, (u8 *)O(0), I(3)); { int k; for (k = 0; k < 6; k++) O(8 * k)->f[2] = O(8 * k)->f[3] = 0; })
WHOLE(ovl_fan, 124, SCREEN(1) static u8 fan[640]; Vu0Vec c = vu0m_vec(2048.0f, 2048.0f, 100.0f + small(F(40)), 80.0f + small(F(41))); float view[8] = { 1.0f + small(F(42)), 0, 0, 0, 0, 1.0f + small(F(43)) }; Vu0Vec d = vu0m_vec(256.0f, 128.0f, 0.0f, 0.0f); Vu0Vec z;
      int k; ovl_fan_setup(view, m, &d, I(8), &c); ovl_fan_project(p); OF(0) = vu0_regs.status != 0; vu0m_scale(&c, I(9), 100.0f, 4); ovl_put_fan(&c, fan, &z); *O(30) = z; for (k = 1; k < 4; k++) OF(k) = 0;
      for (k = 0; k < 10; k++) { INTS(4 + 8 * k, fan + 16 + 48 * k, 1); OF(5 + 8 * k) = ((s32 *)fan)[7 + 12 * k]; OF(6 + 8 * k) = ((float *)fan)[8 + 12 * k]; OF(7 + 8 * k) = ((float *)fan)[9 + 12 * k]; INTS(8 + 8 * k, fan + 48 + 48 * k, 4); }
      for (k = 84; k < 120; k++) OF(k) = 0; OF(84) = ((float *)fan)[10]; OF(85) = ((float *)fan)[11];)
CASE(ovl_trace_triangle, 6, REGS() SMALL(VF_(9), 4); Vu0Vec v[3]; float best = 1e9f; s32 hit = 0; int k; for (k = 0; k < 3; k++) v[k] = vu0m_vec(k == 1 ? 40.0f : -20.0f + small(F(k)), k == 2 ? 40.0f : -20.0f + small(F(4 + k)), small(F(8 + k)), 1.0f);
     *VF_(1) = vu0m_vec(small(F(12)) * 0.1f, small(F(13)) * 0.1f, 2.0f, 0.0f); *VF_(2) = vu0m_vec(small(F(14)) * 3.0f, small(F(15)) * 3.0f, 10.0f, 0.0f); vu0m_zero(O(0), 16); ovl_trace_triangle(&v[0], &v[1], &v[2], &best, &hit, 1, O(0)); OF(4) = best; OF(5) = hit;)

/* overlays/p1_md_vu0.h: four faces of six corners, each a flag and three corners; STS: their texture coordinates, else colours and places */
#define P1_FACES(form, shift, pieces, STS) static ModelRenderScratch scr; Vu0Vec v[12]; Vu0Vec table[6]; Vu0Vec lights[6]; OmdFlatTriangle t; int k; int n; u16 piece[48]; \
    for (k = 0; k < 6; k++) { Vu0Vec *to = &v[k << ((shift) - 4)]; if ((shift) == 5) to[1].i[3] = bits[k] & 0xFFF; *to = vu0m_vec(2048.0f + small(F(4 * k)) * 120.0f, 2048.0f + small(F(4 * k + 1)) * 110.0f, 30000.0f + small(F(4 * k + 2)) * 8000.0f, \
        0.02f + small(F(4 * k + 3)) * 0.004f); lights[k] = *I(6 + k); table[k].i[0] = bits[6 + k] & 0xFFFF; table[k].i[1] = bits[12 + k] & 0xFFFF; if ((form) & P1_MD_FADE) table[k].f[0] = small(F(48 + k)); } SMALL(lights, 6); \
    *VF_(27) = vu0m_vec(2048.0f, 2048.0f, 30000.0f, 28000.0f); VF_(28)->f[3] = 320.0f; VF_(29)->f[3] = 440.0f; scr.state.request.flags = MODEL_REQ_CULL_BACK; for (k = 0; k < 4; k++) { ((float *)&scr.adTag)[k] = bits[20 + k] & 0xFF; \
    ((float *)&scr.state.shading.color)[k] = small(F(56 + k)) * 0.3f; ((float *)&scr.state.shading.specular)[k] = small(F(60 + k)) * 20.0f; if (k < 3) scr.state.shading.uvScroll[k] = bits[24 + k] & 0xFFF; } piece[47] = bits[28]; p1MdConstants(&scr, form); \
    for (n = 0; n < 4; n++) { Vu0Vec out[9]; Vu0Vec *to = O(7 * n); u32 *raw = (u32 *)&t; for (k = 0; k < 7; k++) raw[k] = bits[30 + 7 * n + k]; for (k = 0; k < 3; k++) { t.v[k] = (t.v[0] + k) % 6; t.n[k] %= 6; } if (n & 1) { k = t.v[0]; t.v[0] = t.v[1]; t.v[1] = k; } vu0m_zero(to, 112); \
        k = p1MdWriteFace((u8 *)out, (const u8 *)&t, &scr, (const u8 *)v, shift, lights, table, pieces ? (const u8 *)piece : 0, form) != 0; to->f[0] = k; if (k) for (k = 0; k < 3; k++) { if (STS) to[1 + k] = out[3 * k]; else { INTS(28 * n + 4 + 8 * k, &out[3 * k + 1], 8); } } }
CASE(p1_md_st, 112, P1_FACES(P1_MD_LIT, 4, 0, 1))
CASE(p1_md_st_env, 112, P1_FACES(P1_MD_LIT | P1_MD_ENV, 5, 0, 1))
WHOLE(p1_md_lit, 112, P1_FACES(P1_MD_LIT, 4, 0, 0))
WHOLE(p1_md_env, 112, P1_FACES(P1_MD_ENV, 5, 0, 0))
WHOLE(p1_md_fade, 112, P1_FACES(P1_MD_LIT | P1_MD_FADE, 4, 0, 0))
WHOLE(p1_md_fade_fog, 112, P1_FACES(P1_MD_LIT | P1_MD_FADE | P1_MD_PRIM_COLOR | P1_MD_FOG, 5, 0, 0))
WHOLE(p1_md_piece, 112, P1_FACES(P1_MD_LIT | P1_MD_PRIM_COLOR, 4, 1, 0))
WHOLE(p1_md_piece_fog, 112, P1_FACES(P1_MD_LIT | P1_MD_PRIM_COLOR | P1_MD_FOG, 5, 1, 0))
#define P1_FADED(fog, step) static P1MdOmd omd; OpMdDrawReq req; Vu0Vec m[4]; Vu0Vec p[5]; Vu0Vec local[4]; Vu0Vec w[5]; float curve[4] = { 0.4f, 20.0f, 0.0f, 230.0f }; u16 last; int k; screen(m, p, 5, in); memcpy(local, I(10), 64); SMALL(local, 4); omd.vtx_cnt = 5; \
    req.matrix = m; req.localMatrix = (void *)local; req.geometry.points = (void *)p; for (k = 0; k < 40; k++) OF(k) = 0; p1MdTransformFaded(&omd, &req, O(0), w, &last, small(F(56)) * 4.0f, small(F(57)) * 4.0f, 0.05f, 0.05f, (const Vu0Vec *)(fog)); \
    if (step == 2) for (k = 0; k < 5; k++) OF(8 * k + 7) = o[2 * k + 1].i[3]; for (k = 0; k < 5; k++) OF(40 + k) = w[k].f[0]; OF(45) = last; OF(46) = req.secondMatrix == req.matrix;
CASE(p1_md_faded, 47, P1_FADED(0, 1))
CASE(p1_md_faded_fog, 47, P1_FADED(curve, 2))

/* overlays/draw_shards.inc.c */
#define SHARDS(STS) static OpChain10 buckets[4096]; static P4Shard sh[3]; static Scratch s; static ShardPacket packets[3]; int k; int n; TABLE(buckets); screen(VF_(28), O(0), 3, in); VF_(30)->f[2] *= 100.0f; VF_(31)->f[2] *= 100.0f; memcpy(VF_(24), I(7), 64); SMALL(VF_(24), 4); \
    for (k = 0; k < 4; k++) VF_(24)[k].f[3] = k == 3; if (!buckets[0].last) for (k = 0; k < 4096; k++) buckets[k].last = &buckets[k]; memcpy(&s.setup, bits, sizeof s.setup); s.count = 3; s.buckets = (uptr)buckets; s.packet = (uptr)packets; vu0m_zero(packets, sizeof packets); \
    for (n = 0; n < 3; n++) { Vu0Vec *mtx = (Vu0Vec *)sh[n].mtx; for (k = 0; k < 4; k++) { mtx[k] = *I(11 + 4 * n + k); SMALL(&mtx[k], 1); vu0m_scale(&mtx[k], &mtx[k], 0.2f, 4); mtx[k].f[3] = k == 3; } for (k = 0; k < 3; k++) { Vu0Vec *r = (Vu0Vec *)sh[n].rel[k]; *r = *I(23 + 3 * n + k); SMALL(r, 1); \
        sh[n].col[k] = bits[32 + 3 * n + k]; sh[n].uv[k] = bits[41 + 3 * n + k]; } sh[n].life = (bits[50 + n] & 0x1FFF) - 0x200; } drawShards(sh, &s); vu0m_zero(o, 480); OF(0) = s.drawn; OF(1) = (s.packet - (uptr)packets) / sizeof packets[0]; \
    for (k = 0; k < 4096; k++) if (buckets[k].last != (void *)&buckets[k]) { OF(4 + 3 * (((uptr)buckets[k].last - (uptr)packets) / sizeof packets[0])) = k; buckets[k].last = (void *)&buckets[k]; } \
    for (n = 0; n < s.drawn; n++) { OF(5 + 3 * n) = memcmp(&packets[n].header.gif, s.setup.gif, 16) == 0 && memcmp(&packets[n].header.clamp, s.setup.clamp, 16) == 0; \
        for (k = 0; k < 3; k++) { if (STS) { *O(4 + 3 * n + k) = *(Vu0Vec *)&packets[n].vertex[k].stq; } else { INTS(16 + 24 * n + 8 * k, &packets[n].vertex[k].rgbaq, 8); } } }
CASE(shards_st, 88, SHARDS(1))
WHOLE(shards, 88, SHARDS(0))

/* overlays/chr_vu0.h: the state, then a triangle in one or two passes */
#define CHR() static ChrSpr spr; static Vu0Vec out[40]; Vu0Vec m[4]; Vu0Vec p[3]; Vu0Vec one[4]; Vu0Vec colors[4]; Vu0Vec directions[3]; Vu0Vec color; Vu0Vec fog; Vu0Vec size; ChrTri t; int k; screen(m, p, 3, in); memcpy(one, I(8), 64); memcpy(colors, I(12), 64); memcpy(directions, I(16), 48); \
    SMALL(one, 4); SMALL(colors, 4); SMALL(directions, 3); for (k = 0; k < 16; k++) { one[k / 4].f[k % 4] = one[k / 4].f[k % 4] * (k % 4 == 3 ? 0.0f : 0.02f) + (k % 5 == 0); colors[k / 4].f[k % 4] *= 0.2f; } size = vu0m_vec(1.0f + small(F(76)) * 0.05f, 1.0f, 1.0f, 1.0f); color = vu0m_vec(0.7f, 0.4f, 1.1f, 0.6f); \
    fog = vu0m_vec(small(F(80)) * 3.0f + 2.0f, small(F(81)) * 3.0f - 11.0f, 0.0f, 0.0f); memcpy(&spr, bits, 0x120); for (k = 0; k < 3; k++) { vu0m_copy(&spr.vtx[k], &p[k]); spr.st[k].u &= 0xFFFF; spr.st[k].v &= 0xFFFF; } t.n0 = bits[60] % 3; t.n1 = bits[61] % 3; t.n2 = bits[62] % 3; spr.cur = (u8 *)out; \
    chrInitState(&spr, bits, 0xFFFFFF0FFFFFFFFFULL, m, &size, &color, fog.f, colors, directions); CHR_VU0_MUL_MTX(&spr, one); vu0m_zero(out + 4, sizeof out - 64); chrDrawTriangle(&spr, &t, (const u8 *)I(21));
CASE(chr_state, 68, CHR() memcpy(O(0), spr.vu0_state, 64); memcpy(O(4), spr.vu0_state + 0x70, 64); *O(8) = *VF_(1); *O(9) = *VF_(2); *O(10) = *VF_(3); *O(11) = *VF_(4); *O(12) = *VF_(10); *O(13) = *VF_(23); OF(56) = memcmp(out, bits, 16) == 0; OF(57) = (u8 *)spr.cur - (u8 *)out;
     OF(58) = out[1].i[1] == (s32)(bits[17] & 0xFFFFFF0F); memcpy(O(15), VF_(16), 16); memcpy(O(16), VF_(19), 16); OF(59) = 0;)
CASE(chr_st, 28, CHR() OF(0) = (u8 *)spr.cur - (u8 *)out; OF(1) = OF(2) = OF(3) = 0; for (k = 0; k < 3; k++) { *O(1 + k) = out[6 + 3 * k]; *O(4 + k) = out[17 + 3 * k]; })
WHOLE(chr_triangle, 60, CHR() INTS(0, &out[4], 4); INTS(4, &out[15], 4); for (k = 0; k < 4; k++) { INTS(8, &out[5], 4); } OF(12) = (u8 *)spr.cur - (u8 *)out; for (k = 13; k < 16; k++) OF(k) = 0;
      for (k = 0; k < 3; k++) { INTS(16 + 8 * k, &out[7 + 3 * k], 8); INTS(40 + 4 * k, &out[18 + 3 * k], 4); } INTS(52, &out[19], 8);)

/* src/game/op/opu/opu_mdc_break_vu0.h */
#define BREAK_PIECE() MdcBreakPiece e; Vu0Vec m[4]; Vu0Vec p[3]; Vu0Vec limit[3]; Vu0Vec out[10]; int k; screen(m, p, 3, in); memcpy(&e, bits, sizeof e); for (k = 0; k < 3; k++) vu0m_copy(e.vertices[k], &p[k]); vu0m_zero(out, sizeof out); \
    e.uv0[0] = small(F(40)); e.uv0[1] = small(F(41)); e.uv1[0] = small(F(42)); e.uv1[1] = small(F(43)); e.uv2[0] = small(F(44)); e.uv2[1] = small(F(45)); if (bits[62] % 8 == 0) e.color &= 0xFFFFFF; limit[0] = vu0m_vec(2100.0f, 2000.0f, 250.0f, 200.0f); limit[1].f[3] = 900.0f; limit[2].f[3] = 1500.0f;
CASE(mdc_break_st, 13, BREAK_PIECE() OF(12) = vu0m_mdc_break_piece(out, &e, m, limit) != 0; for (k = 0; k < 3; k++) *O(k) = out[1 + 3 * k];)
WHOLE(mdc_break, 29, BREAK_PIECE() OF(28) = vu0m_mdc_break_piece(out, &e, m, limit) != 0; if (OF(28) == 0) vu0m_zero(out, sizeof out); INTS(0, out, 4); for (k = 0; k < 3; k++) INTS(4 + 8 * k, &out[2 + 3 * k], 8);)

/* src/game/particle/eiProg/ppp_bmp_vu0.h: 57 quadwords, of which the texture coordinates are floats */
CASE(ppp_gradient, 12, Vu0Vec b[5]; int k; b[0] = *I(0); b[1] = *I(1); for (k = 0; k < 12; k++) b[2 + k / 4].i[k % 4] = ((s32)bits[k] >> 18) + (k < 4 ? 30000 : 0); pppBuildTextureGradient(b); *O(0) = *VF_(22); OF(3) = (vu0_regs.mac & 0x40) != 0; pppReverseTextureGradient(); *O(1) = *VF_(22); OF(7) = 0;
     pppStoreTextureNormal(b); *O(2) = b[2]; OF(11) = 0;)
#define BMP() static KeBmpWork wk; KeBmpReq r; Vu0Vec m[4]; Vu0Vec p[3]; Vu0Vec light; Vu0Vec scale; static Vu0Vec out[60]; int k; int clip; screen(m, p, 3, in); memcpy(wk.tag, bits, sizeof wk.tag); memcpy(wk.tail, bits + 48, 16); for (k = 0; k < 12; k++) { wk.pos[k / 4][k % 4] = (s32)(p[k / 4].f[k % 4] * 2.0f); \
    wk.col[k / 4][k % 4] = bits[k] & 0xFF; wk.uv[k / 4][k % 4] = bits[12 + k] & 0x3FFF; wk.nrm[k / 4][k % 4] = (s32)bits[24 + k] >> 19; } for (k = 0; k < 4; k++) { wk.fn[k] = small(F(28 + k)); wk.tw[k] = 0; light.f[k] = small(F(32 + k)) * 0.3f; scale.f[k] = 1.0f + small(F(36 + k)) * 0.2f; } \
    *(Vu0Vec *)wk.tw = vu0m_vec(64.0f, 128.0f, 0.0f, 0.0f); memcpy(&((Vu0Vec *)&wk)[15], wk.tw, 16); r.mtx = (void *)I(10); r.proj = m; r.col = &scale; r.v1C = (void *)I(14); r.light = &light; keBmpSetup(&wk, &r); keBmpLoadTextureTags(&wk); vu0m_zero(out, sizeof out); \
    KE_BMP_TRI_BEGIN(clip, (u8 *)out, &wk, wk.tail); if (!clip) { KE_BMP_TRI_NEXT(clip, (u8 *)out, &wk, KE_BMP_EMIT0, KE_BMP_LIGHT1, 1); } if (!clip) { KE_BMP_TRI_NEXT(clip, (u8 *)out, &wk, KE_BMP_EMIT1, KE_BMP_LIGHT2, 2); } if (!clip) { s32 none; KE_BMP_TRI_FINISH(none, (u8 *)out, &wk); (void)none; }
CASE(ke_bmp_state, 24, BMP() *O(0) = *VF_(1); *O(1) = *VF_(2); *O(2) = *VF_(3); *O(3) = *VF_(26); *O(4) = *VF_(4); *O(5) = *VF_(22);)
CASE(ke_bmp_st, 36, BMP() for (k = 0; k < 3; k++) { *O(k) = out[6 + 3 * k]; *O(3 + k) = out[18 + 3 * k]; *O(6 + k) = out[30 + 3 * k]; })
WHOLE(ke_bmp, 124, BMP() for (k = 0; k < 3; k++) { INTS(8 * k, &out[7 + 3 * k], 8); INTS(24 + 8 * k, &out[19 + 3 * k], 8); INTS(48 + 8 * k, &out[31 + 3 * k], 8); } INTS(72, &out[39], 48); OF(120) = clip; OF(121) = wk.tw[1]; OF(122) = wk.tw[2]; OF(123) = 0;)
WHOLE(ke_bmp_tail, 26, BMP() for (k = 0; k < 6; k++) OF(k) = out[k].u[1] == ((u32 *)out)[4 * k + 1]; for (; k < 10; k++) OF(k) = 0; INTS(10, &out[52], 16);)

/* src/game/particle/eiProg/ppp_refract_vu0.h */
#define REFRACT(store, read, mode) static union { Vu0Vec q[16]; u8 b[256]; } spr; Vu0Vec m[4]; Vu0Vec p[3]; Vu0Vec view[4]; Vu0Vec request[3]; Vu0Vec scale; Vu0Vec cache[3]; static Vu0Vec out[16]; int k; int clip; screen(m, p, 3, in); memcpy(view, I(8), 64); SMALL(view, 4); memcpy(cache, I(20), 48); \
    for (k = 0; k < 16; k++) view[k / 4].f[k % 4] = view[k / 4].f[k % 4] * (k % 4 == 3 ? 0.0f : 0.02f) + (k % 5 == 0); for (k = 0; k < 24; k++) spr.q[k / 4].u[k % 4] = bits[k]; for (k = 0; k < 12; k++) { spr.q[6 + k / 4].i[k % 4] = (s32)(p[k / 4].f[k % 4] * 2.0f); spr.q[9 + k / 4].f[k % 4] = bits[24 + k] & 0xFF; } \
    spr.q[12].i[0] = 1000; spr.q[12].i[1] = 2000; spr.q[12].i[2] = spr.q[12].i[3] = 0; spr.q[8].i[3] = bits[40] & 0xFFFF; m[0].f[0] *= 0.3f; m[1].f[1] *= 0.3f; request[2].f[0] = small(F(72)) * 0.1f; for (k = 0; k < 4; k++) scale.f[k] = 1.0f + small(F(76 + k)) * 0.2f; \
    PPP_REFRACT_INIT_VU0(m, view, request, spr.b, &scale, I(27)); vu0m_zero(out, sizeof out); PPP_REFRACT_DRAW_TRI(spr.b, (u8 *)out, store, read, mode, cache, clip);
CASE(ppp_refract_state, 24, REFRACT(0, 0, 0) *O(0) = *VF_(1); *O(1) = *VF_(2); *O(2) = *VF_(12); *O(3) = *VF_(23); *O(4) = *VF_(4); OF(20) = VF_(13)->f[0]; OF(21) = VF_(13)->f[1]; OF(22) = clip; OF(23) = VF_(24)->f[2];)
CASE(ppp_refract_st, 12, REFRACT(0, 0, 0) for (k = 0; k < 3; k++) *O(k) = out[5 + 3 * k];)
CASE(ppp_refract_mode, 24, REFRACT(1, 0, 1) for (k = 0; k < 3; k++) *O(k) = out[5 + 3 * k]; memcpy(O(3), cache, 48);)
CASE(ppp_refract_cache, 12, REFRACT(1, 1, 1) for (k = 0; k < 3; k++) *O(k) = out[5 + 3 * k];)
WHOLE(ppp_refract, 40, REFRACT(0, 0, 0) INTS(0, &out[1], 16); for (k = 0; k < 3; k++) INTS(16 + 8 * k, &out[6 + 3 * k], 8);)
CASE(ppp_refract_key, 3, REFRACT(0, 0, 0) OF(0) = clip ? 0 : spr.q[12].i[1]; OF(1) = clip ? 0 : spr.q[12].i[2]; OF(2) = clip ? 0 : spr.q[12].i[3];)
