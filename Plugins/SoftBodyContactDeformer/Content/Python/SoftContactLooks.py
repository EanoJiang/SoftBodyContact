import unreal as u
assets=u.EditorAssetLibrary
def save(obj):
    assert assets.save_loaded_asset(obj,False)
    print('SoftContact saved',obj.get_path_name())

def material(skin,ghost=False,cut=False,wire_data=None):
    name='M_SoftContact'+('Skin_ArmCutout' if cut else 'Skin' if skin else 'ColliderGhost' if ghost else 'Collider')
    folder='/Game/Hero/Looks'
    full=folder+'/'+name
    m=u.load_asset(full) if assets.does_asset_exist(full) else u.AssetToolsHelpers.get_asset_tools().create_asset(name,folder,u.Material,u.MaterialFactoryNew())
    lib=u.MaterialEditingLibrary
    lib.delete_all_material_expressions(m)
    def expr(cls,x,y,**kw):
        a=lib.create_material_expression(m,cls,x,y)
        for k,v in kw.items():a.set_editor_property(k,v)
        return a
    if skin:
        m.set_editor_property('used_with_skeletal_mesh',True)
        m.set_editor_property('used_with_mesh_deformer',True)
        m.set_editor_property('used_with_morph_targets',True)
        vc=expr(u.MaterialExpressionVertexColor,-1100,-450)
        if cut:
            m.set_editor_property("blend_mode",u.BlendMode.BLEND_MASKED)
            assert lib.connect_material_property(vc,"G",u.MaterialProperty.MP_OPACITY_MASK)
        alpha=expr(u.MaterialExpressionScalarParameter,-1100,0,parameter_name="HeatmapAlpha",default_value=0)
        wire=expr(u.MaterialExpressionScalarParameter,-1100,190,parameter_name="WireframeAlpha",default_value=0)
        texture,channel=wire_data
        tex=expr(u.MaterialExpressionTextureSampleParameter2D,-1100,-245,texture=texture,parameter_name="QuadWireTexture",sampler_type=u.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE,const_coordinate=channel)
        code="""float3 clay=lerp(float3(.68,.67,.65),float3(.06,.065,.075),.72*Wire*Grid);
float3 rgb=lerp(float3(.05,.14,.22),float3(.025,.65,.62),smoothstep(0,.26,V));
rgb=lerp(rgb,float3(1,.71,.12),smoothstep(.26,.65,V));
rgb=lerp(rgb,float3(1,.105,.025),smoothstep(.65,1,V));
return lerp(clay,rgb,Heat);"""
        args=[("V",vc,"R"),("Wire",wire,""),("Grid",tex,"R"),("Heat",alpha,"")]
        inputs=[]
        for key,_,_ in args:
            item=u.CustomInput()
            item.set_editor_property("input_name",key)
            inputs.append(item)
        base=expr(u.MaterialExpressionCustom,-480,-180,inputs=inputs,code=code,output_type=u.CustomMaterialOutputType.CMOT_FLOAT3)
        for key,node,output in args:
            assert lib.connect_material_expressions(node,output,base,key)
    else:
        base=expr(u.MaterialExpressionVectorParameter,-320,-160,parameter_name='Tint',default_value=u.LinearColor(.035,.057,.093,1))
    assert lib.connect_material_property(base,'',u.MaterialProperty.MP_BASE_COLOR)
    for i,(prop,v) in enumerate([(u.MaterialProperty.MP_ROUGHNESS,.45),(u.MaterialProperty.MP_SPECULAR,.45)]):
        value=expr(u.MaterialExpressionConstant,-720,400+i*180,r=v)
        if skin:
            blend=expr(u.MaterialExpressionLinearInterpolate,-320,400+i*180,const_b=1 if i==0 else 0)
            assert lib.connect_material_expressions(value,'',blend,'A')
            assert lib.connect_material_expressions(alpha,'',blend,'Alpha')
            value=blend
        assert lib.connect_material_property(value,'',prop)
    if ghost:
        m.set_editor_property('blend_mode',u.BlendMode.BLEND_TRANSLUCENT)
        opacity=expr(u.MaterialExpressionConstant,-500,400,r=.32)
        edge=expr(u.MaterialExpressionFresnel,-500,600)
        assert lib.connect_material_property(opacity,'',u.MaterialProperty.MP_OPACITY)
        assert lib.connect_material_property(edge,'',u.MaterialProperty.MP_EMISSIVE_COLOR)
    # NullRHI saves expressions. The rendering process compiles their shaders.
    save(m)
    return m

