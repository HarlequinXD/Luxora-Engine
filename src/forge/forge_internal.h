/* Lux Forge: what the three files of src/forge share.
 *   forge.c         points and faces, the questions you can ask about them, and every modelling operation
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
/* adds a face and turns it round if it would face away from `outward` (shapes use this) */
int lx_forge_add_face_facing(LxForgeMesh *m, const int *points, int count, int material, LxVec3 outward);
/* a solid made by pushing a flat outline straight through: outline in (u, v), each point mapped by
 * world = u_axis * u + v_axis * v + w_axis * w + origin, for w = -depth/2 and +depth/2 */
void lx_forge_add_prism(LxForgeMesh *m, const LxVec2 *outline, int count, LxVec3 u_axis, LxVec3 v_axis, LxVec3 origin, float depth);
void lx_forge_add_box(LxForgeMesh *m, LxVec3 lo, LxVec3 hi);
#endif
