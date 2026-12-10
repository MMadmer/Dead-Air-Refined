# Texture maps of a material (1.7.0)

The maps the game's new content is made of - the new trees first, then whatever the renderer's physically based
shading brings - and how each is stored. The files are KTX2 (`vulkan-native/IMAGES.md`, section 6), made from
PNG, JPEG, TGA or BMP pictures by `tools/graphics/ktx2.py make`. The stock content keeps its DDS pairs
(`<name>`, `<name>_bump`, `<name>_bump#`), and so does a module (the editor bakes DDS).

## The set

| File | Map | Channels | Stored as | `make --map` |
| --- | --- | --- | --- | --- |
| `<name>.ktx2` | base colour | RGB: the surface's own colour, with no light, shade, highlight or occlusion in it; A: coverage for the alpha test, 1 when opaque | BC7, tagged sRGB | `color` (`--cutout` keeps the coverage of the test at 0.5 in every mip) |
| `<name>_n.ktx2` | normal | R: X along +U; G: Y along +V, down the picture (the convention of the game's bump maps); Z is rebuilt as sqrt(1 - X² - Y²) | BC5 | `normal` |
| `<name>_rma.ktx2` | surface | R: roughness (0 a mirror, 1 fully rough); G: metalness (0 or 1, between them only at a blend); B: ambient occlusion (1 open); A: height (1 the top; 1 when the surface has none) | BC7, linear | `rma` |
| `<name>_t.ktx2` | light through (leaves and other thin surfaces only) | R: the share of light that passes (0 none, 1 all) | BC4 | `mask` |

## Rules

- A set is whole: a material that has a normal map has the surface map too. A map that would be flat (no relief, a
  constant roughness) is still written, at a small size: a shader of the set reads every map of it.
- A photographed or scanned base colour is delit before it becomes a map: the light of the photograph is not the
  game's, and a shadow kept in it is shaded twice.
- A season's look of a material is the same set under `textures\seasons\<season>\` by the same names, as for a
  DDS texture (`texture_season_overlay`). A map the season does not change is not repeated there.
- Which shader reads which map is the shader's: the stock shaders read the stock pairs; a shader made for this set
  binds these files by these names. Until the renderer shades by roughness and metalness, such a shader takes the
  gloss of the stock lighting as 1 - roughness and reads the base colour as it is stored (the loader describes
  the sRGB tag as linear, IMAGES.md section 6).