def _generate_beveled_meshes():
    import math
    from pathlib import Path
    tmp_dir = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / 'GeneratedMeshes'
    tmp_dir.mkdir(parents=True, exist_ok=True)
    tools = u.AssetToolsHelpers.get_asset_tools()
    folder = '/Game/Hero/Looks'

    def import_obj(obj_path, asset_name):
        task = u.AssetImportTask()
        task.filename = str(obj_path)
        task.destination_path = folder
        task.destination_name = asset_name
        task.automated = True
        task.replace_existing = True
        task.save = True
        task.factory = u.FbxFactory()
        opt = u.FbxImportUI()
        opt.automated_import_should_detect_type = False
        opt.mesh_type_to_import = u.FBXImportType.FBXIT_STATIC_MESH
        opt.import_as_skeletal = False
        opt.import_materials = False
        opt.import_textures = False
        sm_data = opt.static_mesh_import_data
        sm_data.combine_meshes = True
        sm_data.auto_generate_collision = False
        sm_data.convert_scene = False
        sm_data.force_front_x_axis = False
        sm_data.normal_import_method = u.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS
        task.options = opt
        tools.import_asset_tasks([task])
        sm = u.load_asset(f'{folder}/{asset_name}')
        assert sm is not None, f'Failed to import {asset_name}'
        save(sm)
        return sm

    # 1. SM_SoftContactRoundedBox: 100cm cube (half=50cm) with exact bevel ratio 0.28/3.6 (r=3.89cm)
    #    Built as a high-res normalized cube-sphere mapped onto the rounded-box SDF surface with exact analytic normals!
    box_obj = tmp_dir / 'SM_SoftContactRoundedBox.obj'
    half = 50.0
    bevel = 50.0 * (0.28 / 3.6)
    inner = half - bevel
    seg = 18
    verts, norms, faces = [], [], []

    def push_face(ax_u, ax_v, ax_n):
        base_idx = len(verts) + 1
        for iy in range(seg + 1):
            ty = -1.0 + 2.0 * iy / seg
            for ix in range(seg + 1):
                tx = -1.0 + 2.0 * ix / seg
                # Concentrate subdivisions near the beveled edges for silky corner silhouettes
                def warp(t):
                    s = 1.0 if t >= 0.0 else -1.0
                    a = abs(t)
                    return s * (0.72 * a + 0.28 * a * a * a)
                wx, wy = warp(tx), warp(ty)
                p = [ax_n[k] + wx * ax_u[k] + wy * ax_v[k] for k in range(3)]
                # Project direction onto inner box + bevel normal
                clamped = [max(-inner, min(inner, p[k] * half)) for k in range(3)]
                d = [p[k] * half - clamped[k] for k in range(3)]
                dl = math.sqrt(d[0]*d[0] + d[1]*d[1] + d[2]*d[2])
                if dl < 1e-6:
                    n = [ax_n[0], ax_n[1], ax_n[2]]
                else:
                    n = [d[0]/dl, d[1]/dl, d[2]/dl]
                pos = [clamped[k] + n[k] * bevel for k in range(3)]
                verts.append((pos[0], -pos[1], pos[2]))
                norms.append((n[0], -n[1], n[2]))
        stride = seg + 1
        for iy in range(seg):
            for ix in range(seg):
                a = base_idx + iy * stride + ix
                b = a + 1
                c = a + stride + 1
                d_i = a + stride
                # Reverse winding to account for OBJ Y-flip -> UE left-handed
                faces.append((a, d_i, c))
                faces.append((a, c, b))

    # 6 faces with right-handed (u x v = n)
    push_face((1, 0, 0), (0, 1, 0), (0, 0, 1))
    push_face((1, 0, 0), (0, -1, 0), (0, 0, -1))
    push_face((0, 1, 0), (0, 0, 1), (1, 0, 0))
    push_face((0, -1, 0), (0, 0, 1), (-1, 0, 0))
    push_face((-1, 0, 0), (0, 0, 1), (0, 1, 0))
    push_face((1, 0, 0), (0, 0, 1), (0, -1, 0))

    lines = ['# Procedural RoundedBox matching SoftContact RoundedBox SDF', 'vt 0.0 0.0']
    for v in verts:
        lines.append(f'v {v[0]:.4f} {v[1]:.4f} {v[2]:.4f}')
    for n in norms:
        lines.append(f'vn {n[0]:.6f} {n[1]:.6f} {n[2]:.6f}')
    for a, b, c in faces:
        lines.append(f'f {a}/1/{a} {b}/1/{b} {c}/1/{c}')
    box_obj.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    import_obj(box_obj, 'SM_SoftContactRoundedBox')

    # 2. SM_SoftContactCapsule: Radius = 40cm (scaled 0.1 -> 4cm), HalfHeight = 95cm (span=55cm, total=190cm)
    cap_obj = tmp_dir / 'SM_SoftContactCapsule.obj'
    rad = 40.0
    span = 55.0
    slices = 32
    hemi_rings = 10
    c_verts, c_norms, c_faces = [], [], []
    profile = []
    # Top hemisphere (theta from 0 to pi/2)
    for r in range(hemi_rings + 1):
        ang = 0.5 * math.pi * r / hemi_rings
        profile.append((rad * math.sin(ang), span + rad * math.cos(ang), math.sin(ang), math.cos(ang)))
    # Bottom hemisphere (theta from pi/2 to pi)
    for r in range(hemi_rings + 1):
        ang = 0.5 * math.pi + 0.5 * math.pi * r / hemi_rings
        profile.append((rad * math.sin(ang), -span + rad * math.cos(ang), math.sin(ang), math.cos(ang)))
    for pr, pz, nr, nz in profile:
        for s in range(slices + 1):
            phi = 2.0 * math.pi * s / slices
            cp, sp = math.cos(phi), math.sin(phi)
            c_verts.append((pr * cp, -pr * sp, pz))
            c_norms.append((nr * cp, -nr * sp, nz))
    stride = slices + 1
    for r in range(len(profile) - 1):
        for s in range(slices):
            a = 1 + r * stride + s
            b = a + 1
            c = a + stride + 1
            d_i = a + stride
            c_faces.append((a, b, c))
            c_faces.append((a, c, d_i))
    clines = ['# Procedural Capsule matching SoftContact Capsule SDF', 'vt 0.0 0.0']
    for v in c_verts:
        clines.append(f'v {v[0]:.4f} {v[1]:.4f} {v[2]:.4f}')
    for n in c_norms:
        clines.append(f'vn {n[0]:.6f} {n[1]:.6f} {n[2]:.6f}')
    for a, b, c in c_faces:
        clines.append(f'f {a}/1/{a} {b}/1/{b} {c}/1/{c}')
    cap_obj.write_text('\n'.join(clines) + '\n', encoding='utf-8')
    import_obj(cap_obj, 'SM_SoftContactCapsule')


