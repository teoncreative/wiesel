namespace WieselEngine
{
    public static class NetworkSceneManager
    {
        public static void LoadScene(SceneAsset scene, LoadSceneMode mode = LoadSceneMode.Additive)
        {
            Internals.NetworkSceneManager_LoadScene(scene.Handle, (int)mode);
        }

        public static void LoadSceneWithLoading(SceneAsset targetScene, SceneAsset loadingScene)
        {
            Internals.NetworkSceneManager_LoadSceneWithLoading(targetScene.Handle, loadingScene.Handle);
        }
    }
}
