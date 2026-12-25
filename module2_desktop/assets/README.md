# The figure of the 3D view

| File | Content |
|---|---|
| `build_character.py` | makes the figure; the only source |
| `character.kgm` | the figure as the desktop program reads it |
| `character.blend` | the same figure with its skeleton, to look at in Blender; made by the script |

The figure is the project team's own work. The script starts from an empty scene: no scan, no
downloaded model, no asset library.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali

## How it is made

1. Tables of cross-sections (centimetres) give trunk, limbs, hands, feet and head the proportions
   of an adult of 1.75 m.
2. They are joined into one volume. Brush strokes (`body_strokes`) raise muscles, tendons and
   bones and press in the hollows between them.
3. The left half is meshed, reduced with smaller triangles at face, hands, feet, joints and
   outline, and mirrored to one closed surface.
4. Every vertex gets its joint weights and its ambient occlusion.

It is a neutral mannequin in one matte grey: no clothes, no hair, no intimate detail.

## How to rebuild

Blender 5.3; about four minutes and less than 2 GB of memory.

```bat
blender -b --factory-startup -P build_character.py
```

`-- --out other.kgm --no-blend --rays 32` writes a quick trial somewhere else. The script reads
the new file again and checks it. If a check fails, `character.kgm` stays as it was.
Edit the script, not the `.blend`: the next run overwrites it.

## Format of `character.kgm`

Little endian, no padding, metres. Y is up, the soles are at Y = 0, the figure looks towards +Z
and its left side is +X.

| Part | Bytes | Content |
|---|---|---|
| header | 24 | `KGM1`, then u32: version 1, materials, joints, vertices, indices |
| material | 32 each | name (16), sRGB colour 3 x f32, roughness f32 |
| joint | 40 each | name (24), parent i32 (-1 is the root, parents first), position 3 x f32 |
| vertex | 36 each | position 3 x f32, normal 3 x f32, joints 4 x u8, weights 4 x u8 (sum 255), material u8, occlusion u8 (255 is open), 2 zero bytes |
| index | 4 each | u32, three per triangle, counter-clockwise is the front |

The program finds the 19 joints by name and turns them about the X axis only. The figure stands
straight with hanging arms when no joint is turned.
