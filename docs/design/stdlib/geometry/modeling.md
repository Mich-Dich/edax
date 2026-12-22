# Modelling: `std::modeling`

A modelling kernel: geometry with attributes, the operations that shape it, curves and the surfaces made from them, exact booleans and distance fields. For procedural meshes, level tools and CAD-like tools; a renderer or a file format only reads the result.

`import std;` is enough; the modules load when a file names `std::modeling`.

## Rules

### Geometry
```edax
mut std::modeling::geometry g = std::modeling::geometry{};
u32 a = g.add_point(std::math::vec3::make(0.0, 0.0, 0.0));
...
g.add_polygon([a, b, c, d]);
std::modeling::handle color = g.add_attribute(std::modeling::owner::primitive, "Cd", 3, [1.0, 0.0, 0.0]);
g.set_vec3(color, 0, std::math::vec3::make(0.2, 0.4, 0.9));
```
- A `geometry` has **points** (a position each), **vertices** (a corner of a primitive, pointing at a point), **primitives** (polygons, or polylines for curves) and the **detail** (one value for the whole), kept in columns.
- Any of the four carries **attributes** (named columns of numbers 1 to 4 wide, integers or texts) and points and primitives carry **groups**. Adding and removing elements keeps them in step.
- **Standard names:** `normal_name` ("N"), `uv_name`, `uv2_name`, `color_name` ("Cd"), `alpha_name`, `material_name`, `part_name`; `hang_*` and `instance_*` for pieces a program hangs or instances; `collider_group` with `collider_shape_name`, `collider_cell_name` and `collider_part_name` for polygons that are collision shapes (`is_collider`).

### Operations
- Makers return new geometry (`box`, `grid`, `sphere`, `tube`, `line`, `circle`, ...), the others change what they are given (`transform`, `mirror`, `extrude`, `inset`, `fuse`, `triangulate`, `normals`, `uv_planar`, `uv_box`, `delete_primitives`, `set_material`). `merge` joins parts.
- Where an operation takes a `group`, it works on the elements of that group (`""`: all of them).
- Shapes are made around the origin with y up; polygons wind counter-clockwise seen from the side they face.
- `ray_hit` finds where a ray meets a polygon; `volume_of` is the volume of a closed shape.

### Curves
- A `curve` is a row of points, open or closed: `spline`, `spline_through`, `bezier`, `arc`, `circle_curve`, `polyline`; `resample`, `resample_by_length`, `length_of`.
- **`sweep(profile, path, settings)`** moves a profile along a path, **`loft`** joins sections, **`revolve`** turns a profile around the y axis. Profiles lie in the XY plane.

### Booleans
- **`boolean(a, b, op)`** is the union, difference or intersection of two closed shapes, exact (planar cuts through a BSP tree, after csg.js by Evan Wallace, MIT).
- Kept are positions, texture coordinates, each primitive's material and colour, and collider pieces. Cuts leave T-junctions: closed in volume, not edge by edge.

### Distance fields
- An `sdf` is a shape as the distance to its surface: `sdf_sphere`, `sdf_box`, `sdf_capsule`, `sdf_torus`, `sdf_cylinder`, combined with `sdf_combine` (smooth by a distance), moved with `sdf_moved`, roughened with `sdf_noisy`.
- **`mesh_sdf(field, cell)`** turns it into a closed quad mesh (surface nets) with normals from the field.

## Rationale
- **Columns, not objects.** Nothing is allocated per point or polygon, so operations run over plain arrays.
- **Attributes by name.** An operation doesn't need to know what a program stores on its geometry; it carries the columns along.
- **Plain functions.** The same operation is called from code and wrapped as a node of a graph.
