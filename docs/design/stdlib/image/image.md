# Images: `std::image`

`std::image` keeps images in memory and reads PNG, QOI and JPEG files and writes PNG and QOI, written in Edax with no outside library. The module is loaded when a program names `std::image` (or `std::ui`).

## Rules

### `rgba8`
- `std::image::rgba8` is `width`, `height` and `pixels`: `width * height * 4` bytes, 8-bit RGBA with straight alpha, rows top to bottom. Plain data: an image can be decoded on a worker thread and sent to the thread that uploads it.
- `rgba8::filled(w, h, r, g, b, a)`, `pixel(x, y)` (packed, r lowest), `set_pixel(x, y, packed)`.
- `picture.resized(w, h)`: the picture at another size. Shrinking averages the pixels each new pixel covers, weighted by alpha so transparent pixels don't darken edges; growing picks the nearest pixel. For logos and thumbnails drawn much smaller than their files (the UI's textures have no mipmaps).

### Decoding
| Function | Reads |
|---|---|
| `decode_png(file)` | PNG: grey, grey + alpha, RGB, RGBA, palette (1, 2, 4, 8 bits) with `tRNS` transparency, 8 and 16 bits per sample (16 bits keep the high byte). Not interlaced |
| `decode_qoi(file)` | QOI |
| `decode_jpeg(file)` | Baseline JPEG (photos, screenshots): grey or YCbCr, any chroma subsampling (4:4:4, 4:2:2, 4:2:0), restart markers. Chroma is sampled at the nearest position, not smoothed. Progressive and arithmetic-coded JPEG are `unsupported`, CMYK too |
| `decode(file)` | Any of them, told apart by the file's first bytes (a picture whose format isn't known in advance: a thumbnail, a wiki picture) |

- They return `std::result<rgba8, decode_error>`: `wrong_format` (not a file of that format), `damaged`, `unsupported` (interlaced PNG, progressive JPEG), `too_large` (above 32768 pixels a side).
- `inflate_zlib(data)` is the zlib/deflate decoder PNG uses (stored, fixed and dynamic Huffman blocks), for other formats that need it. Checksums are not verified. It reads through a 64-bit bit buffer and decodes with 11-bit tables whose entries hold a length's base and extra bits, or two literals at once; damaged or cut-off input fails without reading or writing out of bounds.

### Encoding
- `encode_png(image)`: RGBA, 8 bits, with **stored** deflate blocks: correct PNGs that every program reads, but not compressed. Meant for screenshots and tests.
- `encode_qoi(image)`: QOI, which compresses well and fast.

### At compile time
`std::image::decode_png(std::embed("logo.png"))` works in run-time code today. Decoding at compile time (pixels baked into the binary) waits for the faster compile-time evaluator (UI roadmap M8).

## Example
```edax
std::image::rgba8 logo = std::image::decode_png(std::embed("assets/logo.png"))?;
ui::texture t = renderer.upload(logo);

std::image::rgba8 shot = renderer.read_pixels(frame);
std::darray<u8> png = std::image::encode_png(shot);
```

## Rationale
- **One pixel format:** every decoder ends in 8-bit RGBA, so code that uses images (uploads, UI) has one case. Formats with more precision (HDR, 16-bit) will get their own types.
- **PNG, QOI and baseline JPEG in std:** a UI library needs icons and pictures without a package, and screenshots and photos are mostly JPEG. Progressive JPEG, KTX2 and other formats come as packages.
- **Stored blocks when writing PNG:** a compressing encoder is larger than the rest of the module; screenshots and test images don't need it.
