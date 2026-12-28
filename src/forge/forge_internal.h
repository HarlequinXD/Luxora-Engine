/* Lux Forge: what the five files of src/forge share.
 *   forge.c         points and faces, the questions you can ask about them, and every modelling operation
 *   forge_bevel.c   bevels: kept as a list beside the mesh, and the shape worked out from the two
 *   forge_plan.c    buildings: a plan of walls, openings and stairs, and the mesh made from it
 *   forge_shapes.c  the shapes a Forge Mesh starts as
 *   forge_mesh.c    the component: saving and loading, copies, and the meshes it draws and collides with */
#ifndef LX_FORGE_INTERNAL_H
#define LX_FORGE_INTERNAL_H
#include "../lx_internal.h"

#define FC(m, f) (&(m)->corners[(m)->faces[f].first])   /* a face's points */

LxForgeFace lx_forge_face_default(void);
/* triangles of a face as corner positions (0 .. count-1), three a triangle; returns how many triangles */
int lx_forge_triangulate(const LxForgeMesh *m, int face, int *out);
LxVec3 lx_forge_poly_normal(const LxForgeMesh *m, const int *corners, int count);   /* length = twice the area */
int lx_forge_add_face_like(LxForgeMesh *m, const int *points, int count, const LxForgeFace *like);
void lx_forge_tidy_corners(LxForgeMesh *m);         /* the corners in face order, with none left over */
void lx_forge_clean(LxForgeMesh *m);                /* repeated corners, faces without an area to them, points nothing uses */
void lx_forge_free_data(LxForgeMesh *m);            /* everything it holds (not the struct itself) */
void lx_forge_bevel_put(LxForgeMesh *m, int a, int b, float amount);
void lx_forge_bevels_prune(LxForgeMesh *m);         /* forgets bevels whose edge has gone */
/* buildings */
enum { LX_FORGE_SHOW_ALL, LX_FORGE_SHOW_INSIDE };
LxForgePlan *lx_forge_plan_new(void);
LxForgePlan *lx_forge_plan_copy(const LxForgePlan *p);
void lx_forge_plan_free(LxForgePlan *p);
void lx_forge_plan_start(LxForgeMesh *m);
bool lx_forge_plan_join(LxForgePlan *p);
const char *lx_forge_plan_problem(const LxForgePlan *p);
const char *lx_forge_plan_try(LxForgeMesh *m, LxForgePlan *next);   /* takes `next`: joined and built, or let go and why */
void lx_forge_plan_move_node(LxForgePlan *p, int n, float x, float z);
int lx_forge_plan_node_on(const LxForgePlan *p, int n, int level);
void lx_forge_plan_remove_wall(LxForgePlan *p, int w);
void lx_forge_plan_remove_opening(LxForgePlan *p, int i);
void lx_forge_plan_remove_stairs(LxForgePlan *p, int i);
bool lx_forge_plan_fit(const LxForgePlan *p, int self, LxForgeOpening *o);
bool lx_forge_opening_rect(const LxForgePlan *p, int i, float *lo, float *hi, float *y0, float *y1);
LxForgeOpening lx_forge_opening_default(int kind);
const char *lx_forge_stairs_blocked(const LxForgePlan *p, int i);
LxForgeStairs lx_forge_stairs_default(const LxForgePlan *p, int level);
const char *lx_forge_opening_name(int kind);
bool lx_forge_opening_is_window(int kind);
const char *lx_forge_slot_name(int slot);
LxVec2 lx_forge_node_at(const LxForgePlan *p, int n);   /* (x, -z) */
int lx_forge_wall_level(const LxForgePlan *p, int w);
float lx_forge_wall_length(const LxForgePlan *p, int w);
float lx_forge_level_base(const LxForgePlan *p, int level);
void lx_forge_build_plan_view(LxForgeMesh *m, const LxForgePlan *p, int show, int top_level);
void lx_forge_plan_write(struct LxStrBuf *sb, const LxForgePlan *p);
bool lx_forge_plan_read(LxForgeMesh *m, const char *field, const char *value);
void lx_forge_show_inside(uint32_t uid, int level);   /* the editor: draw this building open, up to a storey (-1: none) */
/* adds a face and turns it round if it would face away from `outward` (shapes use this) */
int lx_forge_add_face_facing(LxForgeMesh *m, const int *points, int count, int material, LxVec3 outward);
/* a solid made by pushing a flat outline straight through: outline in (u, v), each point mapped by
 * world = u_axis * u + v_axis * v + w_axis * w + origin, for w = -depth/2 and +depth/2 */
void lx_forge_add_prism(LxForgeMesh *m, const LxVec2 *outline, int count, LxVec3 u_axis, LxVec3 v_axis, LxVec3 origin, float depth);
void lx_forge_add_box(LxForgeMesh *m, LxVec3 lo, LxVec3 hi);
#endif
