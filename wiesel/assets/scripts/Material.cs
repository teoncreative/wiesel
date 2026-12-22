namespace WieselEngine
{
    /// <summary>
    /// A .wmat asset, shared by every renderer that uses it. For a change on
    /// one entity only, use the renderer's overrides such as
    /// <see cref="MeshRendererBase.Tint"/>.
    /// </summary>
    public class Material : Asset { }
}
