import unreal as u
s=u.get_editor_subsystem(u.DeformerGraphScriptingSubsystem)
path='/Game/Hero/Deformer/DG_SoftBodyContact'
assets=u.EditorAssetLibrary
if assets.does_asset_exist(path):
    d=u.load_asset(path)
    s.remove_nodes(d,[n.path for n in s.get_graph_info(d,'UpdateGraph').nodes])
else:
    d=s.create_deformer(path)
s.set_preview_mesh(d,u.load_asset('/Game/Hero/Rig/SK_Hero16_SubD1'))
types=[x.node_type for x in s.list_node_types(d,'')]
g='UpdateGraph'
def node(key,x,y):
    typ=next(t for t in types if t.endswith(key))
    a=s.add_node(d,g,typ,u.Vector2D(x,y))
    print('NODE',a)
    return {p.name:p.path for p in a.pins}
def link(a,b):
    s.add_link(d,a,b)
primary=node('ComponentBinding/Primary',-1200,0)['SkeletalMesh']
mesh=node('/OptimusSkinnedMeshDataInterface',-850,0)
skin=node(':LinearBlendSkin_Morph',-480,0)
di=node('/OptimusSoftContactDataInterface',-480,500)
norm=node(':ComputeNormalsTangents',4200,0)
write=node('/OptimusSkinnedMeshWriteDataInterface',4700,0)
for a in (mesh,skin,di,norm,write):
    link(primary,a.get('SkinnedMesh') or a['Default Component Binding'])
for k in ('Position','TangentX','TangentZ'):
    link(mesh[k],skin[k])
    link(norm['Out'+k],write[k])
pins={p.name:p for p in s.get_node_info(d,di['GlobalFlags'].split('.')[0]).pins}
def kernel(name,x,inputs,attrs,outputs,source):
    a=s.add_kernel(d,g,'SoftContact_'+name,'Vertex',u.Vector2D(x,0)).path
    s.set_kernel_group_size(d,a,u.IntVector(64,1,1))
    def bind(direction,key):
        p=pins.get(key)
        ty=p.data_type if p else ('FVector' if key in ('SkinnedPos','OutDeformedPos') else 'FVector4')
        return s.add_kernel_binding(d,a,direction,key,ty,p.data_domain if p else 'Vertex')
    for k,v in inputs.items(): link(v,bind('Input',k))
    attrs+=' SolverFlags'
    if name=='AntiFoldAndWeld':attrs+=' PreSolvedDelta VertexSector'
    for k in attrs.split(): link(di[k],bind('Input',k))
    out=[bind('Output',k) for k in outputs.split()]
    guard='if(Index>=ReadNumThreads().x) return;\n'
    if name!='AntiFoldAndWeld':guard+='if(ReadSolverFlags().x>.5)return;\n'
    source=source.replace('KERNEL\n{','KERNEL\n{\n'+guard) if 'KERNEL' in source else guard+source
    s.set_kernel_source(d,a,source)
    print('DECL',s.get_kernel_info(d,a).declarations)
    return out
