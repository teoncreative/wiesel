namespace WieselEngine
{
    public enum LoadSceneMode
    {
        Single = 0,
        Additive = 1
    }

    public static class SceneManager
    {
        /// <summary>
        /// Load a scene synchronously.
        /// Single mode replaces all loaded scenes. Additive loads alongside existing scenes.
        /// </summary>
        public static void LoadScene(SceneAsset scene, LoadSceneMode mode = LoadSceneMode.Single)
        {
            Internals.SceneManager_LoadScene(scene.Handle, (int)mode);
        }

        /// <summary>
        /// Load a scene asynchronously (queued for next frame).
        /// </summary>
        public static void LoadSceneAsync(SceneAsset scene, LoadSceneMode mode = LoadSceneMode.Single)
        {
            Internals.SceneManager_LoadSceneAsync(scene.Handle, (int)mode);
        }

        /// <summary>
        /// Load a scene via an intermediate loading screen scene.
        /// The loading scene is shown immediately, the target loads in the background.
        /// </summary>
        public static void LoadSceneWithLoading(SceneAsset targetScene, SceneAsset loadingScene)
        {
            Internals.SceneManager_LoadSceneWithLoading(targetScene.Handle, loadingScene.Handle);
        }

        /// <summary>
        /// Get the async loading progress (0.0 to 1.0).
        /// </summary>
        public static float LoadProgress
        {
            get { return Internals.SceneManager_GetLoadProgress(); }
        }

        /// <summary>
        /// How many assets are loading in the background. A model asks for its
        /// textures when it is first drawn, so it can be 0 for a moment in
        /// between: wait until it stays 0 for a few frames.
        /// </summary>
        public static int PendingAssetLoads
        {
            get { return Internals.SceneManager_GetPendingAssetLoads(); }
        }

        /// <summary>
        /// Check if the target scene is fully loaded and ready to activate.
        /// </summary>
        public static bool IsSceneReady
        {
            get { return Internals.SceneManager_IsSceneReady(); }
        }

        /// <summary>
        /// Switch to the loaded target scene.
        /// </summary>
        public static void ActivateLoadedScene()
        {
            Internals.SceneManager_ActivateLoadedScene();
        }

        /// <summary>
        /// Unload an additively loaded scene. Queued: the scene stays
        /// loaded for the rest of the frame, still counted and found, and is
        /// gone when the next frame begins.
        /// Cannot unload the active/primary scene.
        /// </summary>
        public static void UnloadScene(Scene scene)
        {
            Internals.SceneManager_UnloadScene(scene.Ptr);
        }

        /// <summary>
        /// Get the number of currently loaded scenes (including the active scene).
        /// </summary>
        public static int LoadedSceneCount
        {
            get { return Internals.SceneManager_GetLoadedSceneCount(); }
        }

        /// <summary>
        /// Get the scene at the given index in the loaded scenes list.
        /// Returns null if the index is out of range.
        /// </summary>
        public static Scene GetLoadedScene(int index)
        {
            ulong ptr = Internals.SceneManager_GetLoadedScene(index);
            if (ptr == 0)
            {
                return null;
            }
            return new Scene(ptr);
        }

        /// <summary>
        /// The first loaded scene that came from the given asset, or null.
        /// </summary>
        public static Scene FindScene(SceneAsset scene)
        {
            ulong ptr = Internals.SceneManager_FindScene(scene.Handle);
            if (ptr == 0)
            {
                return null;
            }
            return new Scene(ptr);
        }

        /// <summary>
        /// Move an entity (and optionally its children) from one scene to another.
        /// The old entity handle becomes invalid. Returns the new Entity in the target scene.
        /// </summary>
        public static Entity MoveEntityToScene(Entity entity, Scene targetScene, bool moveChildren = true)
        {
            return Internals.SceneManager_MoveEntityToScene(entity.ScenePtr, entity.Id, targetScene.Ptr, moveChildren);
        }
    }
}
