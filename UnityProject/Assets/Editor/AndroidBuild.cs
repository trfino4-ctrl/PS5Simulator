using System.IO;
using UnityEditor;
using UnityEditor.Build.Reporting;
using UnityEngine;
using UnityEngine.SceneManagement;
using UnityEditor.SceneManagement;

namespace Hoechst.Editor
{
    public static class AndroidBuild
    {
        public static void BuildAndroid()
        {
            EditorUserBuildSettings.SwitchActiveBuildTarget(BuildTargetGroup.Android, BuildTarget.Android);
            PlayerSettings.companyName = "APEX Studio";
            PlayerSettings.productName = "Höchst 3D Drive";
            PlayerSettings.applicationIdentifier = "com.apex.hoechst3d";
            PlayerSettings.bundleVersion = "0.1.0";
            PlayerSettings.Android.bundleVersionCode = 1;
            PlayerSettings.defaultInterfaceOrientation = UIOrientation.LandscapeLeft;
            PlayerSettings.SetScriptingBackend(BuildTargetGroup.Android, ScriptingImplementation.IL2CPP);
            PlayerSettings.Android.targetArchitectures = AndroidArchitecture.ARM64;
            PlayerSettings.Android.minSdkVersion = AndroidSdkVersions.AndroidApiLevel26;
            PlayerSettings.Android.targetSdkVersion = AndroidSdkVersions.AndroidApiLevelAuto;
            Directory.CreateDirectory("Assets/Scenes");
            var scene = EditorSceneManager.NewScene(NewSceneSetup.EmptyScene, NewSceneMode.Single);
            var camera = new GameObject("Main Camera", typeof(Camera), typeof(AudioListener));
            camera.tag = "MainCamera"; camera.transform.position = new Vector3(0, 8, -12); camera.transform.rotation = Quaternion.Euler(18, 0, 0);
            var light = new GameObject("Sun", typeof(Light)); light.GetComponent<Light>().type = LightType.Directional; light.transform.rotation = Quaternion.Euler(48, -32, 0); light.GetComponent<Light>().intensity = 1.25f;
            var world = new GameObject("Höchst World"); world.AddComponent<Hoechst.WorldBootstrap>();
            EditorSceneManager.SaveScene(scene, "Assets/Scenes/Hoechst.unity");
            EditorBuildSettings.scenes = new[] { new EditorBuildSettingsScene("Assets/Scenes/Hoechst.unity", true) };
            Directory.CreateDirectory("Build");
            var options = new BuildPlayerOptions { scenes = new[] { "Assets/Scenes/Hoechst.unity" }, locationPathName = "Build/Hoechst3D.apk", target = BuildTarget.Android, options = BuildOptions.None };
            BuildReport report = BuildPipeline.BuildPlayer(options);
            Debug.Log("ANDROID_BUILD_RESULT=" + report.summary.result + " SIZE=" + report.summary.totalSize + " ERRORS=" + report.summary.totalErrors);
            if (report.summary.result != BuildResult.Succeeded || report.summary.totalErrors > 0) throw new System.Exception("Android build failed: " + report.summary.result);
        }
    }
}
