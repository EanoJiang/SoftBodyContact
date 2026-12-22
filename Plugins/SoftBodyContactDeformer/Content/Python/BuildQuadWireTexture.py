"""Export UE LOD0 UVs and rasterize only boundary edges. Requires NumPy and Pillow in system Python."""
from pathlib import Path
import subprocess,sys,struct

def bake_quad_wire_from_skeletal_mesh(mesh_asset,out_texture_path):
    import unreal as u
    root=Path(u.Paths.project_saved_dir())/"QuadWireTemp"
    root.mkdir(parents=True,exist_ok=True)
    folder,name=out_texture_path.rsplit("/",1)
    data=root/(name+".bin")
    png=data.with_suffix(".png")
    if not u.SoftContactTopologyBuilder.export_wire_data(mesh_asset,str(data)):
        raise RuntimeError("Cannot export LOD0 UV data")
    profile=Path(__file__).resolve().parents[4]/"Content/Hero/Data/profile.bin"
    result=subprocess.run(["python",__file__,str(data),str(profile) if mesh_asset.get_name()=="SK_Hero16_SubD1" else "-"],capture_output=True,text=True)
    print(result.stdout,result.stderr)
    result.check_returncode()
    task=u.AssetImportTask()
    for k,v in dict(filename=str(png),automated=True,replace_existing=True,destination_path=folder,save=True).items():
        task.set_editor_property(k,v)
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex=u.load_asset(out_texture_path)
    tex.set_editor_property("srgb",False)
    tex.set_editor_property("compression_settings",u.TextureCompressionSettings.TC_GRAYSCALE)
    u.EditorAssetLibrary.save_loaded_asset(tex,False)
    return tex,int(result.stdout.strip().split()[-1])

def raster(data,profile):
    import numpy as np
    from PIL import Image,ImageDraw
    with data.open("rb") as f:
        n,m=struct.unpack("<ii",f.read(8))
        v=np.fromfile(f,dtype=[("id","i4"),("xyz","f4",3),("uv","f4",(m,2))],count=n)
        tri=np.fromfile(f,"i4").reshape(-1,3)
    uv=v["uv"][tri]
    a,b=uv[:,1]-uv[:,0],uv[:,2]-uv[:,0]
    area=np.abs(a[:,:,0]*b[:,:,1]-a[:,:,1]*b[:,:,0])*.5
    coverage=(area>1e-12).mean(axis=0)
    print("UV nondegenerate ratios",coverage,"total area",area.sum(axis=0))
    channel=int(np.argmax(coverage))
    assert coverage[channel]>.5
    ids=v["id"]
    edges=set()
    if profile!="-":
        q=np.fromfile(profile,"<i4",60272*4,offset=28+15095*52+15068*16+60326*24).reshape(-1,4)
        for row in q.tolist():
            for i,j in zip(row,row[1:]+row[:1]):edges.add((min(i,j),max(i,j)))
    elif Path(str(data)+".aux").exists():
        with open(str(data)+".aux","rb") as aux:
            count=struct.unpack("<i",aux.read(4))[0]
            q=np.fromfile(aux,"i4",count).reshape(-1,4)
        for row in q[q[:,2]!=q[:,3]].tolist():
            for i,j in zip(row,row[1:]+row[:1]):edges.add((min(i,j),max(i,j)))
        v["uv"][:,channel]-=np.floor(v["uv"][:,channel].min(axis=0))
    else:
        adj={}
        xyz=v["xyz"][tri]
        normals=np.cross(xyz[:,1]-xyz[:,0],xyz[:,2]-xyz[:,0])
        normals/=np.maximum(np.linalg.norm(normals,axis=1,keepdims=True),1e-12)
        lengths=np.linalg.norm(xyz-np.roll(xyz,-1,axis=1),axis=2)
        for t,row in enumerate(ids[tri].tolist()):
            for k,(i,j) in enumerate(zip(row,row[1:]+row[:1])):
                adj.setdefault((min(i,j),max(i,j)),[]).append((t,k))
        edges=set(adj)
        for edge,faces in adj.items():
            if len(faces)!=2:continue
            (i,k),(j,l)=faces
            if lengths[i].argmax()==k and lengths[j].argmax()==l and normals[i]@normals[j]>.93:edges.remove(edge)
    pixels=(v["uv"][:,channel]*12288).round().astype(int).tolist()
    img=Image.new("L",(12288,12288))
    draw=ImageDraw.Draw(img)
    found=set()
    for row in tri.tolist():
        for i,j in zip(row,row[1:]+row[:1]):
            edge=tuple(sorted((int(ids[i]),int(ids[j]))))
            if edge in edges:
                found.add(edge)
                draw.line([tuple(pixels[i]),tuple(pixels[j])],255,width=4)
    print("quad boundaries",len(found),"/",len(edges))
    if profile!="-":assert found==edges
    img.resize((4096,4096),Image.Resampling.LANCZOS).save(data.with_suffix(".png"))
    print("channel",channel)

if __name__=="__main__":raster(Path(sys.argv[1]),sys.argv[2])
