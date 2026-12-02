# GPU data layouts: `std::graphics::layout`

A plain struct is what a program sends to the GPU: vertices, instances, particles, splats, voxels, BVH nodes, light lists, camera constants. `std::graphics::layout` reads such a struct by reflection and says what it is to the GPU, which formats and vertex locations its fields have, and whether a buffer block's rules put its fields where the struct has them. Nothing in it is about triangles or meshes, and nothing is tied to one graphics API: the backends read its descriptions.

```edax
namespace layout = std::graphics::layout;

@layout::block{ .rules = layout::rules::std430 }        // a storage buffer of splats, checked here
struct splat {
    std::math::vec3 position = default;
    f32             opacity = 0.0;
    std::math::quat rotation = default;
    std::math::vec3 scale = default;
    @layout::as{ .format = layout::format::of(layout::component::unorm8, 4) }
    u32             color = 0;                          // std::math::pack::unorm8(...)
}

mut vk::graphics_pipeline_desc d = vk::graphics_pipeline_desc{ .topology = vk::VK_PRIMITIVE_TOPOLOGY_POINT_LIST, ... };
d.add_stream<splat>(0, vk::input_rate::per_instance);  // or the same struct as instance data
```

## Rules

### What a field is
A field's type says what it is to the GPU:

| Type | To the GPU |
|---|---|
| `f16`, `f32`, `f64`, `i8` ... `u64` | One component |
| `std::math::vec2`/`vec3`/`vec4`/`quat`, a struct with `@layout::vector` | A vector: 2 to 4 components of its fields' number type, no padding |
| `std::math::mat2`/`mat3`/`mat4`/`mat4x3`, a struct with `@layout::matrix` | A matrix: its fields are the columns, each a vector |
| `std::array<T, N>` | N of T |
| Another struct | A structure: in a buffer it keeps its own layout; as a vertex stream its fields become attributes of their own |

- `@layout::as{ .format = ... }` reads a field's bytes in another format: a `u32` holding four `unorm8` (a packed colour, see `std::math::pack`), a `u16` holding a half float. The field's size must be the format's, or a multiple of it (an array of them).
- `bool`, pointers, references and classes have no GPU form. Describing a struct with one is a compile error naming the field, unless the field has `@layout::skip`.
- A program's own math types work without the std ones: `@layout::vector struct float3 { f32 x; f32 y; f32 z; }`.

### Formats
`layout::format` is `component` × `count`: `{ float32, 3 }` is a vec3, `{ unorm8, 4 }` a packed colour. The components are the number types, the normalized integers (`unorm8`, `snorm8`, `unorm16`, `snorm16`: read as floats from 0 to 1 or -1 to 1) and the packed `unorm10a2` / `snorm10a2` (four components in 32 bits). `bytes()`, `component_bytes()` and `is_integer()` answer for a format; `vulkan_format(f)` gives its `VkFormat` (0 when Vulkan has none) and `opengl_attribute_of(f)` what `glVertexAttribPointer` takes (size, type, normalized, and whether it is `glVertexAttribIPointer` or `glVertexAttribLPointer`).

### Descriptions
- `layout::of<T>()` is the struct as the GPU sees it, at compile time: its size, alignment and fields (nested structs and arrays of structs flattened, in order), each with its offset, format, columns (matrices), elements (arrays), strides and first vertex location. At most 32 fields.
- **Vertex locations** follow field order; a matrix takes one location per column and an array one per element. `@layout::location{ .index = n }` puts a field at `n`, and the ones after it continue from there. `@layout::skip` fields aren't attributes and take no location: they are CPU-side data the shaders don't read.
- A description is a compile-time value that can be used at run time too (`compile_time layout::description d = layout::of<T>();`).
- `field.format` is what the field is read as; `field.stored` is the format of its own type (a `u32` read as `unorm8` × 4 is still a `uint` in a buffer block).
- Backends read descriptions: Vulkan's `graphics_pipeline_desc.add_stream<T>(binding, rate)` (see [Vulkan helpers](vulkan.md)); for OpenGL, `opengl_attribute_of` per field.

### Buffer block rules
Data copied to a buffer as it is must have its fields where the shader's block layout expects them:

| `layout::rules` | Where it applies | What differs from a plain struct |
|---|---|---|
| `scalar` | Vulkan with scalarBlockLayout (the helpers' device enables it), Slang's scalar layout | Nothing: every value at a multiple of its component size |
| `std430` | GLSL storage buffers and push constants | vec3 and vec4 at multiples of 16 bytes (for f32), vec2 at 8; matrix columns like vectors; structs at their largest member's alignment |
| `std140` | GLSL uniform buffers | As std430, and arrays, matrix columns and structs at multiples of 16 bytes |

- `@layout::block{ .rules = ... }` on a struct checks it where it is declared (std430 when no rules are given). A field in the wrong place is a compile error that names it, where it is, where the rules put it and why, and how to fix it:
  ```
  error[E4210]: 'light.color' (std::math::vec3<f32>) is at byte 4, but std430 puts it at byte 16:
  a 3-component vector is aligned like a 4-component one; add 12 bytes of padding before it, or reorder the fields
  ```
  Arrays whose elements are a different distance apart, matrices whose columns are (a `mat3` in std430), and structs whose size isn't a multiple of their alignment (an array of them would be spaced differently) are errors too.
- `layout::fits<T>(rules)` is the same check as a function (`compile_time bool ok = layout::fits<T>(layout::rules::std140);`). `alignment_in<T>(rules)` and `size_in<T>(rules)` give the numbers.
- The errors are reported in the program's code, not in the library (`@std::diagnostic_frame`).

### Loading
The module is loaded when a program names `std::graphics::layout` or `std::graphics::vulkan`. It doesn't need `std::math`: std's vector and matrix types are recognized by name.

## Rationale
- **One struct, every use:** vertex streams are only one way data reaches a GPU. Point clouds, Gaussian splats, voxel and SDF renderers, particle simulations, ray tracers and meshlet pipelines read the same kind of struct from storage buffers or push constants. Describing the struct, not a "vertex", keeps the module useful to every kind of renderer, and the same struct can move from a vertex stream to a storage buffer without a second definition.
- **Reflection instead of a declaration language:** the struct the program fills is the description, so the CPU side can't drift from it. The shader side is checked against it at compile time: [`std::graphics::spirv`](spirv.md) compares the compiled SPIR-V's inputs, blocks and push constants with the Edax structs.
- **Checks at the declaration:** a std430 mistake is a classic silent bug (the GPU reads garbage). `@layout::block` turns it into a compile error with the fix, where the struct is written.
- **Formats as component × count:** small, open to new components, and mapped to each API by a function, so a backend for another API (Metal, Direct3D, a software rasterizer) needs only its own mapping.
