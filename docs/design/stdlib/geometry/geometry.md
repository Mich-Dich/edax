# Geometry: `std::geometry`

`std::geometry` is what mesh tools and renderers compute about triangle meshes: bounds today; statistics, the screen-space metrics of level of detail and the selection of a cluster hierarchy as the engine's mesh work needs them (see Gluttony's `docs/roadmap/mesh_detail.md`). It works on any vertex type: positions are read through an accessor, so a mesh is used where it is, without copying positions out.

```edax
struct vertex { std::math::vec3 position; std::math::vec3 normal; std::math::vec2 uv; }

auto position = [](vertex& v) { return v.position; };
std::math::aabb<f32>   box  = std::geometry::bounds(vertices.as_span(), position);
std::math::sphere<f32> part = std::geometry::bounding_sphere_of(vertices.as_span(), submesh_indices, position);
```

## Rules

### 1. Positions through an accessor
Every function takes the vertices as a span of any type `T` and a callable `F` that gives a vertex's position as a `std::math::vec3`. The accessor is called once or a few times per vertex and should only read a field.

### 2. Bounds

| Function | Gives |
|---|---|
| `bounds(vertices, position)` | The smallest axis-aligned box around every vertex; `std::math::aabb::empty()` for none |
| `bounds_of(vertices, indices, position)` | The same around the vertices `indices` name (one part of a shared vertex buffer) |
| `bounding_sphere(vertices, position)` | A sphere around every vertex: Ritter's construction, at most a few percent larger than the smallest sphere; a zero sphere at the origin for none |
| `bounding_sphere_of(vertices, indices, position)` | The same around the vertices `indices` name |

The shapes are `std::math`'s (see [Math](../math/math.md)), so the culling and intersection functions there take them directly.

## Rationale

- **An accessor, not a position stream:** engines keep positions inside an interleaved vertex struct. Taking a callable avoids copying positions into an array of their own for every query, and the compiler inlines it.
- **Ritter's sphere:** two passes over the vertices and a result close to the smallest sphere. The smallest sphere (Welzl's algorithm) costs more and gains a few percent, which bounds for culling and level-of-detail don't need.
- **A module of its own:** `std::math` is about values (vectors, shapes); `std::geometry` is about meshes (arrays of vertices and triangles) and grows with the algorithms on them.