colliders='GlobalFlags SoftMaterial NumColliders ColliderPosRadius ColliderAxisX ColliderAxisY ColliderAxisZ ColliderMeta ColliderApproach'
base=dict(SkinnedPos=skin['OutPosition'],SkinnedTangentZ=skin['OutTangentZ'])
sdf="""
float Contact(uint i,uint j,float3 P,float3 N,out float3 dir)
{
    float4 c=ReadColliderPosRadius(i,j), m=ReadColliderMeta(i,j), ap=ReadColliderApproach(i,j);
    float4 X=ReadColliderAxisX(i,j),Y=ReadColliderAxisY(i,j),Z=ReadColliderAxisZ(i,j);
    float3 r=P-c.xyz;
    float sd;
    if(m.x<0.5 || m.x>=1.5){
        float h=max(Z.w-c.w,0);
        if(m.x>=1.5) r-=Z.xyz*clamp(dot(r,Z.xyz),-h,h);
        float l=length(r);
        sd=l-c.w;
        dir=l>1e-4?r/l:ap.xyz;
    }else{
        float3 q=float3(dot(r,X.xyz),dot(r,Y.xyz),dot(r,Z.xyz));
        float bevel=clamp(m.y,.05,.45*min(X.w,min(Y.w,Z.w)));
        float3 v=abs(q)-max(float3(X.w,Y.w,Z.w)-bevel,.001);
        float3 o=max(v,0);
        float l=length(o);
        sd=l+min(max(v.x,max(v.y,v.z)),0)-bevel;
        float3 f=v.x>=max(v.y,v.z)?float3(1,0,0):(v.y>=v.z?float3(0,1,0):float3(0,0,1));
        float3 local=(2*step(0,q)-1)*(l>1e-5?o/l:f);
        dir=normalize(X.xyz*local.x+Y.xyz*local.y+Z.xyz*local.z);
    }
    if(sd>=0) return 0;
    float facing=-dot(N,dir);
    if(m.x>.5 && m.x<1.5 && facing>.5){
        // Resolve a beveled edge along the skin normal to avoid a tangential split.
        sd/=max(facing,.68);
        dir=-N;
        facing=1;
    }
    if(ap.w>.1 && -dot(N,ap.xyz)>.25 && facing<.25){
        float3 blend=lerp(dir,ap.xyz,1-smoothstep(-.3,.25,facing));
        dir=length(blend)>1e-5?normalize(blend):ap.xyz;
    }
    return -sd*m.z*smoothstep(-.18,.45,-dot(N,dir));
}
KERNEL
{
    uint i=Index;
    float4 mat=ReadSoftMaterial(i);
    float3 P=ReadSkinnedPos(i),N=normalize(ReadSkinnedTangentZ(i).xyz);
"""
seed,env=kernel('Sample',0,base,colliders,'PushSeed EnvSeed',sdf+"""
    float3 sum=0;
    float peak=0;
    if(ReadGlobalFlags().x>.5 && mat.w>1e-5)
    for(uint j=0;j<ReadNumColliders(i);++j){
        float3 dir;
        float p=min(mat.z,Contact(i,j,P,N,dir));
        sum+=dir*p*p*p;
        peak=max(peak,p);
    }
    WritePushSeed(i,float4(sum*(peak/max(length(sum),1e-20)),peak));
    WriteEnvSeed(i,float4(peak,peak,step(1e-8,peak),mat.w));
}
""")
push,field=seed,env
for level in range(6):
    push,field=kernel('Diffuse_'+str(level),450+level*400,
        dict(InPush=push,InEnv=field,SeedPush=seed,SkinnedTangentZ=base['SkinnedTangentZ']),
        'GlobalParams SoftMaterial NumGeodesicNeighbors GeodesicNeighborId GeodesicNeighborDist','OutPush OutEnv',"""
uint i=Index;
float4 mat=ReadSoftMaterial(i),seed=ReadSeedPush(i);
float3 N=normalize(ReadSkinnedTangentZ(i).xyz);
float2 sig=lerp(float2(.85,1.75),float2(1.55,3.10),mat.y);
float selfW=.28;
float2 sum=selfW,env=selfW*ReadInEnv(i).xy;
float3 vec=selfW*ReadInPush(i).xyz;
if(mat.w>1e-5){
    for(uint k=0;k<ReadNumGeodesicNeighbors(i);++k){
        uint j=ReadGeodesicNeighborId(i,k);
        float dist=ReadGeodesicNeighborDist(i,k);
        float gate=smoothstep(.15,.65,dot(N,normalize(ReadSkinnedTangentZ(j).xyz)));
        float2 w=exp(-.5*dist*dist/(sig*sig))*gate;
        sum+=w;
        env+=w*ReadInEnv(j).xy;
        vec+=w.x*ReadInPush(j).xyz;
    }
}
float gain=mat.w>1e-5?saturate(ReadGlobalParams().y):0;
vec*=.94*gain/sum.x;
vec*=min(1,mat.z/max(length(vec),1e-8));
env=min(mat.z,env*float2(.93,.985)*gain/sum);
if(seed.w>0 && mat.w>1e-5){vec=lerp(vec,seed.xyz,.90);env=max(env,seed.ww);}
WriteOutPush(i,float4(vec,length(vec)));
WriteOutEnv(i,float4(env,0,mat.w));
""")
cand,=kernel('Compose',2920,dict(**base,DiffPush=push,DiffEnv=field,SeedPush=seed),colliders+' GlobalParams','CandDelta',sdf+"""
    if(mat.w<=1e-5){WriteCandDelta(i,0);return;}
    float4 params=ReadGlobalParams(),e=ReadDiffEnv(i);
    float3 delta=ReadDiffPush(i).xyz;
    float rim=max(0,e.y-ReadGlobalFlags().w*e.x)*(1-smoothstep(0,.25,ReadSeedPush(i).w));
    delta+=rim*params.x*(1-smoothstep(.15,.75,mat.x))*2.4*N+.10*(delta-N*dot(delta,N));
    // Cut off indirect flow around thin limbs on the far side of a collider.
    float visible=0;
    for(uint c=0;c<ReadNumColliders(i);++c){
        float3 toward=ReadColliderPosRadius(i,c).xyz-P;
        visible=max(visible,smoothstep(0,.32,dot(N,toward)/max(length(toward),.001)));
    }
    if(ReadSeedPush(i).w<=0) delta*=visible;
    if(mat.w>1e-5 && ReadGlobalFlags().x>.5)
    for(uint j=0;j<ReadNumColliders(i);++j){
        float3 dir;
        float p=Contact(i,j,P+delta,N,dir);
        delta+=dir*p*params.w;
    }
    delta*=min(1,mat.z/max(length(delta),1e-8));
    WriteCandDelta(i,float4(delta,length(delta)));
}
""")
cand,=kernel('Shoulder',3240,dict(**base,CandDelta=cand),colliders+' NumOneRingNeighbors OneRingNeighborId GlobalParams','SmoothDelta',sdf+"""
    float3 d=ReadCandDelta(i).xyz;
    if(mat.w<=1e-5 || dot(d,d)<1e-14){WriteSmoothDelta(i,0);return;}
    float3 avg=0;
    float sum=0;
    for(uint k=0;k<ReadNumOneRingNeighbors(i);++k){
        uint j=ReadOneRingNeighborId(i,k);
        float w=smoothstep(.15,.65,dot(N,normalize(ReadSkinnedTangentZ(j).xyz)));
        avg+=ReadCandDelta(j).xyz*w;
        sum+=w;
    }
    if(sum>0) d=lerp(d,avg/sum,.58);
    for(uint c=0;c<ReadNumColliders(i);++c){
        float3 dir;
        float p=Contact(i,c,P+d,N,dir);
        d+=dir*p*ReadGlobalParams().w;
    }
    d*=min(1,mat.z/max(length(d),1e-8));
    WriteSmoothDelta(i,float4(d,length(d)));
}
""")
pos,color=kernel('AntiFoldAndWeld',3690,dict(SkinnedPos=base['SkinnedPos'],CandDelta=cand),
    'GlobalParams GlobalFlags CanonicalVertex NumOneRingNeighbors OneRingNeighborId','OutDeformedPos OutHeatmapColor',"""
uint i=ReadCanonicalVertex(Index),m=ReadNumOneRingNeighbors(i);
float3 P=ReadSkinnedPos(i),delta;
if(ReadSolverFlags().x>.5)delta=ReadPreSolvedDelta(i).xyz;
else{
delta=ReadCandDelta(i).xyz;
float strength=ReadGlobalParams().z;
float safe=1;
if(m>=3 && length(delta)>1e-4 && strength>0){
    for(uint k=0;k<m;++k){
        uint a=ReadCanonicalVertex(ReadOneRingNeighborId(i,k));
        uint b=ReadCanonicalVertex(ReadOneRingNeighborId(i,(k+1)%m));
        float3 A=ReadSkinnedPos(a)-P,B=ReadSkinnedPos(b)-P;
        float3 orig=cross(A,B);
        if(length(orig)<=1e-6) continue;
        float3 da=ReadCandDelta(a).xyz-delta,db=ReadCandDelta(b).xyz-delta;
        float lo=0,hi=safe;
        for(int stepId=0;stepId<7;++stepId){
            float t=stepId==0?hi:(lo+hi)*.5;
            float3 after=cross(A+t*da,B+t*db);
            if(length(after)<.18*length(orig)||dot(orig,after)<.20*length(orig)*length(after)) hi=t;
            else {lo=t;if(stepId==0)break;}
        }
        safe=lo;
    }
}
delta*=lerp(1,safe,strength);
}
float4 flags=ReadGlobalFlags();
float v=saturate(length(delta)/max(flags.z,.001));
uint bits=uint(ReadSolverFlags().y);
float visible=(bits & (1u<<ReadVertexSector(Index)))==0u?1.:0.;
WriteOutDeformedPos(Index,P+delta);
WriteOutHeatmapColor(Index,float4(v,visible,0,1));
""")
link(pos,norm['Position'])
link(color,write['Color'])
r=s.compile(d)

