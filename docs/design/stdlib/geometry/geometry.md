# Geometry: `std::geometry`

`std::geometry` is what mesh tools and renderers compute about triangle meshes: bounds and what a triangle list says about its surface today; the screen-space metrics of level of detail and the selection of a cluster hierarchy as the engine's mesh work needs them (see Gluttony's `docs/roadmap/mesh_detail.md`). It works on any vertex type: positions are read through an accessor, so a mesh is used where it is, without copying positions out.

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

### 3. Triangle checks
`check_triangles(vertices, indices, position)` reads a triangle list (three indices per triangle; a last partial triangle is left out) and gives a `triangle_report`. Vertices at one position count as one vertex of the surface, so a seam where normals or texture coordinates split the vertices is no border.

| Field | Counts |
|---|---|
| `triangles` | The triangles of the list |
| `degenerate` | Triangles with two corners at one position, without area, or with an index past the vertices |
| `duplicate` | Triangles over the same three positions as an earlier one, in either winding |
| `open_edges` | Edges of one triangle only: borders and holes; 0 for a closed surface |
| `non_manifold_edges` | Edges of three triangles or more |
| `unused_vertices` | Vertices no triangle uses |
| `split_vertices` | Vertices at the position of another one |

```edax
std::geometry::triangle_report r = std::geometry::check_triangles(vertices.as_span(), indices.as_span(), position);
bool watertight = r.open_edges == 0 && r.non_manifold_edges == 0;
```

The work is O(n log n): positions, edges and triangles are sorted, nothing is hashed, and the memory is a few arrays as long as the vertices and the indices.

### 4. Screen metrics and level-of-detail selection
What a renderer decides per object or per cluster, and what tools draw as curves: these functions are the CPU twins of the shaders (Gluttony's `forward_plus` culling uses the same formulas and constants).

| Function | Gives |
|---|---|
| `view_metrics::perspective(eye, fov, near, height)` | A point of view: the eye, `projection_scale` (cot(fov / 2), the projection's `[1][1]`), the near plane, the viewport's height in pixels |
| `projected_size(sphere, view)` | The sphere's size on screen as a fraction of the viewport's height: `r · P11 / max(d, near)` |
| `projected_error(sphere, error, view)` | An error of `error` units at the sphere, as a fraction of the height: `error / max(d − r, near) · P11 / 2` (meshoptimizer's clusterlod); `f32::max` stays `f32::max` |
| `select_level(screen_sizes, size, cull_size)` | The level drawn at `size`: the highest level `i` with `size <= screen_sizes[i]` (level 0's entry isn't read); `none` below `cull_size` |
| `screen_size_for_error(relative_error, pixel_error)` | Where a level with `relative_error` (its error divided by the mesh's sphere radius) can take over showing at most `pixel_error` pixels at `reference_height` (1080): `2 · pixel_error / (1080 · relative_error)` |

`reference_height` is 1080: pixel errors of levels and clusters are given at 1080 pixels of height and scale with the screen.

### 5. Backface cones
`cone_of(vertices, indices, position)` gives the cone the normals of a cluster's triangles lie in (meshoptimizer's spelling: the axis is the normalized mean of the normals, the cutoff `sqrt(1 − m²)` for the smallest dot product `m`; a cone over 90 degrees is none, `cutoff = 1`). `facing_away(cone, sphere, eye)` is the test that skips a cluster whose every triangle faces away: `dot(c − eye, axis) >= cutoff · |c − eye| + r`.

### 6. The cluster cut
A cluster hierarchy (meshoptimizer's clusterlod) is drawn as a cut: a cluster is in it when the error of the simplification that made it is at most the threshold on screen and the error of the one that replaces it is over it. Exactly one version of every piece of surface passes, so there are no holes and no overlaps.

| Function | Gives |
|---|---|
| `cut_cluster` | A cluster as the cut sees it: `own` sphere and `own_error` (0 for source triangles), `parent` sphere and `parent_error` (`f32::max` when nothing replaces it), its `triangles` |
| `in_cut(cluster, view, threshold)` | Whether it is drawn at `threshold` (a fraction of the height) |
| `measure_cut(clusters, view, threshold)` | How many clusters and triangles the cut draws |
| `collect_cut(clusters, view, threshold)` | The indices of the clusters in the cut |
| `depth_pyramid::build(depth, width, height)` | A depth pyramid (hierarchical Z) of a depth image: each level half the size, rounded up, with the farthest depth under each texel (an odd level's last row and column take the one left over); `level_width`, `level_height`, `offset`, `at` |
| `pyramid.hides(sphere, view_projection, eye, near)` | Whether a sphere is behind what the depths show: its screen rectangle is read at the level where it covers at most 2 × 2 texels; never hidden with the eye in or near it or with part of it behind the eye. The test a renderer's occlusion culling makes |
| `traverse_cut(nodes, clusters, root, view, threshold)` | The same clusters, sorted, found by going down a hierarchy (`cut_node`: a sphere, the largest error of what replaces anything under it, children or a leaf's group of clusters) only where the error on screen is over the threshold: far fewer tested. The CPU twin of a renderer's hierarchy passes |
| `level_color(level)`, `cluster_color(index)` | Debug colours: distinct neighbours, the same hash and hues as the shaders' |

```edax
std::geometry::view_metrics view = std::geometry::view_metrics::perspective(eye, std::math::deg(60.0), 0.1, 1080.0);
std::geometry::cut_measure drawn = std::geometry::measure_cut(clusters.as_span(), view, 1.0 / std::geometry::reference_height);
```

## Rationale

- **An accessor, not a position stream:** engines keep positions inside an interleaved vertex struct. Taking a callable avoids copying positions into an array of their own for every query, and the compiler inlines it.
- **Ritter's sphere:** two passes over the vertices and a result close to the smallest sphere. The smallest sphere (Welzl's algorithm) costs more and gains a few percent, which bounds for culling and level-of-detail don't need.
- **Positions, not indices, for the surface:** imported meshes split a vertex wherever its normal or texture coordinate changes. Counting edges by index would report every such seam as open; welding by exact position reports only real borders and holes.
- **CPU twins of the shaders:** the editor's curves, the analysis and the tests use the same functions the GPU selection is written after, so a difference between what a tool predicts and what the renderer draws is a bug in one of them, found by comparing.
- **Rotation-invariant errors:** the projected error ignores the perspective's distortion towards the screen's edges (as clusterlod does), so a cluster's choice doesn't change when the camera only turns, and neighbouring clusters decide alike.
- **A module of its own:** `std::math` is about values (vectors, shapes); `std::geometry` is about meshes (arrays of vertices and triangles) and grows with the algorithms on them.