def studio_environment_materials():
    folder = '/Game/Hero/Looks'
    tools = u.AssetToolsHelpers.get_asset_tools()
    lib = u.MaterialEditingLibrary

    def get_or_create(name):
        full = f'{folder}/{name}'
        m = u.load_asset(full) if assets.does_asset_exist(full) else tools.create_asset(name, folder, u.Material, u.MaterialFactoryNew())
        lib.delete_all_material_expressions(m)
        return m

    def expr(m, cls, x, y, **kw):
        a = lib.create_material_expression(m, cls, x, y)
        for k, v in kw.items():
            a.set_editor_property(k, v)
        return a

    # 1. GASP StyleIndex=0 Dark-Gray World-Aligned Studio Grid Floor (matches L_GuitarInteractionTest)
    floor_mat = get_or_create('M_SoftContactStudioFloor')
    floor_mat.set_editor_property('shading_model', u.MaterialShadingModel.MSM_DEFAULT_LIT)
    wpos = expr(floor_mat, u.MaterialExpressionWorldPosition, -920, -140)
    cpos = expr(floor_mat, u.MaterialExpressionCameraPositionWS, -920, 40)
    inp_w = u.CustomInput(); inp_w.set_editor_property('input_name', 'WPos')
    inp_c = u.CustomInput(); inp_c.set_editor_property('input_name', 'CamPos')
    floor_code = """
float2 p = WPos.xy;
float dist = length(WPos.xy - CamPos.xy);

// Anti-aliased world-aligned 3-tier GASP grid (50 / 100 / 400 cm) + intersection crosses
float2 d50  = abs(frac(p / 50.0  - 0.5) - 0.5) / max(fwidth(p / 50.0),  1e-4);
float2 d100 = abs(frac(p / 100.0 - 0.5) - 0.5) / max(fwidth(p / 100.0), 1e-4);
float2 d400 = abs(frac(p / 400.0 - 0.5) - 0.5) / max(fwidth(p / 400.0), 1e-4);

float g50  = 1.0 - saturate(min(d50.x,  d50.y)  - 0.15);
float g100 = 1.0 - saturate(min(d100.x, d100.y) - 0.35);
float g400 = 1.0 - saturate(min(d400.x, d400.y) - 0.65);

// Subtle GASP intersection crosshairs at 100 cm corners
float2 cell = abs(frac(p / 100.0 + 0.5) - 0.5) * 100.0;
float crossX = step(cell.x, 7.0) * (1.0 - saturate(cell.y / max(fwidth(p.y) * 1.4, 0.35)));
float crossY = step(cell.y, 7.0) * (1.0 - saturate(cell.x / max(fwidth(p.x) * 1.4, 0.35)));
float crossMask = saturate(max(crossX, crossY));

float nearFade = 1.0 - smoothstep(260.0, 950.0, dist);
float midFade  = 1.0 - smoothstep(650.0, 2600.0, dist);
float farFade  = 1.0 - smoothstep(1100.0, 4200.0, dist);

// Dark neutral charcoal base matching TLOU2_PLayGuitar L_GuitarInteractionTest StyleIndex=0
float3 baseCol = float3(0.032, 0.034, 0.037);
float3 lineSub = float3(0.056, 0.059, 0.064);
float3 lineMid = float3(0.095, 0.100, 0.108);
float3 lineMaj = float3(0.145, 0.152, 0.162);

float3 col = baseCol;
col = lerp(col, lineSub, g50 * 0.45 * nearFade);
col = lerp(col, lineMid, g100 * 0.72 * midFade);
col = lerp(col, lineMaj, saturate(g400 * 0.80 + crossMask * 0.38 * nearFade) * farFade);

// Smooth radial floor blend toward neutral horizon charcoal so there is no hard cutoff
float horizonFade = smoothstep(1400.0, 5200.0, dist);
return lerp(col, float3(0.028, 0.030, 0.033), horizonFade);
"""
    floor_base = expr(floor_mat, u.MaterialExpressionCustom, -420, -120,
                      inputs=[inp_w, inp_c], code=floor_code,
                      output_type=u.CustomMaterialOutputType.CMOT_FLOAT3)
    assert lib.connect_material_expressions(wpos, '', floor_base, 'WPos')
    assert lib.connect_material_expressions(cpos, '', floor_base, 'CamPos')
    assert lib.connect_material_property(floor_base, '', u.MaterialProperty.MP_BASE_COLOR)
    assert lib.connect_material_property(expr(floor_mat, u.MaterialExpressionConstant, -420, 120, r=0.66), '', u.MaterialProperty.MP_ROUGHNESS)
    assert lib.connect_material_property(expr(floor_mat, u.MaterialExpressionConstant, -420, 240, r=0.26), '', u.MaterialProperty.MP_SPECULAR)
    assert lib.connect_material_property(expr(floor_mat, u.MaterialExpressionConstant, -420, 360, r=0.0), '', u.MaterialProperty.MP_METALLIC)
    save(floor_mat)

    # 2. GASP Neutral Dark-Charcoal Studio Sky Dome (Unlit, TwoSided, zero blue cast)
    sky_mat = get_or_create('M_SoftContactStudioSky')
    sky_mat.set_editor_property('shading_model', u.MaterialShadingModel.MSM_UNLIT)
    sky_mat.set_editor_property('two_sided', True)
    swpos = expr(sky_mat, u.MaterialExpressionWorldPosition, -880, -80)
    scpos = expr(sky_mat, u.MaterialExpressionCameraPositionWS, -880, 100)
    sinp_w = u.CustomInput(); sinp_w.set_editor_property('input_name', 'WPos')
    sinp_c = u.CustomInput(); sinp_c.set_editor_property('input_name', 'CamPos')
    sky_code = """
float3 dir = normalize(WPos - CamPos);
float h = dir.z;
float3 nadir   = float3(0.018, 0.019, 0.021);
float3 horizon = float3(0.056, 0.059, 0.064);
float3 zenith  = float3(0.017, 0.018, 0.021);
float upT = pow(saturate(h), 0.58);
float dnT = pow(saturate(-h), 0.72);
return h >= 0.0 ? lerp(horizon, zenith, upT) : lerp(horizon, nadir, dnT);
"""
    sky_emissive = expr(sky_mat, u.MaterialExpressionCustom, -420, 0,
                        inputs=[sinp_w, sinp_c], code=sky_code,
                        output_type=u.CustomMaterialOutputType.CMOT_FLOAT3)
    assert lib.connect_material_expressions(swpos, '', sky_emissive, 'WPos')
    assert lib.connect_material_expressions(scpos, '', sky_emissive, 'CamPos')
    assert lib.connect_material_property(sky_emissive, '', u.MaterialProperty.MP_EMISSIVE_COLOR)
    save(sky_mat)

    return floor_mat, sky_mat


