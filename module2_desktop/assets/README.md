# The figure of the 3D view

| File | Content |
|---|---|
| `build_character.py` | makes the figure; the only source |
| `character.kgm` | the figure as the desktop program reads it |
| `character.blend` | the same figure with its skeleton, to look at in Blender; made by the script |

The body starts from the base mesh of MPFB; everything after that is done by our script.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali

## Source and licence

| | |
|---|---|
| Source | [MPFB](https://github.com/makehumancommunity/mpfb2), release 2.0.18, commit `d0a32e57a7f915cb2f2b95410e2117648c7bbb7e` |
| Used | the base mesh, 16 shape targets, positions of the bones and the vertex weights of the default rig |
| Licence | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) (`LICENSE.md`, part C, of MPFB) |
| Not used | the program code of MPFB (GPL) |

The files of MPFB are not in this repository. The script downloads what is missing and compares
every file with the SHA-256 in its table `FILES`.

## How it is made

1. The shape targets are mixed to an athletic man of 1.75 m. Only the skin is kept.
2. The figure is stood upright with hanging arms, relaxed hands and closed eyes. The centre of the
   knee moves to the outer epicondyle of the femur, where the goniometer has its axis.
3. The mesh is refined and brush strokes along the skin bring out muscles, tendons and bones.
4. The left half is reduced, with smaller triangles where the shape needs them, and mirrored.
5. Every vertex gets its joint weights, its ambient occlusion and the swell of its muscle.

It is a neutral mannequin in one matte grey: no clothes, no hair, no intimate detail.

## How to rebuild

Blender 5.3; about one minute and 0.5 GB of memory.

```bat
blender -b --factory-startup -P build_character.py
```

The files of MPFB go to `build/mpfb`; `-- --source folder` takes them from another folder.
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
| vertex | 36 each | position 3 x f32, normal 3 x f32, joints 4 x u8, weights 4 x u8 (sum 255), material u8, occlusion u8 (255 is open), muscle u8, swell u8 |
| index | 4 each | u32, three per triangle, counter-clockwise is the front |

The program finds the 19 joints by name and turns them about the X axis only. The figure stands
straight with hanging arms when no joint is turned.

`muscle` is 0 (none), 1 quadriceps, 2 hamstrings, 3 calf, 4 gluteus, 5 biceps or 6 deltoid.
`swell` says how far the skin moves along its normal when this muscle works fully: 255 is 20 mm.
It ends at 0 at the border of every muscle.
