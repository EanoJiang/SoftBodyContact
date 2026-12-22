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

def stage(loc):
    path='/Game/Hero/Looks/M_SoftContactBackdrop'
    wall=u.load_asset(path) if assets.does_asset_exist(path) else u.AssetToolsHelpers.get_asset_tools().create_asset('M_SoftContactBackdrop','/Game/Hero/Looks',u.Material,u.MaterialFactoryNew())
    lib=u.MaterialEditingLibrary
    lib.delete_all_material_expressions(wall)
    wall.set_editor_property('shading_model',u.MaterialShadingModel.MSM_UNLIT)
    tint=lib.create_material_expression(wall,u.MaterialExpressionConstant3Vector,-240,0)
    tint.set_editor_property('constant',u.LinearColor(.033,.052,.083,1))
    assert lib.connect_material_property(tint,'',u.MaterialProperty.MP_EMISSIVE_COLOR)
    save(wall)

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
    for name,yaw,pitch,power,color in [('Key',-34,-28,2.15,(1,.985,.96)),('Fill',52,10,.95,(.92,.955,1)),('Rim',140,-26,.8,(.96,.98,1))]:
        light=studio_light(u.DirectionalLight,u.DirectionalLightComponent,name,power,yaw,pitch)
        light.set_light_color(u.LinearColor(*color,1))
        light.set_editor_property('light_source_angle',7)
    sky=studio_light(u.SkyLight,u.SkyLightComponent,'Sky',1.)
    sky.set_editor_property('lower_hemisphere_is_black',False)
    sky.set_editor_property('lower_hemisphere_color',u.LinearColor(.32,.35,.4,1))
    for i,(p,scale) in enumerate([((0,0,-6),(24,24,.1)),((0,1100,300),(24,.1,16)),((0,-1100,300),(24,.1,16)),((1100,0,300),(.1,24,16)),((-1100,0,300),(.1,24,16))]):
        a=spawn(u.StaticMeshActor,'Wall'+str(i),p)
        c=a.static_mesh_component
        c.set_static_mesh(u.load_asset('/Engine/BasicShapes/Cube'))
        c.set_material(0,wall)
        c.set_editor_property('cast_shadow',False)
        a.set_actor_scale3d(u.Vector(*scale))
    assert level.save_current_level()
    print('SoftContact saved',loc)