def stage(loc):
    floor_mat, sky_mat = studio_environment_materials()
    _generate_beveled_meshes()

    level=u.get_editor_subsystem(u.LevelEditorSubsystem)
    actors=u.get_editor_subsystem(u.EditorActorSubsystem)
    if assets.does_asset_exist(loc):
        assert level.load_level(loc)
        for a in actors.get_all_level_actors():
            if a.get_actor_label().startswith('SC_'):actors.destroy_actor(a)
    else:
        assert level.new_level(loc,False)
    world=u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()
    world.get_world_settings().set_editor_property('default_game_mode',u.SoftContactDemoGameMode.static_class())
    def spawn(cls,name,pos=(0,0,0),yaw=0,pitch=0):
        a=actors.spawn_actor_from_class(cls,u.Vector(*pos),u.Rotator(roll=0,pitch=pitch,yaw=yaw))
        a.set_actor_label('SC_'+name)
        return a
    spawn(u.SoftContactDemoStage,'Stage')
    def studio_light(cls,component,name,power,yaw=0,pitch=0):
        actor=spawn(cls,name,(0,0,260),yaw,pitch)
        actor.set_editor_property('tags',[u.Name('SC_'+name)])
        light=actor.get_component_by_class(component)
        light.set_mobility(u.ComponentMobility.MOVABLE)
        light.set_intensity(power)
        for key in ('cast_shadows','cast_dynamic_shadows','cast_static_shadows'):
            light.set_editor_property(key,False)
        return light
    # Preserve exact shadowless 3-point sculpting lights; set distinct ForwardShadingPriority to clear competing warning.
    for name,yaw,pitch,power,color,prio in [
        ('Key',-34,-28,2.15,(1,.985,.96),2),
        ('Fill',52,10,.95,(.92,.955,1),1),
        ('Rim',140,-26,.8,(.96,.98,1),0),
    ]:
        light=studio_light(u.DirectionalLight,u.DirectionalLightComponent,name,power,yaw,pitch)
        light.set_light_color(u.LinearColor(*color,1))
        light.set_editor_property('light_source_angle',7)
        light.set_editor_property('forward_shading_priority',prio)
    sky=studio_light(u.SkyLight,u.SkyLightComponent,'Sky',1.)
    sky.set_editor_property('lower_hemisphere_is_black',False)
    sky.set_editor_property('lower_hemisphere_color',u.LinearColor(.32,.35,.4,1))

    # GASP dark-gray grid floor + smooth charcoal sky dome (replaces dark-blue cube room)
    floor=spawn(u.StaticMeshActor,'Floor',(0,0,-0.15))
    fc=floor.static_mesh_component
    fc.set_static_mesh(u.load_asset('/Engine/BasicShapes/Plane'))
    fc.set_material(0,floor_mat)
    fc.set_editor_property('cast_shadow',False)
    floor.set_actor_scale3d(u.Vector(600,600,1))

    dome=spawn(u.StaticMeshActor,'SkyDome',(0,0,0))
    dc=dome.static_mesh_component
    dc.set_static_mesh(u.load_asset('/Engine/BasicShapes/Sphere'))
    dc.set_material(0,sky_mat)
    dc.set_editor_property('cast_shadow',False)
    dc.set_collision_enabled(u.CollisionEnabled.NO_COLLISION)
    dome.set_actor_scale3d(u.Vector(1800,1800,1800))

    assert level.save_current_level()
    print('SoftContact saved',loc)

