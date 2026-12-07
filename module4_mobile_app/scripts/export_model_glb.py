"""
Exports the rigged character for the mobile 3D view (Blender script).

Usage (from module4_mobile_app/):
    blender -b assets/models/lowpolyboy.blend --python scripts/export_model_glb.py -- assets/models/lowpolyboy.glb
    node scripts/build-web-bundles.js

Removes the scene camera, lights and floor, the IK helper bones and their
constraints (the app poses every bone itself), and the subdivision
modifier (level 0 in the source file), then writes a skinned GLB without
animations. One material per mesh so the app can colour body and eyes.

Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
"""
import bpy, sys
out = sys.argv[sys.argv.index('--')+1]
for n in ['Camera','Lamp','Lamp.001','Lamp.002','Lamp.003','Plane']:
    o = bpy.data.objects.get(n)
    if o: bpy.data.objects.remove(o, do_unlink=True)
arm = bpy.data.objects['metarig']
for pb in arm.pose.bones:
    for c in list(pb.constraints): pb.constraints.remove(c)
    pb.rotation_mode = 'QUATERNION'; pb.rotation_quaternion = (1,0,0,0); pb.location=(0,0,0); pb.scale=(1,1,1)
bpy.context.view_layer.objects.active = arm
bpy.ops.object.mode_set(mode='EDIT')
for n in ['shin.L.001','thigh.L.001','shin.R.001','thigh.R.001']:
    eb = arm.data.edit_bones.get(n)
    if eb: arm.data.edit_bones.remove(eb)
bpy.ops.object.mode_set(mode='OBJECT')
body = bpy.data.objects['body']
for m in list(body.modifiers):
    if m.type == 'SUBSURF': body.modifiers.remove(m)
for n in ['body','Sphere','Sphere.001']:
    o = bpy.data.objects[n]
    mat = bpy.data.materials.new(n + '_mat'); o.data.materials.clear(); o.data.materials.append(mat)
bpy.ops.export_scene.gltf(filepath=out, export_format='GLB', export_yup=True, export_skins=True,
    export_animations=False, export_apply=False, export_materials='EXPORT', export_normals=True,
    export_texcoords=False, export_cameras=False, export_lights=False)
print('EXPORTED', out)