import sys,os
sys.path.insert(0,os.path.dirname(__file__))
from SoftContactLooks import material,save,stage
def sandbox():
    from BuildQuadWireTexture import bake_quad_wire_from_skeletal_mesh
    wire=bake_quad_wire_from_skeletal_mesh(u.load_asset('/Game/Hero/Rig/SK_Hero16_SubD1'),'/Game/Hero/Looks/T_Hero16_SubD1_QuadWire')
    material(True,wire_data=wire)
    material(True,cut=True,wire_data=wire)
    material(False,True)
    material(False)
    stage('/Game/Hero/Maps/SoftContactSandbox')

def finish():
    print('SoftContact compile',r.value)
    assert r.is_complete and r.value.succeeded and r.value.shaders_compiled
    assert not any(x.level=='Error' for x in r.value.diagnostics)
    print('DG_SoftBodyContact compiled 0 Error')
    save(d)
    mesh=u.load_asset("/Game/Hero/Rig/SK_Hero16_SubD1")
    opts=u.SkeletalMeshEditorSubsystem.get_lod_build_settings(mesh,0)
    if not opts.get_editor_property('use_full_precision_u_vs'):
        opts.set_editor_property('use_full_precision_u_vs',True)
        u.SkeletalMeshEditorSubsystem.set_lod_build_settings(mesh,0,opts)
    collection=mesh.get_editor_property('target_mesh_deformers')
    if not collection or collection.get_outer()!=mesh:
        collection=u.new_object(u.MeshDeformerCollection,outer=mesh)
    collection.set_editor_property('mesh_deformers',[u.load_asset('/Game/Hero/Deformer/DG_SoftBodyContact')])
    mesh.set_editor_property('target_mesh_deformers',collection)
    save(mesh)
    sandbox()
if r.is_complete:
    finish()
else:
    u.EditorPythonScripting.set_keep_python_script_alive(True)
    def tick(dt):
        if r.is_complete:
            u.unregister_slate_post_tick_callback(handle)
            try:finish()
            finally:u.EditorPythonScripting.set_keep_python_script_alive(False)
    handle=u.register_slate_post_tick_callback(tick)

