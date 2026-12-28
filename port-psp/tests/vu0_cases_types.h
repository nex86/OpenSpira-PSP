/* What the calls of vu0_cases.h need besides the helpers' own headers, for both builds of vu0_test.c. */
#include "ffx/types.h"
#include "ffx/particle_work_ext.h"
#include "ffx/particle_vector.h"
#include "ffx/op_trail.h"
#include "ffx/model_draw.h"
#include "ffx/rc_vu0.h"
#include "ffx/vu0_lib.h"
#include "ffx/vu0_sg.h"
#include "ffx/yi_vu0.h"
#include "../src/game/op/op_vu0.h"
#include "../src/game/op/opp_vu0.h"
#include "../src/game/op/opu/opu_vu0.h"
#include "../src/game/battle/ms_vu0.h"
#include "../src/game/atel/atel_vu0.h"
#include "../src/game/tk/tk_vu0.h"
#include "../src/game/abm/abm_vu0.h"
#include "../src/game/particle/ke_vu0.h"
#include "../src/game/op/op_md_c.h"
#include "../src/game/op/op_light_vu0.h"
#include "vu0_overlay.h"
#include "../src/game/op/opu/opu_mdc_break_vu0.h"
#include "../src/game/particle/eiProg/ppp_bmp_vu0.h"
#include "../src/game/particle/eiProg/ppp_refract_vu0.h"
#include "p1_md_vu0.h"
#include "chr_vu0.h"
#define DRAW_SHARDS_FUNC static __attribute__((unused)) draw_shards_func
#define opus_no_get shards_opus_no_get /* declared there with other types */
#define g_OpDrawStats shards_draw_stats
#include "draw_shards.inc.c"
#undef opus_no_get
#undef g_OpDrawStats
#ifdef PLAIN
#define p1MdConstants(scratch, form) ((void)0)
#endif

/* the fields that the macros name, of the records they are used with */
typedef struct { Vu0Vec pos[1], params[4]; struct { float xyz[4]; } velocity[2]; struct { struct { union { u32 word; } color; } draw; } data; } TestSub;
typedef struct { Vu0Vec position, finish; float drawMatrix[4][4]; struct { struct { float x, y, z, w; } vectors[2]; } result; } TestThread;
