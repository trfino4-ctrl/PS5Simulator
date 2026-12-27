using System;
using System.Collections;
using System.Collections.Generic;
using UnityEngine;
using UnityEngine.Networking;
using UnityEngine.UI;
using UnityEngine.EventSystems;

namespace Hoechst
{
    public class WorldBootstrap : MonoBehaviour
    {
        public const double CenterLat = 49.7997, CenterLon = 8.9990;
        const float WorldSize = 3600f;
        public DrivingController car;
        readonly List<Vector3> roadPoints = new List<Vector3>();
        Material terrainMat, roadMat, buildingMat, roofMat, treeMat, trunkMat;
        int roads, buildings; MeshCollider terrainCollider; Vector3 spawnPosition; float spawnHeading;
        IEnumerator Start()
        {
            CreateMaterials(); CreateCar(); CreateHUD();
            yield return LoadTerrain();
            yield return LoadOpenStreetMap();
            ScatterForest();
            SetStatus("HÖCHST 3D  |  " + roads + " YOL  |  " + buildings + " BİNA");
        }
        void CreateMaterials()
        {
            terrainMat = Mat(new Color(.31f,.40f,.27f)); roadMat = Mat(new Color(.16f,.17f,.18f));
            buildingMat = Mat(new Color(.68f,.64f,.56f)); roofMat = Mat(new Color(.30f,.29f,.27f));
            treeMat = Mat(new Color(.12f,.29f,.17f)); trunkMat = Mat(new Color(.27f,.17f,.10f));
        }
        Material Mat(Color c) { var m = new Material(Shader.Find("Standard")); m.color = c; m.SetFloat("_Glossiness", .12f); return m; }
        Vector3 Local(double lat, double lon)
        {
            return new Vector3((float)((lon-CenterLon)*111320.0*Math.Cos(CenterLat*Math.PI/180.0)), 0, (float)((lat-CenterLat)*111320.0));
        }
        IEnumerator LoadTerrain()
        {
            const int n = 25; var values = new float[n*n]; bool real = false;
            var lats = new List<string>(); var lons = new List<string>();
            for (int z=0;z<n;z++) for(int x=0;x<n;x++) { double lat=CenterLat+((z/(float)(n-1))-.5)*WorldSize/111320.0; double lon=CenterLon+((x/(float)(n-1))-.5)*WorldSize/(111320.0*Math.Cos(CenterLat*Math.PI/180.0)); lats.Add(lat.ToString("F5",System.Globalization.CultureInfo.InvariantCulture)); lons.Add(lon.ToString("F5",System.Globalization.CultureInfo.InvariantCulture)); }
            bool allElevationChunksOk=true;for(int start=0;start<lats.Count;start+=80)
            {
                int count=Math.Min(80,lats.Count-start); string url="https://api.open-meteo.com/v1/elevation?latitude="+UnityWebRequest.EscapeURL(string.Join(",",lats.GetRange(start,count)))+"&longitude="+UnityWebRequest.EscapeURL(string.Join(",",lons.GetRange(start,count)));
                using(var req=UnityWebRequest.Get(url)){req.timeout=25;yield return req.SendWebRequest();if(req.result==UnityWebRequest.Result.Success){try{var d=SimpleJson.Parse(req.downloadHandler.text) as Dictionary<string,object>;var a=d["elevation"] as List<object>;for(int i=0;i<a.Count;i++)values[start+i]=Convert.ToSingle(a[i]);real=true;}catch(Exception e){allElevationChunksOk=false;Debug.LogWarning("Elevation parse: "+e.Message);}}else{allElevationChunksOk=false;}}
            }
            real=real&&allElevationChunksOk;if(!real){for(int z=0;z<n;z++)for(int x=0;x<n;x++){float wx=(x/(float)(n-1)-.5f)*WorldSize,wz=(z/(float)(n-1)-.5f)*WorldSize;values[z*n+x]=210+30*Mathf.Sin(wx/950)+23*Mathf.Cos(wz/780)+12*Mathf.Sin((wx+wz)/560);}}
            float min=float.MaxValue;for(int i=0;i<values.Length;i++)min=Mathf.Min(min,values[i]);
            var verts=new Vector3[n*n];var uv=new Vector2[n*n];var tris=new int[(n-1)*(n-1)*6];
            for(int z=0;z<n;z++)for(int x=0;x<n;x++){int i=z*n+x;verts[i]=new Vector3((x/(float)(n-1)-.5f)*WorldSize,values[i]-min,(z/(float)(n-1)-.5f)*WorldSize);uv[i]=new Vector2(x/(float)(n-1),z/(float)(n-1));}
            int t=0;for(int z=0;z<n-1;z++)for(int x=0;x<n-1;x++){int a=z*n+x,b=a+1,c=a+n,d=c+1;tris[t++]=a;tris[t++]=c;tris[t++]=b;tris[t++]=b;tris[t++]=c;tris[t++]=d;}
            var mesh=new Mesh();mesh.indexFormat=UnityEngine.Rendering.IndexFormat.UInt32;mesh.vertices=verts;mesh.uv=uv;mesh.triangles=tris;mesh.RecalculateNormals();
            var ground=new GameObject("Höchst · Elevation Terrain");ground.transform.SetParent(transform);ground.AddComponent<MeshFilter>().sharedMesh=mesh;ground.AddComponent<MeshRenderer>().sharedMaterial=terrainMat;terrainCollider=ground.AddComponent<MeshCollider>();terrainCollider.sharedMesh=mesh;
            SetStatus(real?"GERÇEK YÜKSEKLİK VERİSİ YÜKLENDİ":"YAKLAŞIK ARAZİ · YÜKSEKLİK SERVİSİNE ULAŞILAMADI");
        }
        IEnumerator LoadOpenStreetMap()
        {
            string q="[out:json][timeout:35];(way[highway](around:1750,49.7997,8.9990);way[building](around:1750,49.7997,8.9990););out body geom;";
            string[] endpoints={"https://overpass-api.de/api/interpreter","https://overpass.kumi.systems/api/interpreter"};
            foreach(string endpoint in endpoints)
            {
                using(var req=new UnityWebRequest(endpoint,"POST"))
                {
                    byte[] body=System.Text.Encoding.UTF8.GetBytes("data="+UnityWebRequest.EscapeURL(q));req.uploadHandler=new UploadHandlerRaw(body);req.downloadHandler=new DownloadHandlerBuffer();req.SetRequestHeader("Content-Type","application/x-www-form-urlencoded");req.timeout=45;yield return req.SendWebRequest();
                    if(req.result!=UnityWebRequest.Result.Success){Debug.LogWarning("Overpass: "+req.error);continue;}
                    try{var root=SimpleJson.Parse(req.downloadHandler.text) as Dictionary<string,object>;var els=root["elements"] as List<object>;foreach(var item in els){var el=item as Dictionary<string,object>;if(!el.ContainsKey("geometry"))continue;var geom=el["geometry"] as List<object>;var pts=new List<Vector3>();foreach(var g in geom){var p=g as Dictionary<string,object>;pts.Add(Local(Convert.ToDouble(p["lat"]),Convert.ToDouble(p["lon"])));}var tags=el.ContainsKey("tags")?el["tags"] as Dictionary<string,object>:new Dictionary<string,object>();if(tags.ContainsKey("building")){BuildBuilding(pts,tags);buildings++;}else if(tags.ContainsKey("highway")){BuildRoad(pts,Convert.ToString(tags["highway"]));roads++;}}SetStatus("OPENSTREETMAP VERİSİ İŞLENDİ");yield break;}catch(Exception e){Debug.LogWarning("OSM parse failed: "+e.Message);}
                }
            }
            SetStatus("HARİTA SERVİSİNE ULAŞILAMADI · ARAZİ MODU");
        }
        float GroundY(float x,float z){if(terrainCollider){RaycastHit hit;if(terrainCollider.Raycast(new Ray(new Vector3(x,150,z),Vector3.down),out hit,300))return hit.point.y;}return 0;}
        void BuildRoad(List<Vector3> p,string kind)
        {
            if(p.Count<2)return;for(int i=0;i<p.Count;i++){p[i]=new Vector3(p[i].x,GroundY(p[i].x,p[i].z)+.14f,p[i].z);roadPoints.Add(p[i]);}float width=kind=="primary"||kind=="secondary"?8f:kind=="tertiary"?6f:kind=="footway"||kind=="path"?1.5f:4.5f;
            var v=new List<Vector3>();var ix=new List<int>();
            for(int i=0;i<p.Count;i++){Vector3 dir=(p[Mathf.Min(i+1,p.Count-1)]-p[Mathf.Max(i-1,0)]).normalized;Vector3 side=Vector3.Cross(Vector3.up,dir).normalized*width*.5f;v.Add(p[i]+side+Vector3.up*.12f);v.Add(p[i]-side+Vector3.up*.12f);if(i<p.Count-1){int k=i*2;ix.Add(k);ix.Add(k+2);ix.Add(k+1);ix.Add(k+1);ix.Add(k+2);ix.Add(k+3);}}
            var mesh=new Mesh();mesh.indexFormat=UnityEngine.Rendering.IndexFormat.UInt32;mesh.SetVertices(v);mesh.SetTriangles(ix,0);mesh.RecalculateNormals();var go=new GameObject("OSM Road · "+kind);go.transform.SetParent(transform);go.AddComponent<MeshFilter>().sharedMesh=mesh;go.AddComponent<MeshRenderer>().sharedMaterial=roadMat;
        }
        void BuildBuilding(List<Vector3> p,Dictionary<string,object> tags)
        {
            if(p.Count<4)return;float h=6.5f;if(tags.ContainsKey("height"))float.TryParse(Convert.ToString(tags["height"]),System.Globalization.NumberStyles.Any,System.Globalization.CultureInfo.InvariantCulture,out h);else if(tags.ContainsKey("building:levels")){float lv;if(float.TryParse(Convert.ToString(tags["building:levels"]),out lv))h=lv*3f;}h=Mathf.Clamp(h,3,35);
            Vector3 center=Vector3.zero;foreach(var v in p)center+=v;center/=p.Count;var root=new GameObject("OSM Building");root.transform.SetParent(transform);center.y=GroundY(center.x,center.z);root.transform.position=center;
            var body=GameObject.CreatePrimitive(PrimitiveType.Cube);body.name="Building volume";body.transform.SetParent(root.transform,false);body.transform.localPosition=new Vector3(0,h*.5f,0);body.transform.localScale=new Vector3(Mathf.Max(4,BoundsWidth(p,true)),h,Mathf.Max(4,BoundsWidth(p,false)));body.GetComponent<Renderer>().sharedMaterial=buildingMat;
            var roof=GameObject.CreatePrimitive(PrimitiveType.Cube);roof.name="Roof";roof.transform.SetParent(root.transform,false);roof.transform.localPosition=new Vector3(0,h+.08f,0);roof.transform.localScale=new Vector3(body.transform.localScale.x,.16f,body.transform.localScale.z);roof.GetComponent<Renderer>().sharedMaterial=roofMat;
        }
        float BoundsWidth(List<Vector3> p,bool x){float min=float.MaxValue,max=float.MinValue;foreach(var v in p){float a=x?v.x:v.z;min=Mathf.Min(min,a);max=Mathf.Max(max,a);}return max-min;}
        void ScatterForest()
        {
            UnityEngine.Random.InitState(147);for(int i=0;i<240;i++){float x=UnityEngine.Random.Range(-1750,1750),z=UnityEngine.Random.Range(-1750,1750);if(Mathf.Abs(x)<100&&Mathf.Abs(z)<100)continue;float y=TerrainHeight(x,z);var trunk=GameObject.CreatePrimitive(PrimitiveType.Cylinder);trunk.name="Forest tree trunk";trunk.transform.position=new Vector3(x,y+1,z);trunk.transform.localScale=new Vector3(.35f,1,.35f);trunk.GetComponent<Renderer>().sharedMaterial=trunkMat;var crown=GameObject.CreatePrimitive(PrimitiveType.Capsule);crown.name="Forest canopy";crown.transform.position=new Vector3(x,y+3,z);crown.transform.localScale=new Vector3(1.7f,1.8f,1.7f);crown.GetComponent<Renderer>().sharedMaterial=treeMat;Destroy(trunk.GetComponent<Collider>());Destroy(crown.GetComponent<Collider>());}
        }
        float TerrainHeight(float x,float z){return 1.5f*Mathf.Sin(x/900)+Mathf.Cos(z/800);}
        void CreateCar()
        {
            var go=new GameObject("Player · Höchst");go.transform.position=new Vector3(0,GroundY(0,0)+3,0);car=go.AddComponent<DrivingController>();var rb=go.GetComponent<Rigidbody>();rb.mass=1250;
            var body=GameObject.CreatePrimitive(PrimitiveType.Cube);body.name="Car body";body.transform.SetParent(go.transform,false);body.transform.localPosition=new Vector3(0,.65f,0);body.transform.localScale=new Vector3(1.9f,.65f,4);body.GetComponent<Renderer>().material=Mat(new Color(.72f,.12f,.08f));
            var cabin=GameObject.CreatePrimitive(PrimitiveType.Cube);cabin.name="Car cabin";cabin.transform.SetParent(go.transform,false);cabin.transform.localPosition=new Vector3(0,1.25f,-.2f);cabin.transform.localScale=new Vector3(1.55f,.7f,2);cabin.GetComponent<Renderer>().material=Mat(new Color(.17f,.29f,.34f));
            foreach(var c in go.GetComponentsInChildren<Collider>())if(c.gameObject!=go)Destroy(c);
            var col=go.AddComponent<BoxCollider>();col.center=new Vector3(0,.75f,0);col.size=new Vector3(1.9f,1.5f,4);
            if(roadPoints.Count>0){float best=float.MaxValue;int bestIndex=0;for(int i=0;i<roadPoints.Count;i++){float d=roadPoints[i].sqrMagnitude;if(d<best){best=d;bestIndex=i;}}Vector3 start=roadPoints[bestIndex];go.transform.position=start+Vector3.up*1.6f;if(roadPoints.Count>1){Vector3 next=roadPoints[Mathf.Min(bestIndex+1,roadPoints.Count-1)];Vector3 dir=next-start;if(dir.sqrMagnitude>.01f)go.transform.rotation=Quaternion.LookRotation(dir);}}var cam=Camera.main;if(cam){var follow=cam.gameObject.AddComponent<FollowCamera>();follow.target=go.transform;}
        }
        void CreateHUD()
        {
            var canvasGo=new GameObject("Driving HUD",typeof(RectTransform),typeof(Canvas),typeof(CanvasScaler),typeof(GraphicRaycaster));var canvas=canvasGo.GetComponent<Canvas>();canvas.renderMode=RenderMode.ScreenSpaceOverlay;var scaler=canvasGo.GetComponent<CanvasScaler>();scaler.uiScaleMode=CanvasScaler.ScaleMode.ScaleWithScreenSize;scaler.referenceResolution=new Vector2(1920,1080);
            if(!FindObjectOfType<EventSystem>())new GameObject("EventSystem",typeof(EventSystem),typeof(StandaloneInputModule));
            MakeButton(canvasGo.transform,"◀",new Vector2(.08f,.13f),new Vector2(130,115),"left");MakeButton(canvasGo.transform,"▶",new Vector2(.22f,.13f),new Vector2(130,115),"right");MakeButton(canvasGo.transform,"FREN",new Vector2(.76f,.13f),new Vector2(145,115),"brake");MakeButton(canvasGo.transform,"GAZ",new Vector2(.91f,.13f),new Vector2(145,115),"gas");
            var label=new GameObject("Speed",typeof(RectTransform),typeof(Text));label.transform.SetParent(canvasGo.transform,false);var rt=label.GetComponent<RectTransform>();rt.anchorMin=new Vector2(.02f,.88f);rt.anchorMax=new Vector2(.32f,.98f);rt.offsetMin=rt.offsetMax=Vector2.zero;var txt=label.GetComponent<Text>();txt.text="HÖCHST 3D  ·  0 KM/H";txt.font=Resources.GetBuiltinResource<Font>("Arial.ttf");txt.fontSize=28;txt.color=Color.white;txt.alignment=TextAnchor.MiddleLeft;StartCoroutine(UpdateSpeed(txt));
        }
        IEnumerator UpdateSpeed(Text t){while(t){t.text="HÖCHST 3D  ·  "+(car?Mathf.RoundToInt(car.SpeedKmh):0)+" KM/H";yield return new WaitForSeconds(.15f);}}
        void MakeButton(Transform parent,string title,Vector2 anchor,Vector2 size,string control)
        {
            var go=new GameObject("Control "+title,typeof(RectTransform),typeof(Image),typeof(Button),typeof(TouchHoldButton));go.transform.SetParent(parent,false);var rt=go.GetComponent<RectTransform>();rt.anchorMin=rt.anchorMax=anchor;rt.sizeDelta=size;var img=go.GetComponent<Image>();img.color=new Color(.025f,.055f,.08f,.78f);go.GetComponent<Button>().transition=Selectable.Transition.None;var hold=go.GetComponent<TouchHoldButton>();hold.car=car;hold.control=control;
            var textGo=new GameObject("Text",typeof(RectTransform),typeof(Text));textGo.transform.SetParent(go.transform,false);var tr=textGo.GetComponent<RectTransform>();tr.anchorMin=Vector2.zero;tr.anchorMax=Vector2.one;tr.offsetMin=tr.offsetMax=Vector2.zero;var text=textGo.GetComponent<Text>();text.text=title;text.font=Resources.GetBuiltinResource<Font>("Arial.ttf");text.fontSize=24;text.fontStyle=FontStyle.Bold;text.alignment=TextAnchor.MiddleCenter;text.color=Color.white;
        }
        void SetStatus(string s){Debug.Log(s);}
    }
}
