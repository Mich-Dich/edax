# SPIR-V: `std::graphics::spirv`

A shader and the program that feeds it describe the same data twice: the shader's inputs and blocks, the program's structs. `std::graphics::spirv` reads what a compiled shader declares and checks it against the program's structs: at compile time for SPIR-V the program embeds, so a field in the wrong place or of the wrong kind is a compile error in the program, not wrong pixels; at run time for SPIR-V compiled or loaded while the program runs.

```edax
namespace spirv = std::graphics::spirv;

compile_time spirv::reflection mesh_vs = spirv::reflect(std::embed("../shaders/mesh.vert.spv"));
compile_time spirv::reflection splat_cs = spirv::reflect(std::embed("../shaders/splats.comp.spv"));

compile_time bool streams = spirv::check_vertex_input<vertex, instance>(mesh_vs);
compile_time bool splats  = spirv::check_block<splat>(splat_cs, 0, 1);      // set 0, binding 1
compile_time bool push    = spirv::check_push_constants<cull_push>(splat_cs);
```

Embedded `.spv` files come from the build: `std::build::shaders` compiles them as steps, and `std::embed` finds them by their source's path (see [Edax as a Build System](../../build/build-system.md), "Shaders"). Shaders compiled while the program runs come from [`std::graphics::shaders`](shaders.md).

## Rules

### Reflection
`spirv::reflect(bytes)` reads SPIR-V at compile time (edaxc reads it itself; bytes that aren't SPIR-V are a compile error) and returns a `reflection` of the module's first entry point:

| Field | What |
|---|---|
| `stage`, `entry` | `vertex`, `fragment`, `compute`, `task`, `mesh`, `geometry`, the tessellation and ray-tracing stages; the entry point's name |
| `inputs`, `outputs` (`input_count`, `output_count`) | The variables with a location: name, location, `value_type`. Built-ins (`gl_Position`) aren't listed |
| `blocks` (`block_count`) | Uniform blocks, storage blocks and the push constants: name, `kind`, set, binding, size, and the members |

- A `value_type` is the kind of number (`floating`, `signed_integer`, `unsigned_integer`, `boolean`), its width in bits, the components (vectors), columns (matrices, with `matrix_stride` and `row_major`), and the array length and `array_stride` (`u32::max` for a runtime-sized array).
- A block's members are flattened: `light.color`, `lights[1].color`. A storage block that ends in a runtime-sized array of structs (`Splat splats[];`) lists the element's members last, from `first_element` on, at offsets within the element, `element_stride` apart.
- Names come from the SPIR-V's debug names (glslang and slangc keep them); unnamed ones are empty.

### Checks
- **`check_vertex_input<T, U, V>(m)`** (one to three streams, in the order `add_stream` adds them): every input location of the vertex shader `m` must be given by a field (see [GPU data layouts](layout.md) for the locations), of the same kind of number: a `float` input takes `f16`, `f32` and the normalized formats, an `int` or `uint` input the integers of that sign, a `double` input `f64`. A field the shader doesn't read is a warning (`std::graphics::spirv::unread_attribute`).
- **`check_block<T>(m, set, binding)`** and **`check_push_constants<T>(m)`**: the block's members and `T`'s fields must match one for one: the same offsets, kinds and widths of numbers, vector sizes, matrix columns and column strides, array lengths and strides. For a block that ends in a runtime array of structs, `T` is the element and its size must be the element stride. A block bigger than `T` is an error; `T` may have padding at its end.
- Every check is a compile error in the program's code naming both sides:
  ```
  error[E4210]: 'push.viewport' has 3 components, but 'Push.viewport' of the shader has 2 (a vec2)
  error[E4210]: 'raw_point.color' (u32 x 1) gives location 1, but the shader reads it as float ('color')
  ```
- `@layout::skip` fields are left out of both checks.

### At run time: `module`
SPIR-V the program gets while it runs (compiled by [`std::graphics::shaders`](shaders.md), read from a file or a pack) is a `spirv::module`:
```edax
spirv::module vs = spirv::module::read(bytes)?;      // or ::from(darray), or a compiler's result
vs.verify_vertex_input<vertex, instance>()?;
vs.verify_block<splat>(0, 1)?;
vk::shader<vk13> s = vk::shader<vk13>::make(gpu, vs.bytes())?;
```
- `read` copies the bytes, `from` takes them; bytes that aren't SPIR-V are an error.
- `info()` is the same `reflection` as `reflect` gives at compile time, with the names as places in the module's words: `text_at(v.name_word)`. Members' `name_word` is the member's own name (`color`), not the flattened one.
- `verify_vertex_input<T, U, V>()`, `verify_block<T>(set, binding)` and `verify_push_constants<T>()` apply the same rules as the compile-time checks and return the message as the error. The rules are written once, so both always agree.

### Loading
The module is loaded when a program names `std::graphics::spirv`; it loads `std::graphics::layout` with it.

## Rationale
- **Check the compiled SPIR-V, not the source:** GLSL, HLSL and Slang all end as SPIR-V, with the layout the compiler actually chose (std140, std430, scalar, or an explicit offset). Checking that is checking what the GPU will read, whatever the shading language.
- **Shaders stay hand-written:** generating shader declarations from Edax would tie every renderer to one shading language and one style. The check lets each renderer write its shaders its own way and still have one source of truth for the data.
- **At compile time, read by edaxc:** a module is a few thousand words; reading it in the compiler is instant, and the checks themselves are ordinary Edax code over the reflection, so a renderer can write its own (descriptor sets for its bindless tables, a mesh shader's payload).
